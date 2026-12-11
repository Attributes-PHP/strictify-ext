#ifndef AS_CONFIG_H
#define AS_CONFIG_H

#include "php.h"
#include "Zend/zend_attributes.h"

/* Class entry */
extern zend_class_entry *AS_Configs_ce;

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Configs_getAliasGenerator, 0, 0, IS_STRING, 1)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Configs_isStrToLower, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Configs_isStrToUpper, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Configs_isStripWhitespace, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Configs_getExtra, 0, 0, IS_STRING, 1)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Configs_isStrict, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Configs_isStopAtFirstError, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_Configs___construct, 0, 0, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, aliasGenerator, IS_STRING, 1, "null")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, strToLower, _IS_BOOL, 0, "false")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, strToUpper, _IS_BOOL, 0, "false")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, stripWhitespace, _IS_BOOL, 0, "false")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, extra, IS_STRING, 1, "null")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, strict, _IS_BOOL, 0, "true")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, stopAtFirstError, _IS_BOOL, 0, "false")
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Configs, __construct);
ZEND_METHOD(AS_Configs, getAliasGenerator);
ZEND_METHOD(AS_Configs, isStrToLower);
ZEND_METHOD(AS_Configs, isStrToUpper);
ZEND_METHOD(AS_Configs, isStripWhitespace);
ZEND_METHOD(AS_Configs, getExtra);
ZEND_METHOD(AS_Configs, isStrict);
ZEND_METHOD(AS_Configs, isStopAtFirstError);

static const zend_function_entry class_AS_Configs_methods[] = {
    ZEND_ME(AS_Configs, __construct, arginfo_class_AS_Configs___construct, ZEND_ACC_PUBLIC) ZEND_ME(AS_Configs, getAliasGenerator, arginfo_class_AS_Configs_getAliasGenerator, ZEND_ACC_PUBLIC)
        ZEND_ME(AS_Configs, isStrToLower, arginfo_class_AS_Configs_isStrToLower, ZEND_ACC_PUBLIC) ZEND_ME(AS_Configs, isStrToUpper, arginfo_class_AS_Configs_isStrToUpper, ZEND_ACC_PUBLIC)
            ZEND_ME(AS_Configs, isStripWhitespace, arginfo_class_AS_Configs_isStripWhitespace, ZEND_ACC_PUBLIC) ZEND_ME(AS_Configs, getExtra, arginfo_class_AS_Configs_getExtra, ZEND_ACC_PUBLIC)
                ZEND_ME(AS_Configs, isStrict, arginfo_class_AS_Configs_isStrict, ZEND_ACC_PUBLIC) ZEND_ME(AS_Configs, isStopAtFirstError, arginfo_class_AS_Configs_isStopAtFirstError, ZEND_ACC_PUBLIC) ZEND_FE_END
};

// Alias
#define AS_PASCAL_CASE 'p'
#define AS_CAMEL_CASE  'c'
#define AS_SNAKE_CASE  's'
#define AS_KEBAB_CASE  'k'

// Extra
#define AS_IGNORE 'i'
#define AS_FORBID 'f'
#define AS_ALLOW  'a'

/* Buffer size of a resolved option name ("pascal", "forbid", ...) */
#define AS_PRETTY_NAME_SIZE 8

typedef struct {
    char alias_generator;
    bool str_to_lower;
    bool str_to_upper;
    bool strip_whitespace;
    char extra;
    bool strict;
    bool stop_first_error;
} as_configs_properties;

/* Registration function */
void as_register_Configs_class(void);
void as_get_configs(zval *configs, zval *model, as_configs_properties *properties, bool build_object);
void as_clear_configs_cache(void);

/*
 * Resolves the #[Configs] attribute of a callable — a function, a method or a
 * closure — into plain values. A callable without the attribute keeps the
 * declared defaults, strict included.
 *
 * Only the attribute of the callable itself is read: a method does not inherit
 * the #[Configs] of its class, since that one configures the class as a model.
 * The options that describe model payloads (aliasGenerator, extra, the string
 * normalizations, stopAtFirstError) have no parameter to apply to, so call()
 * ignores them; strict is the one that drives it.
 *
 * Returns false with a pending exception when an option value is invalid.
 */
bool as_get_function_configs(zend_function *function, as_configs_properties *properties);

#endif /* AS_CONFIG_H */
