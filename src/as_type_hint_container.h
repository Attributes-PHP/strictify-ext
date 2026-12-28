#ifndef AS_TYPE_HINT_CONTAINER_H
#define AS_TYPE_HINT_CONTAINER_H

#include "php.h"

/* Class entry */
extern zend_class_entry *AS_TypeHintContainer_ce;

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_TypeHintContainer___construct, 0, 0, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, definitions, IS_ARRAY, 0, "[]")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_TypeHintContainer_get, 0, 2, IS_MIXED, 0)
ZEND_ARG_TYPE_MASK(0, id, MAY_BE_STRING | MAY_BE_LONG, NULL)
/* The class list is stringified: the spaces clang-format would add around the
 * pipe become part of the resolved class names, so the line stays untouched. */
/* clang-format off */
ZEND_ARG_OBJ_TYPE_MASK(0, reflection, ReflectionParameter|ReflectionProperty, 0, NULL)
/* clang-format on */
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, typeHint, IS_STRING, 1, "null")
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_TypeHintContainer, __construct);
ZEND_METHOD(AS_TypeHintContainer, get);

static const zend_function_entry class_AS_TypeHintContainer_methods[] = {ZEND_ME(AS_TypeHintContainer, __construct, arginfo_class_AS_TypeHintContainer___construct, ZEND_ACC_PUBLIC)
                                                                             ZEND_ME(AS_TypeHintContainer, get, arginfo_class_AS_TypeHintContainer_get, ZEND_ACC_PUBLIC) ZEND_FE_END};

/* Registration function */
void as_register_TypeHintContainer_class(void);

#endif /* AS_TYPE_HINT_CONTAINER_H */
