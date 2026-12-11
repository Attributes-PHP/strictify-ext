#include "as_configs.h"
#include "as_exception.h"
#include "as_globals.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_exceptions.h"
#include "helpers/as_error_messages.h"
#include "helpers/as_options.h"
#include <ctype.h>
#include "Zend/zend_type_info.h"
#include "Zend/zend_types.h"

zend_class_entry *AS_Configs_ce;

/*
 * Cache of parsed Configs properties, stored in the module globals
 * (see as_globals.h) and keyed by the model class entry: attribute
 * arguments never change within a request, so the attribute walk and
 * the argument evaluation run once per class. Entries are freed at
 * request shutdown.
 */
typedef struct {
    as_configs_properties properties;
    char alias_generator_name[AS_PRETTY_NAME_SIZE]; // pretty name, "" when unset
    char extra_name[AS_PRETTY_NAME_SIZE];
} as_configs_cache_entry;

static void as_configs_cache_entry_dtor(zval *entry);
static void as_parse_configs(zend_class_entry *model_ce, as_configs_properties *properties, char *alias_generator_name, char *extra_name);
static as_configs_cache_entry *get_configs_entry(zend_class_entry *model_ce, bool *failed);
static bool parse_bool_option(zval *arg_val, int argument_number, const char *name, bool *target);
static bool parse_string_option(zval *arg_val, int argument_number, const char *name, char *pretty_name, size_t pretty_name_size);
static void update_model_properties(zend_object *this, as_configs_properties *properties, char *pretty_alias_generator, char *pretty_extra);
static zend_always_inline void set_default_properties(as_configs_properties *properties);
static zend_always_inline void normalize_option(char *option);
static bool validate_alias_generator(char *pretty_alias_generator, zend_class_entry *exception_ce);
static bool validate_extra(char *pretty_extra, zend_class_entry *exception_ce);
static zend_always_inline void declare_typed_property_bool(const char *name, size_t length, bool default_value);
static zend_always_inline void declare_typed_property_string(const char *name, size_t length, char *default_value, size_t default_length, bool allow_null);
static zend_always_inline void declare_typed_property(const char *name, size_t length, zval *default_value, int type, int visibility);
static zend_attribute *get_configs_attribute(zend_class_entry *base_model_class_entry);
static zend_attribute *get_function_configs_attribute(zend_function *function);
static int get_argument_index_by_name(zend_string *name);

static void as_configs_cache_entry_dtor(zval *entry)
{
    efree(Z_PTR_P(entry));
}

void as_clear_configs_cache(void)
{
    if (AS_G(as_configs_cache) != NULL) {
        zend_hash_destroy(AS_G(as_configs_cache));
        efree(AS_G(as_configs_cache));
        AS_G(as_configs_cache) = NULL;
    }
}

/**
 * Reads a property from the current object and returns it.
 * Used by all getter methods in this class.
 */
#define AS_GET_PROPERTY_AND_RETURN(prop_name)                                                                \
    ZEND_PARSE_PARAMETERS_NONE();                                                                            \
    zval rv, *value;                                                                                         \
    value = zend_read_property(AS_Configs_ce, Z_OBJ_P(getThis()), prop_name, sizeof(prop_name) - 1, 1, &rv); \
    RETURN_COPY_DEREF(value)

ZEND_METHOD(AS_Configs, getAliasGenerator)
{
    AS_GET_PROPERTY_AND_RETURN("aliasGenerator");
}

ZEND_METHOD(AS_Configs, isStrToLower)
{
    AS_GET_PROPERTY_AND_RETURN("strToLower");
}

ZEND_METHOD(AS_Configs, isStrToUpper)
{
    AS_GET_PROPERTY_AND_RETURN("strToUpper");
}

ZEND_METHOD(AS_Configs, isStripWhitespace)
{
    AS_GET_PROPERTY_AND_RETURN("stripWhitespace");
}

ZEND_METHOD(AS_Configs, getExtra)
{
    AS_GET_PROPERTY_AND_RETURN("extra");
}

