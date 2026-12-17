#include "as_model_configs.h"
#include "as_exception.h"
#include "as_globals.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_exceptions.h"
#include "helpers/as_configs.h"
#include "helpers/as_error_messages.h"
#include "helpers/as_options.h"
#include <ctype.h>
#include "Zend/zend_type_info.h"
#include "Zend/zend_types.h"

zend_class_entry *AS_ModelConfigs_ce;

#define AS_MODEL_CONFIGS_CLASS_NAME "Attributes\\Strictify\\ModelConfigs"

/*
 * Cache of parsed ModelConfigs properties, stored in the module globals
 * (see as_globals.h) and keyed by the model class entry: attribute
 * arguments never change within a request, so the attribute walk and
 * the argument evaluation run once per class. Entries are freed at
 * request shutdown.
 */
typedef struct {
    as_model_configs_properties properties;
    char alias_generator_name[AS_PRETTY_NAME_SIZE]; // pretty name, "" when unset
    char extra_name[AS_PRETTY_NAME_SIZE];
} as_model_configs_cache_entry;

static void as_model_configs_cache_entry_dtor(zval *entry);
static void as_parse_model_configs(zend_class_entry *model_ce, as_model_configs_properties *properties, char *alias_generator_name, char *extra_name);
static as_model_configs_cache_entry *get_configs_entry(zend_class_entry *model_ce, bool *failed);
static void update_model_properties(zend_object *this, as_model_configs_properties *properties, char *pretty_alias_generator, char *pretty_extra);
static bool validate_extra(char *pretty_extra, zend_class_entry *exception_ce);
static zend_attribute *get_model_configs_attribute(zend_class_entry *base_model_class_entry);
static int get_argument_index_by_name(zend_string *name);

static void as_model_configs_cache_entry_dtor(zval *entry)
{
    efree(Z_PTR_P(entry));
}

void as_clear_model_configs_cache(void)
{
    if (AS_G(as_model_configs_cache) != NULL) {
        zend_hash_destroy(AS_G(as_model_configs_cache));
        efree(AS_G(as_model_configs_cache));
        AS_G(as_model_configs_cache) = NULL;
    }
}

ZEND_METHOD(AS_ModelConfigs, getAliasGenerator)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_ModelConfigs_ce, "aliasGenerator");
}

ZEND_METHOD(AS_ModelConfigs, isStrToLower)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_ModelConfigs_ce, "strToLower");
}

ZEND_METHOD(AS_ModelConfigs, isStrToUpper)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_ModelConfigs_ce, "strToUpper");
}

ZEND_METHOD(AS_ModelConfigs, isStripWhitespace)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_ModelConfigs_ce, "stripWhitespace");
}

ZEND_METHOD(AS_ModelConfigs, getExtra)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_ModelConfigs_ce, "extra");
}

ZEND_METHOD(AS_ModelConfigs, isStrict)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_ModelConfigs_ce, "strict");
}

ZEND_METHOD(AS_ModelConfigs, isStopAtFirstError)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_ModelConfigs_ce, "stopAtFirstError");
}

/* Registration function */
void as_register_ModelConfigs_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "ModelConfigs", class_AS_ModelConfigs_methods);
    AS_ModelConfigs_ce = zend_register_internal_class_ex(&ce, NULL);
    ZEND_ASSERT(AS_ModelConfigs_ce != NULL);
    AS_ModelConfigs_ce->ce_flags |= ZEND_ACC_FINAL;

    /* Declare properties */
    as_declare_configs_string_property(AS_ModelConfigs_ce, "aliasGenerator", sizeof("aliasGenerator") - 1, NULL, 0, true);
    as_declare_configs_bool_property(AS_ModelConfigs_ce, "strToLower", sizeof("strToLower") - 1, false);
    as_declare_configs_bool_property(AS_ModelConfigs_ce, "strToUpper", sizeof("strToUpper") - 1, false);
    as_declare_configs_bool_property(AS_ModelConfigs_ce, "stripWhitespace", sizeof("stripWhitespace") - 1, false);
    as_declare_configs_string_property(AS_ModelConfigs_ce, "extra", sizeof("extra") - 1, NULL, 0, true);
    zval strict_default;
    ZVAL_NULL(&strict_default);
    as_declare_configs_property(AS_ModelConfigs_ce, "strict", sizeof("strict") - 1, &strict_default, MAY_BE_BOOL | MAY_BE_NULL, ZEND_ACC_PRIVATE);
    as_declare_configs_bool_property(AS_ModelConfigs_ce, "stopAtFirstError", sizeof("stopAtFirstError") - 1, false);

    /* Register as an internal attribute that targets a model class */
    zend_internal_attribute_register(AS_ModelConfigs_ce, ZEND_ATTRIBUTE_TARGET_CLASS);
}

