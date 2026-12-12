#include "as_call_configs.h"
#include "as_exception.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_exceptions.h"
#include "helpers/as_error_messages.h"
#include "helpers/as_options.h"
#include <ctype.h>
#include "Zend/zend_types.h"

zend_class_entry *AS_CallConfigs_ce;

static bool parse_call_configs_attribute(zend_attribute *configs_attr, zend_class_entry *scope, as_model_configs_properties *properties);
static bool parse_bool_option(zval *arg_val, int argument_number, const char *name, bool *target);
static bool parse_alias_generator(zval *arg_val, char *pretty_alias_generator);
static bool validate_alias_generator(char *pretty_alias_generator, zend_class_entry *exception_ce);
static const char *pretty_alias_generator_name(char alias_generator);
static zend_always_inline void set_default_properties(as_model_configs_properties *properties);
static zend_always_inline void normalize_option(char *option);
static zend_always_inline void declare_typed_property_bool(const char *name, size_t length, bool default_value);
static zend_always_inline void declare_typed_property_string(const char *name, size_t length, char *default_value, size_t default_length, bool allow_null);
static zend_always_inline void declare_typed_property(const char *name, size_t length, zval *default_value, int type, int visibility);
static int get_argument_index_by_name(zend_string *name);

/**
 * Reads a property from the current object and returns it.
 * Used by all getter methods in this class.
 */
#define AS_GET_PROPERTY_AND_RETURN(prop_name)                                                                    \
    ZEND_PARSE_PARAMETERS_NONE();                                                                                \
    zval rv, *value;                                                                                             \
    value = zend_read_property(AS_CallConfigs_ce, Z_OBJ_P(getThis()), prop_name, sizeof(prop_name) - 1, 1, &rv); \
    RETURN_COPY_DEREF(value)

ZEND_METHOD(AS_CallConfigs, getAliasGenerator)
{
    AS_GET_PROPERTY_AND_RETURN("aliasGenerator");
}

ZEND_METHOD(AS_CallConfigs, isStrToLower)
{
    AS_GET_PROPERTY_AND_RETURN("strToLower");
}

ZEND_METHOD(AS_CallConfigs, isStrToUpper)
{
    AS_GET_PROPERTY_AND_RETURN("strToUpper");
}

ZEND_METHOD(AS_CallConfigs, isStripWhitespace)
{
    AS_GET_PROPERTY_AND_RETURN("stripWhitespace");
}

ZEND_METHOD(AS_CallConfigs, isStrict)
{
    AS_GET_PROPERTY_AND_RETURN("strict");
}

/* Registration function */
void as_register_CallConfigs_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "CallConfigs", class_AS_CallConfigs_methods);
    AS_CallConfigs_ce = zend_register_internal_class_ex(&ce, NULL);
    ZEND_ASSERT(AS_CallConfigs_ce != NULL);
    AS_CallConfigs_ce->ce_flags |= ZEND_ACC_FINAL;

    /* Declare properties */
    declare_typed_property_string("aliasGenerator", sizeof("aliasGenerator") - 1, NULL, 0, true);
    declare_typed_property_bool("strToLower", sizeof("strToLower") - 1, false);
    declare_typed_property_bool("strToUpper", sizeof("strToUpper") - 1, false);
    declare_typed_property_bool("stripWhitespace", sizeof("stripWhitespace") - 1, false);
    declare_typed_property_bool("strict", sizeof("strict") - 1, true);

    /* Register as an internal attribute that targets a callable */
    zend_internal_attribute_register(AS_CallConfigs_ce, ZEND_ATTRIBUTE_TARGET_FUNCTION | ZEND_ATTRIBUTE_TARGET_METHOD);
}

/*
 * Resolves the #[CallConfigs] attribute of a callable, read from the table the
 * engine keeps function attributes in.
 */
bool as_get_call_configs(zend_function *function, as_model_configs_properties *properties)
{
    set_default_properties(properties);

    if (function->common.attributes == NULL) {
        return true;
    }

    zend_attribute *configs_attr = zend_get_attribute_str(function->common.attributes, "attributes\\strictify\\callconfigs", sizeof("attributes\\strictify\\callconfigs") - 1);

    if (configs_attr == NULL) {
        return true;
    }

    return parse_call_configs_attribute(configs_attr, function->common.scope, properties);
}