ZEND_METHOD(AS_Configs, isStrict)
{
    AS_GET_PROPERTY_AND_RETURN("strict");
}

ZEND_METHOD(AS_Configs, isStopAtFirstError)
{
    AS_GET_PROPERTY_AND_RETURN("stopAtFirstError");
}

/* Registration function */
void as_register_Configs_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "Configs", class_AS_Configs_methods);
    AS_Configs_ce = zend_register_internal_class_ex(&ce, NULL);
    ZEND_ASSERT(AS_Configs_ce != NULL);
    AS_Configs_ce->ce_flags |= ZEND_ACC_FINAL;

    /* Declare properties */
    declare_typed_property_string("aliasGenerator", sizeof("aliasGenerator") - 1, NULL, 0, true);
    declare_typed_property_bool("strToLower", sizeof("strToLower") - 1, false);
    declare_typed_property_bool("strToUpper", sizeof("strToUpper") - 1, false);
    declare_typed_property_bool("stripWhitespace", sizeof("stripWhitespace") - 1, false);
    declare_typed_property_string("extra", sizeof("extra") - 1, NULL, 0, true);
    declare_typed_property_bool("strict", sizeof("strict") - 1, true);
    declare_typed_property_bool("stopAtFirstError", sizeof("stopAtFirstError") - 1, false);

    /* Register as an internal attribute that targets a class or a callable */
    zend_internal_attribute_register(AS_Configs_ce, ZEND_ATTRIBUTE_TARGET_CLASS | ZEND_ATTRIBUTE_TARGET_FUNCTION | ZEND_ATTRIBUTE_TARGET_METHOD);
}

/*
 * Applies the arguments of a #[Configs] attribute to $properties, resolving
 * $scope for a class constant or a ::class name an argument uses.
 *
 * A null (or omitted) extra is kept as-is and resolved per model class by
 * as_parse_configs(): 'allow' when the class carries
 * #[AllowDynamicProperties], 'ignore' otherwise.
 *
 * Returns false with a pending exception for an unknown named argument or an
 * option value of the wrong type.
 */
