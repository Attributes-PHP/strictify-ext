#ifndef AS_CALL_CONFIGS_H
#define AS_CALL_CONFIGS_H

#include "php.h"
#include "Zend/zend_attributes.h"
#include "helpers/as_configs.h"

/* Class entry */
extern zend_class_entry *AS_CallConfigs_ce;

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_CallConfigs_getAliasGenerator, 0, 0, IS_STRING, 1)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_CallConfigs_isStrToLower, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_CallConfigs_isStrToUpper, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_CallConfigs_isStripWhitespace, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_CallConfigs_isStrict, 0, 0, _IS_BOOL, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_CallConfigs___construct, 0, 0, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, aliasGenerator, IS_STRING, 1, "null")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, strToLower, _IS_BOOL, 0, "false")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, strToUpper, _IS_BOOL, 0, "false")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, stripWhitespace, _IS_BOOL, 0, "false")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, strict, _IS_BOOL, 0, "true")
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_CallConfigs, __construct);
ZEND_METHOD(AS_CallConfigs, getAliasGenerator);
ZEND_METHOD(AS_CallConfigs, isStrToLower);
ZEND_METHOD(AS_CallConfigs, isStrToUpper);
ZEND_METHOD(AS_CallConfigs, isStripWhitespace);
ZEND_METHOD(AS_CallConfigs, isStrict);

static const zend_function_entry class_AS_CallConfigs_methods[] = {ZEND_ME(AS_CallConfigs, __construct, arginfo_class_AS_CallConfigs___construct, ZEND_ACC_PUBLIC)
                                                                       ZEND_ME(AS_CallConfigs, getAliasGenerator, arginfo_class_AS_CallConfigs_getAliasGenerator, ZEND_ACC_PUBLIC)
                                                                           ZEND_ME(AS_CallConfigs, isStrToLower, arginfo_class_AS_CallConfigs_isStrToLower, ZEND_ACC_PUBLIC)
                                                                               ZEND_ME(AS_CallConfigs, isStrToUpper, arginfo_class_AS_CallConfigs_isStrToUpper, ZEND_ACC_PUBLIC)
                                                                                   ZEND_ME(AS_CallConfigs, isStripWhitespace, arginfo_class_AS_CallConfigs_isStripWhitespace, ZEND_ACC_PUBLIC)
                                                                                       ZEND_ME(AS_CallConfigs, isStrict, arginfo_class_AS_CallConfigs_isStrict, ZEND_ACC_PUBLIC) ZEND_FE_END};

/* Registration function */
void as_register_CallConfigs_class(void);

/*
 * Resolves the #[CallConfigs] attribute of a callable — a function, a method or
 * a closure — into plain values. A callable without the attribute keeps the
 * declared defaults, strict included.
 *
 * Only the attribute of the callable itself is read: a method does not inherit
 * the #[ModelConfigs] of its class, since that one configures the class as a
 * model. aliasGenerator, strict and the string normalizations drive the
 * parameters the way they drive a model property; the options that describe a
 * model payload as a whole (extra, stopAtFirstError) belong to #[ModelConfigs]
 * alone.
 *
 * Returns false with a pending exception when an option value is invalid.
 */
bool as_get_call_configs(zend_function *function, as_model_configs_properties *properties);

/*
 * Builds the CallConfigs object handed to a config-aware constraint of a
 * parameter, the way validate() hands the model's ModelConfigs instance to the
 * constraints of a property. The caller owns $configs.
 */
void as_build_call_configs(zval *configs, const as_model_configs_properties *properties);

#endif /* AS_CALL_CONFIGS_H */