/*
 * The options of a callable, materialized for the config-aware constraints of
 * its parameters: they read the same values the attribute declares.
 */
void as_build_call_configs(zval *configs, const as_model_configs_properties *properties)
{
    object_init_ex(configs, AS_CallConfigs_ce);

    zend_object *this = Z_OBJ_P(configs);
    const char *alias_generator = pretty_alias_generator_name(properties->alias_generator);

    if (alias_generator == NULL) {
        zend_update_property_null(AS_CallConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1);
    } else {
        zend_update_property_string(AS_CallConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1, alias_generator);
    }

    zend_update_property_bool(AS_CallConfigs_ce, this, "strToLower", sizeof("strToLower") - 1, properties->str_to_lower);
    zend_update_property_bool(AS_CallConfigs_ce, this, "strToUpper", sizeof("strToUpper") - 1, properties->str_to_upper);
    zend_update_property_bool(AS_CallConfigs_ce, this, "stripWhitespace", sizeof("stripWhitespace") - 1, properties->strip_whitespace);
    zend_update_property_bool(AS_CallConfigs_ce, this, "strict", sizeof("strict") - 1, properties->strict);
}

/*
 * Applies the arguments of a #[CallConfigs] attribute to $properties, resolving
 * $scope for a class constant or a ::class name an argument uses.
 *
 * Returns false with a pending exception for an unknown named argument or an
 * option value of the wrong type.
 */
