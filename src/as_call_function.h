#ifndef AS_CALL_FUNCTION_H
#define AS_CALL_FUNCTION_H

#include "php.h"
#include "helpers/as_configs.h"

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_AS_call, 0, 2, IS_MIXED, 0)
ZEND_ARG_TYPE_MASK(0, function, MAY_BE_STRING | MAY_BE_CALLABLE, NULL)
ZEND_ARG_TYPE_INFO(0, params, IS_ARRAY, 0)
ZEND_ARG_OBJ_TYPE_MASK(0, dependencies, Attributes\\Strictify\\ContainerInterface, MAY_BE_ARRAY, "[]")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, maxDepth, IS_LONG, 0, "512")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, strict, _IS_BOOL, 1, "null")
ZEND_END_ARG_INFO()

ZEND_FUNCTION(call);

/*
 * The type check of one parameter value, shared with the code that resolves the
 * arguments of a #[Depends] factory: strict requires the declared type, loose
 * coerces a scalar. Only scalars are checked, so an array, an object or a
 * resource is left to the engine. A mismatch throws a ValidationException under
 * $field_name.
 */
bool as_validate_parameter_type(zend_function *function, uint32_t index, zend_string *field_name, zval *value, const as_model_configs_properties *configs);

#endif /* AS_CALL_FUNCTION_H */
