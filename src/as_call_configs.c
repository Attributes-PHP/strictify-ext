#include "as_call_configs.h"
#include "as_exception.h"
#include "as_validate_function.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_types.h"
#include "helpers/as_configs.h"
#include "helpers/as_error_messages.h"

zend_class_entry *AS_CallConfigs_ce;

#define AS_CALL_CONFIGS_CLASS_NAME "Attributes\\Strictify\\CallConfigs"

static bool parse_call_configs_attribute(zend_attribute *configs_attr, zend_class_entry *scope, as_model_configs_properties *properties);
static const char *pretty_alias_generator_name(char alias_generator);
static int get_argument_index_by_name(zend_string *name);

ZEND_METHOD(AS_CallConfigs, getAliasGenerator)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_CallConfigs_ce, "aliasGenerator");
}

ZEND_METHOD(AS_CallConfigs, isStrToLower)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_CallConfigs_ce, "strToLower");
}

ZEND_METHOD(AS_CallConfigs, isStrToUpper)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_CallConfigs_ce, "strToUpper");
}

ZEND_METHOD(AS_CallConfigs, isStripWhitespace)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_CallConfigs_ce, "stripWhitespace");
}

ZEND_METHOD(AS_CallConfigs, isStrict)
{
    AS_GET_CONFIGS_PROPERTY_AND_RETURN(AS_CallConfigs_ce, "strict");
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
    as_declare_configs_string_property(AS_CallConfigs_ce, "aliasGenerator", sizeof("aliasGenerator") - 1, NULL, 0, true);
    as_declare_configs_bool_property(AS_CallConfigs_ce, "strToLower", sizeof("strToLower") - 1, false);
    as_declare_configs_bool_property(AS_CallConfigs_ce, "strToUpper", sizeof("strToUpper") - 1, false);
    as_declare_configs_bool_property(AS_CallConfigs_ce, "stripWhitespace", sizeof("stripWhitespace") - 1, false);
    zval strict_default;
    ZVAL_NULL(&strict_default);
    as_declare_configs_property(AS_CallConfigs_ce, "strict", sizeof("strict") - 1, &strict_default, MAY_BE_BOOL | MAY_BE_NULL, ZEND_ACC_PRIVATE);

    /* Register as an internal attribute that targets a callable */
    zend_internal_attribute_register(AS_CallConfigs_ce, ZEND_ATTRIBUTE_TARGET_FUNCTION | ZEND_ATTRIBUTE_TARGET_METHOD);
}

/*
 * Resolves the #[CallConfigs] attribute of a callable, read from the table the
 * engine keeps function attributes in.
 */
bool as_get_call_configs(zend_function *function, as_model_configs_properties *properties)
{
    as_set_configs_defaults(properties);

    // A CallConfigs that declares no strict leaves the mode to the run: the
    // $strict argument of call(), else the strict_types of its caller
    properties->strict_declared = false;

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
                if (!as_parse_configs_string_option(&arg_val, 1, "aliasGenerator", AS_CALL_CONFIGS_CLASS_NAME, alias_generator_name, AS_PRETTY_NAME_SIZE)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                if (alias_generator_name[0] != '\0') {
                    if (!as_validate_configs_alias_generator(alias_generator_name, AS_CALL_CONFIGS_CLASS_NAME, 1, class_AS_Exceptions_InvalidBaseModelException)) {
                        zval_ptr_dtor(&arg_val);
                        return false;
                    }

                    as_normalize_configs_option(alias_generator_name);
                    properties->alias_generator = alias_generator_name[0];
                }
                break;
            case 1: /* strToLower */
                if (!as_parse_configs_bool_option(&arg_val, 2, "strToLower", AS_CALL_CONFIGS_CLASS_NAME, &properties->str_to_lower)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 2: /* strToUpper */
                if (!as_parse_configs_bool_option(&arg_val, 3, "strToUpper", AS_CALL_CONFIGS_CLASS_NAME, &properties->str_to_upper)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 3: /* stripWhitespace */
                if (!as_parse_configs_bool_option(&arg_val, 4, "stripWhitespace", AS_CALL_CONFIGS_CLASS_NAME, &properties->strip_whitespace)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }
                break;
            case 4: /* strict */
                if (Z_TYPE(arg_val) == IS_NULL) {
                    break;
                }

                if (!as_parse_configs_bool_option(&arg_val, 5, "strict", AS_CALL_CONFIGS_CLASS_NAME, &properties->strict)) {
                    zval_ptr_dtor(&arg_val);
                    return false;
                }

                properties->strict_declared = true;
                break;
            default:
                zval_ptr_dtor(&arg_val);
                return false;
        }
        zval_ptr_dtor(&arg_val);
    }
    return true;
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
    bool strict = false;
    bool strict_is_null = true;

    ZEND_PARSE_PARAMETERS_START(0, 5)
    Z_PARAM_OPTIONAL
    Z_PARAM_STR_OR_NULL(alias_generator)
    Z_PARAM_BOOL(str_to_lower)
    Z_PARAM_BOOL(str_to_upper)
    Z_PARAM_BOOL(strip_whitespace)
    Z_PARAM_BOOL_OR_NULL(strict, strict_is_null)
    ZEND_PARSE_PARAMETERS_END();

    zend_object *this = Z_OBJ_P(getThis());

    if (alias_generator == NULL) {
        zend_update_property_null(AS_CallConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1);
    } else {
        zend_string *normalized = zend_string_tolower(alias_generator);
        if (!as_validate_configs_alias_generator(ZSTR_VAL(normalized), AS_CALL_CONFIGS_CLASS_NAME, 1, zend_ce_value_error)) {
            zend_string_release(normalized);
            RETURN_THROWS();
        }
        zend_update_property_str(AS_CallConfigs_ce, this, "aliasGenerator", sizeof("aliasGenerator") - 1, normalized);
        zend_string_release(normalized);
    }

    zend_update_property_bool(AS_CallConfigs_ce, this, "strToLower", sizeof("strToLower") - 1, str_to_lower);
    zend_update_property_bool(AS_CallConfigs_ce, this, "strToUpper", sizeof("strToUpper") - 1, str_to_upper);
    zend_update_property_bool(AS_CallConfigs_ce, this, "stripWhitespace", sizeof("stripWhitespace") - 1, strip_whitespace);
    // isStrict() always reports a mode: an undeclared one resolves through the
    // run, and the strict_types of the calling file at the top
    zend_update_property_bool(AS_CallConfigs_ce, this, "strict", sizeof("strict") - 1, strict_is_null ? as_run_strict_mode() : strict);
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