static bool parse_call_configs_attribute(zend_attribute *configs_attr, zend_class_entry *scope, as_model_configs_properties *properties)
{
    char alias_generator_name[AS_PRETTY_NAME_SIZE];

    for (uint32_t i = 0; i < configs_attr->argc; i++) {
        zval arg_val;
        if (zend_get_attribute_value(&arg_val, configs_attr, i, scope) != SUCCESS)
            continue;

        zend_attribute_arg argument = configs_attr->args[i];
        int index = argument.name == NULL ? (int)i : get_argument_index_by_name(argument.name);
        if (index < 0) {
            zval_ptr_dtor(&arg_val);
            return false;
        }

        switch (index) {
            case 0: /* aliasGenerator */
                if (!parse_alias_generator(&arg_val, alias_generator_name)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                if (alias_generator_name[0] != '\0') {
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
            case 4: /* strict */
                if (!parse_bool_option(&arg_val, 5, "strict", &properties->strict)) {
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

static zend_always_inline void set_default_properties(as_model_configs_properties *properties)
{
    properties->alias_generator = false;
    properties->str_to_lower = false;
    properties->str_to_upper = false;
    properties->strip_whitespace = false;
    properties->extra = '\0';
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

/*
 * Reads a bool option. Attribute arguments bypass the engine's parameter type
 * checks, so a truthy string would silently flip a flag: only real booleans are
 * accepted, like the option table documents.
 */
static bool parse_bool_option(zval *arg_val, int argument_number, const char *name, bool *target)
{
    if (Z_TYPE_P(arg_val) != IS_TRUE && Z_TYPE_P(arg_val) != IS_FALSE) {
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "Attributes\\Strictify\\CallConfigs::__construct(): Argument #%d ($%s) must be of type bool, %s given", argument_number, name, as_value_type_name(arg_val)
        );
        return false;
    }

    *target = Z_TYPE_P(arg_val) == IS_TRUE;
    return true;
}

/*
 * Reads the ?string aliasGenerator option: null leaves it unset (empty pretty
 * name), anything else must name one of the generators.
 */
static bool parse_alias_generator(zval *arg_val, char *pretty_alias_generator)
{
    pretty_alias_generator[0] = '\0';

    if (Z_TYPE_P(arg_val) == IS_NULL) {
        return true;
    }

    if (Z_TYPE_P(arg_val) != IS_STRING) {
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "Attributes\\Strictify\\CallConfigs::__construct(): Argument #1 ($aliasGenerator) must be of type ?string, %s given", as_value_type_name(arg_val)
        );
        return false;
    }

    if (Z_STRLEN_P(arg_val) >= AS_PRETTY_NAME_SIZE) {
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "Attributes\\Strictify\\CallConfigs::__construct(): Argument #1 ($aliasGenerator) must not be longer than %zu characters", AS_PRETTY_NAME_SIZE - 1
        );
        return false;
    }

    strcpy(pretty_alias_generator, Z_STRVAL_P(arg_val));

    return validate_alias_generator(pretty_alias_generator, class_AS_Exceptions_InvalidBaseModelException);
}

static const char *pretty_alias_generator_name(char alias_generator)
{
    switch (alias_generator) {
        case AS_PASCAL_CASE:
            return "pascal";
        case AS_CAMEL_CASE:
            return "camel";
        case AS_SNAKE_CASE:
            return "snake";
        case AS_KEBAB_CASE:
            return "kebab";
        default:
            return NULL;
    }
}

static bool validate_alias_generator(char *pretty_alias_generator, zend_class_entry *exception_ce)
{
    char *all_pretty_alias[] = {"pascal", "camel", "snake", "kebab"};
    as_invalid_method_parameter invalid_parameter_error = {.class_name = "Attributes\\Strictify\\CallConfigs", .method_name = "__construct()", .parameter_number = 1};
    return as_validate_method_parameter(pretty_alias_generator, all_pretty_alias, 4, &invalid_parameter_error, exception_ce);
}

/*
 * The public constructor: the same option rules the attribute goes through,
 * with the exception class the pure-PHP implementation uses for a value the
 * caller passed by hand. Omitted options keep the declared defaults.
 */
ZEND_METHOD(AS_CallConfigs, __construct)
{
    zend_string *alias_generator = NULL;
    bool str_to_lower = false;
    bool str_to_upper = false;
    bool strip_whitespace = false;
    bool strict = true;

    ZEND_PARSE_PARAMETERS_START(0, 5)
    Z_PARAM_OPTIONAL
    Z_PARAM_STR_OR_NULL(alias_generator)
    Z_PARAM_BOOL(str_to_lower)
    Z_PARAM_BOOL(str_to_upper)
    Z_PARAM_BOOL(strip_whitespace)
    Z_PARAM_BOOL(strict)
    ZEND_PARSE_PARAMETERS_END();

    zend_object *this = Z_OBJ_P(getThis());

    if (alias_generator == NULL) {
        zend_update_property_null(AS_CallConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1);
    } else {
        zend_string *normalized = zend_string_tolower(alias_generator);
        if (!validate_alias_generator(ZSTR_VAL(normalized), zend_ce_value_error)) {
            zend_string_release(normalized);
            RETURN_THROWS();
        }
        zend_update_property_str(AS_CallConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1, normalized);
        zend_string_release(normalized);
    }

    zend_update_property_bool(AS_CallConfigs_ce, this, "strToLower", sizeof("strToLower") - 1, str_to_lower);
    zend_update_property_bool(AS_CallConfigs_ce, this, "strToUpper", sizeof("strToUpper") - 1, str_to_upper);
    zend_update_property_bool(AS_CallConfigs_ce, this, "stripWhitespace", sizeof("stripWhitespace") - 1, strip_whitespace);
    zend_update_property_bool(AS_CallConfigs_ce, this, "strict", sizeof("strict") - 1, strict);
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
    zend_declare_typed_property(AS_CallConfigs_ce, property_name, default_value, visibility, NULL, property_type);
    zend_string_release(property_name);
}

static int get_argument_index_by_name(zend_string *name)
{
    if (zend_string_equals_literal(name, "aliasGenerator")) {
        return 0;
    }
    if (zend_string_equals_literal(name, "strToLower")) {
        return 1;
    }
    if (zend_string_equals_literal(name, "strToUpper")) {
        return 2;
    }
    if (zend_string_equals_literal(name, "stripWhitespace")) {
        return 3;
    }
    if (zend_string_equals_literal(name, "strict")) {
        return 4;
    }

    zend_throw_exception_ex(zend_ce_error, 0, "Unknown named parameter $%s", ZSTR_VAL(name));
    return -1;
}

#undef AS_GET_PROPERTY_AND_RETURN
