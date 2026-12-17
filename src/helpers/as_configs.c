#include "as_configs.h"
#include "as_error_messages.h"
#include "as_options.h"
#include "../as_exception.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_exceptions.h"
#include <ctype.h>
#include <string.h>

void as_set_configs_defaults(as_model_configs_properties *properties)
{
    properties->alias_generator = false;
    properties->str_to_lower = false;
    properties->str_to_upper = false;
    properties->strip_whitespace = false;
    properties->extra = '\0'; // null: resolved per model class at validation time
    properties->strict = true;
    properties->strict_declared = true;
    properties->stop_first_error = false;
}

void as_normalize_configs_option(char *option)
{
    for (char *c = option; *c != '\0'; c++) {
        *c = (char)tolower((unsigned char)*c);
    }
}

bool as_parse_configs_bool_option(zval *arg_val, int argument_number, const char *name, const char *class_name, bool *target)
{
    if (Z_TYPE_P(arg_val) != IS_TRUE && Z_TYPE_P(arg_val) != IS_FALSE) {
        zend_throw_exception_ex(class_AS_Exceptions_InvalidBaseModelException, 0, "%s::__construct(): Argument #%d ($%s) must be of type bool, %s given", class_name, argument_number, name, as_value_type_name(arg_val));
        return false;
    }

    *target = Z_TYPE_P(arg_val) == IS_TRUE;
    return true;
}

bool as_parse_configs_string_option(zval *arg_val, int argument_number, const char *name, const char *class_name, char *pretty_name, size_t pretty_name_size)
{
    pretty_name[0] = '\0';

    if (Z_TYPE_P(arg_val) == IS_NULL) {
        return true;
    }

    if (Z_TYPE_P(arg_val) != IS_STRING) {
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "%s::__construct(): Argument #%d ($%s) must be of type ?string, %s given", class_name, argument_number, name, as_value_type_name(arg_val)
        );
        return false;
    }

    if (Z_STRLEN_P(arg_val) >= pretty_name_size) {
        zend_throw_exception_ex(class_AS_Exceptions_InvalidBaseModelException, 0, "%s::__construct(): Argument #%d ($%s) must not be longer than %zu characters", class_name, argument_number, name, pretty_name_size - 1);
        return false;
    }

    strcpy(pretty_name, Z_STRVAL_P(arg_val));
    return true;
}

bool as_validate_configs_alias_generator(char *pretty_alias_generator, const char *class_name, int parameter_number, zend_class_entry *exception_ce)
{
    char *all_pretty_alias[] = {"pascal", "camel", "snake", "kebab"};
    as_invalid_method_parameter invalid_parameter_error = {.class_name = (char *)class_name, .method_name = "__construct()", .parameter_number = parameter_number};
    return as_validate_method_parameter(pretty_alias_generator, all_pretty_alias, 4, &invalid_parameter_error, exception_ce);
}

void as_declare_configs_bool_property(zend_class_entry *ce, const char *name, size_t length, bool default_value)
{
    zval z_default_value;
    ZVAL_BOOL(&z_default_value, default_value);
    as_declare_configs_property(ce, name, length, &z_default_value, MAY_BE_BOOL, ZEND_ACC_PRIVATE);
}

void as_declare_configs_string_property(zend_class_entry *ce, const char *name, size_t length, char *default_value, size_t default_length, bool allow_null)
{
    zval z_default_value;
    if (default_value == NULL) {
        ZVAL_NULL(&z_default_value);
    } else {
        zend_string *default_string = zend_string_init(default_value, default_length, 1);
        ZVAL_STR(&z_default_value, default_string);
    }

    zend_uchar type = allow_null ? MAY_BE_STRING | MAY_BE_NULL : MAY_BE_STRING;
    as_declare_configs_property(ce, name, length, &z_default_value, type, ZEND_ACC_PRIVATE);
}

void as_declare_configs_property(zend_class_entry *ce, const char *name, size_t length, zval *default_value, int type, int visibility)
{
    zend_type property_type = (zend_type)ZEND_TYPE_INIT_MASK(type);
    zend_string *property_name = zend_string_init(name, length, 1);
    zend_declare_typed_property(ce, property_name, default_value, visibility, NULL, property_type);
    zend_string_release(property_name);
}