static bool parse_configs_attribute(zend_attribute *configs_attr, zend_class_entry *scope, as_configs_properties *properties, char *alias_generator_name, char *extra_name)
{
    alias_generator_name[0] = '\0';
    extra_name[0] = '\0';

    /* Parse attribute arguments */
    for (uint32_t i = 0; i < configs_attr->argc; i++) {
        zval arg_val;
        if (zend_get_attribute_value(&arg_val, configs_attr, i, scope) != SUCCESS)
            continue;

        zend_attribute_arg argument = configs_attr->args[i];
        int index = argument.name == NULL ? i : get_argument_index_by_name(argument.name);
        if (index < 0) {
            zval_ptr_dtor(&arg_val);
            return false;
        }

        switch (index) {
            case 0: /* aliasGenerator */
                if (!parse_string_option(&arg_val, 1, "aliasGenerator", alias_generator_name, AS_PRETTY_NAME_SIZE)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                if (alias_generator_name[0] != '\0') {
                    if (!validate_alias_generator(alias_generator_name, class_AS_Exceptions_InvalidBaseModelException)) {
                        zval_ptr_dtor(&arg_val);
                        return false;
                    }

                    normalize_option(alias_generator_name);
                    properties->alias_generator = alias_generator_name[0];
                }
                break;
            case 1: /* strToLower */
                if (!parse_bool_option(&arg_val, 2, "strToLower", &properties->str_to_lower)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 2: /* strToUpper */
                if (!parse_bool_option(&arg_val, 3, "strToUpper", &properties->str_to_upper)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 3: /* stripWhitespace */
                if (!parse_bool_option(&arg_val, 4, "stripWhitespace", &properties->strip_whitespace)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 4: /* extra: a null value stays unset and resolves per class below */
                if (!parse_string_option(&arg_val, 5, "extra", extra_name, AS_PRETTY_NAME_SIZE)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                if (extra_name[0] != '\0') {
                    if (!validate_extra(extra_name, class_AS_Exceptions_InvalidBaseModelException)) {
                        zval_ptr_dtor(&arg_val);
                        return false;
                    }

                    normalize_option(extra_name);
                    properties->extra = extra_name[0];
                }
                break;
            case 5: /* strict */
                if (!parse_bool_option(&arg_val, 6, "strict", &properties->strict)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 6: /* stopAtFirstError */
                if (!parse_bool_option(&arg_val, 7, "stopAtFirstError", &properties->stop_first_error)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            default:
                zval_ptr_dtor(&arg_val);
                return false;
        }
        zval_ptr_dtor(&arg_val);
    }
    return true;
}

/**
 * Parses the Configs attribute of a model class into plain values.
 *
 * Inheritance is supported via the class hierarchy only: if Child extends
 * Parent and Parent has Configs, those configs are used for Child
 * unless Child overrides them with its own Configs. A nested model
 * (a BaseModel used as a property of another model) never inherits the
 * enclosing model's configs; each model class resolves its own.
 *
 * A null (or omitted) extra is kept as-is here and resolved per model class
 * at validation time: 'allow' when the class carries #[AllowDynamicProperties],
 * 'ignore' otherwise.
 *
 * A parse that fails (invalid option value) returns with a pending exception
 * and must never be cached, so the error keeps firing.
 */
static void as_parse_configs(zend_class_entry *model_ce, as_configs_properties *properties, char *alias_generator_name, char *extra_name)
{
    zend_attribute *configs_attr = get_configs_attribute(model_ce);

    set_default_properties(properties);
    alias_generator_name[0] = '\0';
    extra_name[0] = '\0';

    if (configs_attr != NULL && !parse_configs_attribute(configs_attr, model_ce, properties, alias_generator_name, extra_name)) {
        return;
    }

    /* An omitted (or explicitly null) extra stays '\0' in the properties and
     * is resolved per model class at validation time (see
     * as_check_extra_fields), so each nested model checks its own
     * #[AllowDynamicProperties]. extra_name carries the per-class
     * resolved value for the Configs object (getExtra()). */
    if (extra_name[0] == '\0') {
        if (model_ce->ce_flags & ZEND_ACC_ALLOW_DYNAMIC_PROPERTIES) {
            strcpy(extra_name, "allow");
        } else {
            strcpy(extra_name, "ignore");
        }
    }
}

/*
 * The #[Configs] attribute of a callable, read from the table the engine keeps
 * function attributes in.
 */
static zend_attribute *get_function_configs_attribute(zend_function *function)
{
    if (function->common.attributes == NULL) {
        return NULL;
    }

    return zend_get_attribute_str(function->common.attributes, "attributes\\strictify\\configs", sizeof("attributes\\strictify\\configs") - 1);
}

bool as_get_function_configs(zend_function *function, as_configs_properties *properties)
{
    char alias_generator_name[AS_PRETTY_NAME_SIZE];
    char extra_name[AS_PRETTY_NAME_SIZE];

    set_default_properties(properties);

    zend_attribute *configs_attr = get_function_configs_attribute(function);

    if (configs_attr == NULL) {
        return true;
    }

    return parse_configs_attribute(configs_attr, function->common.scope, properties, alias_generator_name, extra_name);
}

/**
 * Resolves the validation configuration of a model class, parsed once and
 * cached per class entry. When build_object is true the Configs
 * instance is materialized as well (hooks receive it as an argument).
 */
void as_get_configs(zval *configs, zval *model, as_configs_properties *properties, bool build_object)
{
    bool failed = false;
    as_configs_cache_entry *entry = get_configs_entry(Z_OBJCE_P(model), &failed);

    if (entry == NULL) {
        set_default_properties(properties);
        ZVAL_UNDEF(configs);
        return;
    }

    *properties = entry->properties;

    if (!build_object) {
        ZVAL_UNDEF(configs);
        return;
    }

    object_init_ex(configs, AS_Configs_ce);
    update_model_properties(Z_OBJ_P(configs), properties, entry->alias_generator_name[0] != '\0' ? entry->alias_generator_name : NULL, entry->extra_name);
}

/*
 * Parses the configs of a class once and caches them. A parse that fails
 * (pending exception) is never cached, so the error keeps firing.
 */
static as_configs_cache_entry *get_configs_entry(zend_class_entry *model_ce, bool *failed)
{
    *failed = false;

    if (AS_G(as_configs_cache) != NULL) {
        as_configs_cache_entry *cached = zend_hash_index_find_ptr(AS_G(as_configs_cache), (zend_ulong)(uintptr_t)model_ce);
        if (cached != NULL) {
            return cached;
        }
    }

    as_configs_cache_entry new_entry;
    as_parse_configs(model_ce, &new_entry.properties, new_entry.alias_generator_name, new_entry.extra_name);

    if (UNEXPECTED(EG(exception) != NULL)) {
        *failed = true;
        return NULL;
    }

    if (AS_G(as_configs_cache) == NULL) {
        AS_G(as_configs_cache) = emalloc(sizeof(HashTable));
        zend_hash_init(AS_G(as_configs_cache), 8, NULL, as_configs_cache_entry_dtor, 0);
    }

    as_configs_cache_entry *entry = emalloc(sizeof(as_configs_cache_entry));
    memcpy(entry, &new_entry, sizeof(as_configs_cache_entry));

    return zend_hash_index_add_ptr(AS_G(as_configs_cache), (zend_ulong)(uintptr_t)model_ce, entry);
}

/*
 * Reads a bool option. Attribute arguments bypass the engine's parameter
 * type checks, so a truthy string would silently flip a flag: only real
 * booleans are accepted, like the option table documents.
 */
static bool parse_bool_option(zval *arg_val, int argument_number, const char *name, bool *target)
{
    if (Z_TYPE_P(arg_val) != IS_TRUE && Z_TYPE_P(arg_val) != IS_FALSE) {
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "Attributes\\Strictify\\Configs::__construct(): Argument #%d ($%s) must be of type bool, %s given", argument_number, name, as_value_type_name(arg_val)
        );
        return false;
    }

    *target = Z_TYPE_P(arg_val) == IS_TRUE;
    return true;
}

/*
 * Reads a ?string option: null keeps it unset (empty pretty name), anything
 * else must be a string.
 */
static bool parse_string_option(zval *arg_val, int argument_number, const char *name, char *pretty_name, size_t pretty_name_size)
{
    pretty_name[0] = '\0';

    if (Z_TYPE_P(arg_val) == IS_NULL) {
        return true;
    }

    if (Z_TYPE_P(arg_val) != IS_STRING) {
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "Attributes\\Strictify\\Configs::__construct(): Argument #%d ($%s) must be of type ?string, %s given", argument_number, name, as_value_type_name(arg_val)
        );
        return false;
    }

    if (Z_STRLEN_P(arg_val) >= pretty_name_size) {
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "Attributes\\Strictify\\Configs::__construct(): Argument #%d ($%s) must not be longer than %zu characters", argument_number, name, pretty_name_size - 1
        );
        return false;
    }

    strcpy(pretty_name, Z_STRVAL_P(arg_val));
    return true;
}

static void update_model_properties(zend_object *this, as_configs_properties *properties, char *pretty_alias_generator, char *pretty_extra)
{
    if (pretty_alias_generator == NULL) {
        zend_update_property_null(AS_Configs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1);
    } else {
        zend_update_property_string(AS_Configs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1, pretty_alias_generator);
    }

    zend_update_property_bool(AS_Configs_ce, this, "strToLower", sizeof("strToLower") - 1, properties->str_to_lower);
    zend_update_property_bool(AS_Configs_ce, this, "strToUpper", sizeof("strToUpper") - 1, properties->str_to_upper);
    zend_update_property_bool(AS_Configs_ce, this, "stripWhitespace", sizeof("stripWhitespace") - 1, properties->strip_whitespace);
    zend_update_property_string(AS_Configs_ce, this, "extra", sizeof("extra") - 1, pretty_extra);
    zend_update_property_bool(AS_Configs_ce, this, "strict", sizeof("strict") - 1, properties->strict);
    zend_update_property_bool(AS_Configs_ce, this, "stopAtFirstError", sizeof("stopAtFirstError") - 1, properties->stop_first_error);
}

static zend_always_inline void set_default_properties(as_configs_properties *properties)
{
    properties->alias_generator = false;
    properties->str_to_lower = false;
    properties->str_to_upper = false;
    properties->strip_whitespace = false;
    properties->extra = '\0'; // null: resolved per model class at validation time
    properties->strict = true;
    properties->stop_first_error = false;
}

/*
 * Lowercases an option value in place: the option tables, the resolved
 * property flags and the getters all use the normalized spelling, so
 * 'SNAKE' and 'snake' behave (and report) the same.
 */
static zend_always_inline void normalize_option(char *option)
{
    for (char *c = option; *c != '\0'; c++) {
        *c = (char)tolower((unsigned char)*c);
    }
}

static bool validate_alias_generator(char *pretty_alias_generator, zend_class_entry *exception_ce)
{
    char *all_pretty_alias[] = {"pascal", "camel", "snake", "kebab"};
    as_invalid_method_parameter invalid_parameter_error = {.class_name = "Attributes\\Strictify\\Configs", .method_name = "__construct()", .parameter_number = 1};
    return as_validate_method_parameter(pretty_alias_generator, all_pretty_alias, 4, &invalid_parameter_error, exception_ce);
}

static bool validate_extra(char *pretty_extra, zend_class_entry *exception_ce)
{
    char *all_pretty_extra[] = {"ignore", "forbid", "allow"};
    as_invalid_method_parameter invalid_parameter_error = {.class_name = "Attributes\\Strictify\\Configs", .method_name = "__construct()", .parameter_number = 5};
    return as_validate_method_parameter(pretty_extra, all_pretty_extra, 3, &invalid_parameter_error, exception_ce);
}

/*
 * The public constructor: the same option rules the attribute goes through,
 * with the exception class the pure-PHP implementation uses for a value the
 * caller passed by hand. Omitted options keep the declared defaults, and a
 * null $aliasGenerator/$extra stays null rather than being resolved per
 * model class (that resolution only happens for the attribute).
 */
ZEND_METHOD(AS_Configs, __construct)
{
    zend_string *alias_generator = NULL;
    bool str_to_lower = false;
    bool str_to_upper = false;
    bool strip_whitespace = false;
    zend_string *extra = NULL;
    bool strict = true;
    bool stop_at_first_error = false;

    ZEND_PARSE_PARAMETERS_START(0, 7)
    Z_PARAM_OPTIONAL
    Z_PARAM_STR_OR_NULL(alias_generator)
    Z_PARAM_BOOL(str_to_lower)
    Z_PARAM_BOOL(str_to_upper)
    Z_PARAM_BOOL(strip_whitespace)
    Z_PARAM_STR_OR_NULL(extra)
    Z_PARAM_BOOL(strict)
    Z_PARAM_BOOL(stop_at_first_error)
    ZEND_PARSE_PARAMETERS_END();

    zend_object *this = Z_OBJ_P(getThis());

    if (alias_generator == NULL) {
        zend_update_property_null(AS_Configs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1);
    } else {
        zend_string *normalized = zend_string_tolower(alias_generator);
        if (!validate_alias_generator(ZSTR_VAL(normalized), zend_ce_value_error)) {
            zend_string_release(normalized);
            RETURN_THROWS();
        }
        zend_update_property_str(AS_Configs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1, normalized);
        zend_string_release(normalized);
    }

    if (extra == NULL) {
        zend_update_property_null(AS_Configs_ce, this, "extra", sizeof("extra") - 1);
    } else {
        zend_string *normalized = zend_string_tolower(extra);
        if (!validate_extra(ZSTR_VAL(normalized), zend_ce_value_error)) {
            zend_string_release(normalized);
            RETURN_THROWS();
        }
        zend_update_property_str(AS_Configs_ce, this, "extra", sizeof("extra") - 1, normalized);
        zend_string_release(normalized);
    }

    zend_update_property_bool(AS_Configs_ce, this, "strToLower", sizeof("strToLower") - 1, str_to_lower);
    zend_update_property_bool(AS_Configs_ce, this, "strToUpper", sizeof("strToUpper") - 1, str_to_upper);
    zend_update_property_bool(AS_Configs_ce, this, "stripWhitespace", sizeof("stripWhitespace") - 1, strip_whitespace);
    zend_update_property_bool(AS_Configs_ce, this, "strict", sizeof("strict") - 1, strict);
    zend_update_property_bool(AS_Configs_ce, this, "stopAtFirstError", sizeof("stopAtFirstError") - 1, stop_at_first_error);
}

static zend_always_inline void declare_typed_property_bool(const char *name, size_t length, bool default_value)
{
    zval z_default_value;
    ZVAL_BOOL(&z_default_value, default_value);
    declare_typed_property(name, length, &z_default_value, MAY_BE_BOOL, ZEND_ACC_PRIVATE);
}

static zend_always_inline void declare_typed_property_string(const char *name, size_t length, char *default_value, size_t default_length, bool allow_null)
{
    zval z_default_value;
    if (default_value == NULL)
        ZVAL_NULL(&z_default_value);
    else {
        zend_string *default_string = zend_string_init(default_value, default_length, 1);
        ZVAL_STR(&z_default_value, default_string);
    }

    zend_uchar type = allow_null ? MAY_BE_STRING | MAY_BE_NULL : MAY_BE_STRING;
    declare_typed_property(name, length, &z_default_value, type, ZEND_ACC_PRIVATE);
}

static zend_always_inline void declare_typed_property(const char *name, size_t length, zval *default_value, int type, int visibility)
{
    zend_type property_type = (zend_type)ZEND_TYPE_INIT_MASK(type);
    zend_string *property_name = zend_string_init(name, length, 1);
    zend_declare_typed_property(AS_Configs_ce, property_name, default_value, visibility, NULL, property_type);
    zend_string_release(property_name);
}

/**
 * Walks up the inheritance chain to find the first Configs attribute
 */
static zend_attribute *get_configs_attribute(zend_class_entry *base_model_class_entry)
{
    zend_class_entry *current_ce = base_model_class_entry;
    zend_attribute *configs_attr = NULL;
    while (current_ce != NULL) {
        if (current_ce->attributes != NULL) {
            configs_attr = zend_get_attribute_str(current_ce->attributes, "attributes\\strictify\\configs", sizeof("attributes\\strictify\\configs") - 1);
            if (configs_attr != NULL) {
                return configs_attr;
            }
        }
        current_ce = current_ce->parent;
    }

    return NULL;
}

static int get_argument_index_by_name(zend_string *name)
{
    size_t len = ZSTR_LEN(name);
    const char *val = ZSTR_VAL(name);

    switch (len) {
        case 14: // "aliasGenerator"
            if (memcmp(val, "aliasGenerator", 14) == 0)
                return 0;
            break;

        case 10: // "strToLower", "strToUpper"
            // Both are length 10. Check the 4th character ('L' vs 'U') to differentiate instantly.
            if (val[5] == 'L' && memcmp(val, "strToLower", 10) == 0)
                return 1;
            if (val[5] == 'U' && memcmp(val, "strToUpper", 10) == 0)
                return 2;
            break;

        case 15: // "stripWhitespace"
            if (memcmp(val, "stripWhitespace", 15) == 0)
                return 3;
            break;

        case 5: // "extra"
            if (memcmp(val, "extra", 5) == 0)
                return 4;
            break;

        case 6: // "strict"
            if (memcmp(val, "strict", 6) == 0)
                return 5;
            break;

        case 16: // "stopAtFirstError"
            if (memcmp(val, "stopAtFirstError", 16) == 0)
                return 6;
            break;
    }

    zend_throw_exception_ex(zend_ce_error, 0, "Unknown named parameter $%s", ZSTR_VAL(name));
    return -1;
}

#undef AS_GET_PROPERTY_AND_RETURN