/*
 * Applies the arguments of a #[ModelConfigs] attribute to $properties, resolving
 * $scope for a class constant or a ::class name an argument uses.
 *
 * A null (or omitted) extra is kept as-is and resolved per model class by
 * as_parse_model_configs(): 'allow' when the class carries
 * #[AllowDynamicProperties], 'ignore' otherwise.
 *
 * Returns false with a pending exception for an unknown named argument or an
 * option value of the wrong type.
 */
static bool parse_model_configs_attribute(zend_attribute *configs_attr, zend_class_entry *scope, as_model_configs_properties *properties, char *alias_generator_name, char *extra_name)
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
                if (!as_parse_configs_string_option(&arg_val, 1, "aliasGenerator", AS_MODEL_CONFIGS_CLASS_NAME, alias_generator_name, AS_PRETTY_NAME_SIZE)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                if (alias_generator_name[0] != '\0') {
                    if (!as_validate_configs_alias_generator(alias_generator_name, AS_MODEL_CONFIGS_CLASS_NAME, 1, class_AS_Exceptions_InvalidBaseModelException)) {
                        zval_ptr_dtor(&arg_val);
                        return false;
                    }

                    as_normalize_configs_option(alias_generator_name);
                    properties->alias_generator = alias_generator_name[0];
                }
                break;
            case 1: /* strToLower */
                if (!as_parse_configs_bool_option(&arg_val, 2, "strToLower", AS_MODEL_CONFIGS_CLASS_NAME, &properties->str_to_lower)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 2: /* strToUpper */
                if (!as_parse_configs_bool_option(&arg_val, 3, "strToUpper", AS_MODEL_CONFIGS_CLASS_NAME, &properties->str_to_upper)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 3: /* stripWhitespace */
                if (!as_parse_configs_bool_option(&arg_val, 4, "stripWhitespace", AS_MODEL_CONFIGS_CLASS_NAME, &properties->strip_whitespace)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 4: /* extra: a null value stays unset and resolves per class below */
                if (!as_parse_configs_string_option(&arg_val, 5, "extra", AS_MODEL_CONFIGS_CLASS_NAME, extra_name, AS_PRETTY_NAME_SIZE)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                if (extra_name[0] != '\0') {
                    if (!validate_extra(extra_name, class_AS_Exceptions_InvalidBaseModelException)) {
                        zval_ptr_dtor(&arg_val);
                        return false;
                    }

                    as_normalize_configs_option(extra_name);
                    properties->extra = extra_name[0];
                }
                break;
            case 5: /* strict */
                if (Z_TYPE(arg_val) == IS_NULL) {
                    break;
                }

                if (!as_parse_configs_bool_option(&arg_val, 6, "strict", AS_MODEL_CONFIGS_CLASS_NAME, &properties->strict)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }

                properties->strict_declared = true;
                break;
            case 6: /* stopAtFirstError */
                if (!as_parse_configs_bool_option(&arg_val, 7, "stopAtFirstError", AS_MODEL_CONFIGS_CLASS_NAME, &properties->stop_first_error)) {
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
 * Parses the ModelConfigs attribute of a model class into plain values.
 *
 * Inheritance is supported via the class hierarchy only: if Child extends
 * Parent and Parent has ModelConfigs, those configs are used for Child
 * unless Child overrides them with its own ModelConfigs. A nested model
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
static void as_parse_model_configs(zend_class_entry *model_ce, as_model_configs_properties *properties, char *alias_generator_name, char *extra_name)
{
    zend_attribute *configs_attr = get_model_configs_attribute(model_ce);

    as_set_configs_defaults(properties);
    // A ModelConfigs that declares no strict leaves the mode to the run
    properties->strict_declared = false;
    alias_generator_name[0] = '\0';
    extra_name[0] = '\0';

    if (configs_attr != NULL && !parse_model_configs_attribute(configs_attr, model_ce, properties, alias_generator_name, extra_name)) {
        return;
    }

    /* An omitted (or explicitly null) extra stays '\0' in the properties and
     * is resolved per model class at validation time (see
     * as_check_extra_fields), so each nested model checks its own
     * #[AllowDynamicProperties]. extra_name carries the per-class
     * resolved value for the ModelConfigs object (getExtra()). */
    if (extra_name[0] == '\0') {
        if (model_ce->ce_flags & ZEND_ACC_ALLOW_DYNAMIC_PROPERTIES) {
            strcpy(extra_name, "allow");
        } else {
            strcpy(extra_name, "ignore");
        }
    }
}

bool as_model_configs_strict(const as_model_configs_properties *properties)
{
    if (properties->strict_declared) {
        return properties->strict;
    }

    return AS_G(run_strict_active) ? AS_G(run_strict) : ZEND_ARG_USES_STRICT_TYPES();
}

/**
 * Resolves the validation configuration of a model class, parsed once and
 * cached per class entry. When build_object is true the ModelConfigs
 * instance is materialized as well (hooks receive it as an argument).
 */
void as_get_model_configs(zval *configs, zval *model, as_model_configs_properties *properties, bool build_object)
{
    bool failed = false;
    as_model_configs_cache_entry *entry = get_configs_entry(Z_OBJCE_P(model), &failed);

    if (entry == NULL) {
        as_set_configs_defaults(properties);
        ZVAL_UNDEF(configs);
        return;
    }

    *properties = entry->properties;

    if (!build_object) {
        ZVAL_UNDEF(configs);
        return;
    }

    // The object reports the mode the run validates in, while the cached
    // properties keep the declaration the plan is compiled from
    as_model_configs_properties reported = *properties;
    reported.strict = as_model_configs_strict(&reported);

    object_init_ex(configs, AS_ModelConfigs_ce);
    update_model_properties(Z_OBJ_P(configs), &reported, entry->alias_generator_name[0] != '\0' ? entry->alias_generator_name : NULL, entry->extra_name);
}

/*
 * Parses the configs of a class once and caches them. A parse that fails
 * (pending exception) is never cached, so the error keeps firing.
 */
static as_model_configs_cache_entry *get_configs_entry(zend_class_entry *model_ce, bool *failed)
{
    *failed = false;

    if (AS_G(as_model_configs_cache) != NULL) {
        as_model_configs_cache_entry *cached = zend_hash_index_find_ptr(AS_G(as_model_configs_cache), (zend_ulong)(uintptr_t)model_ce);
        if (cached != NULL) {
            return cached;
        }
    }

    as_model_configs_cache_entry new_entry;
    as_parse_model_configs(model_ce, &new_entry.properties, new_entry.alias_generator_name, new_entry.extra_name);

    if (UNEXPECTED(EG(exception) != NULL)) {
        *failed = true;
        return NULL;
    }

    if (AS_G(as_model_configs_cache) == NULL) {
        AS_G(as_model_configs_cache) = emalloc(sizeof(HashTable));
        zend_hash_init(AS_G(as_model_configs_cache), 8, NULL, as_model_configs_cache_entry_dtor, 0);
    }

    as_model_configs_cache_entry *entry = emalloc(sizeof(as_model_configs_cache_entry));
    memcpy(entry, &new_entry, sizeof(as_model_configs_cache_entry));

    return zend_hash_index_add_ptr(AS_G(as_model_configs_cache), (zend_ulong)(uintptr_t)model_ce, entry);
}

static void update_model_properties(zend_object *this, as_model_configs_properties *properties, char *pretty_alias_generator, char *pretty_extra)
{
    if (pretty_alias_generator == NULL) {
        zend_update_property_null(AS_ModelConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1);
    } else {
        zend_update_property_string(AS_ModelConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1, pretty_alias_generator);
    }

    zend_update_property_bool(AS_ModelConfigs_ce, this, "strToLower", sizeof("strToLower") - 1, properties->str_to_lower);
    zend_update_property_bool(AS_ModelConfigs_ce, this, "strToUpper", sizeof("strToUpper") - 1, properties->str_to_upper);
    zend_update_property_bool(AS_ModelConfigs_ce, this, "stripWhitespace", sizeof("stripWhitespace") - 1, properties->strip_whitespace);
    zend_update_property_string(AS_ModelConfigs_ce, this, "extra", sizeof("extra") - 1, pretty_extra);
    zend_update_property_bool(AS_ModelConfigs_ce, this, "strict", sizeof("strict") - 1, properties->strict);
    zend_update_property_bool(AS_ModelConfigs_ce, this, "stopAtFirstError", sizeof("stopAtFirstError") - 1, properties->stop_first_error);
}

static bool validate_extra(char *pretty_extra, zend_class_entry *exception_ce)
{
    char *all_pretty_extra[] = {"ignore", "forbid", "allow"};
    as_invalid_method_parameter invalid_parameter_error = {.class_name = "Attributes\\Strictify\\ModelConfigs", .method_name = "__construct()", .parameter_number = 5};
    return as_validate_method_parameter(pretty_extra, all_pretty_extra, 3, &invalid_parameter_error, exception_ce);
}

/*
 * The public constructor: the same option rules the attribute goes through,
 * with the exception class the pure-PHP implementation uses for a value the
 * caller passed by hand. Omitted options keep the declared defaults, and a
 * null $aliasGenerator/$extra stays null rather than being resolved per
 * model class (that resolution only happens for the attribute).
 */
ZEND_METHOD(AS_ModelConfigs, __construct)
{
    zend_string *alias_generator = NULL;
    bool str_to_lower = false;
    bool str_to_upper = false;
    bool strip_whitespace = false;
    zend_string *extra = NULL;
    bool strict = false;
    bool strict_is_null = true;
    bool stop_at_first_error = false;

    ZEND_PARSE_PARAMETERS_START(0, 7)
    Z_PARAM_OPTIONAL
    Z_PARAM_STR_OR_NULL(alias_generator)
    Z_PARAM_BOOL(str_to_lower)
    Z_PARAM_BOOL(str_to_upper)
    Z_PARAM_BOOL(strip_whitespace)
    Z_PARAM_STR_OR_NULL(extra)
    Z_PARAM_BOOL_OR_NULL(strict, strict_is_null)
    Z_PARAM_BOOL(stop_at_first_error)
    ZEND_PARSE_PARAMETERS_END();

    zend_object *this = Z_OBJ_P(getThis());

    if (alias_generator == NULL) {
        zend_update_property_null(AS_ModelConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1);
    } else {
        zend_string *normalized = zend_string_tolower(alias_generator);
        if (!as_validate_configs_alias_generator(ZSTR_VAL(normalized), AS_MODEL_CONFIGS_CLASS_NAME, 1, zend_ce_value_error)) {
            zend_string_release(normalized);
            RETURN_THROWS();
        }
        zend_update_property_str(AS_ModelConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1, normalized);
        zend_string_release(normalized);
    }

    if (extra == NULL) {
        zend_update_property_null(AS_ModelConfigs_ce, this, "extra", sizeof("extra") - 1);
    } else {
        zend_string *normalized = zend_string_tolower(extra);
        if (!validate_extra(ZSTR_VAL(normalized), zend_ce_value_error)) {
            zend_string_release(normalized);
            RETURN_THROWS();
        }
        zend_update_property_str(AS_ModelConfigs_ce, this, "extra", sizeof("extra") - 1, normalized);
        zend_string_release(normalized);
    }

    zend_update_property_bool(AS_ModelConfigs_ce, this, "strToLower", sizeof("strToLower") - 1, str_to_lower);
    zend_update_property_bool(AS_ModelConfigs_ce, this, "strToUpper", sizeof("strToUpper") - 1, str_to_upper);
    zend_update_property_bool(AS_ModelConfigs_ce, this, "stripWhitespace", sizeof("stripWhitespace") - 1, strip_whitespace);
    if (strict_is_null) {
        zend_update_property_null(AS_ModelConfigs_ce, this, "strict", sizeof("strict") - 1);
    } else {
        zend_update_property_bool(AS_ModelConfigs_ce, this, "strict", sizeof("strict") - 1, strict);
    }
    zend_update_property_bool(AS_ModelConfigs_ce, this, "stopAtFirstError", sizeof("stopAtFirstError") - 1, stop_at_first_error);
}

/**
 * Walks up the inheritance chain to find the first ModelConfigs attribute
 */
static zend_attribute *get_model_configs_attribute(zend_class_entry *base_model_class_entry)
{
    zend_class_entry *current_ce = base_model_class_entry;
    zend_attribute *configs_attr = NULL;
    while (current_ce != NULL) {
        if (current_ce->attributes != NULL) {
            configs_attr = zend_get_attribute_str(current_ce->attributes, "attributes\\strictify\\modelconfigs", sizeof("attributes\\strictify\\modelconfigs") - 1);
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
