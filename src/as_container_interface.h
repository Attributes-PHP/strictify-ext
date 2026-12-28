#ifndef AS_CONTAINER_INTERFACE_H
#define AS_CONTAINER_INTERFACE_H

#include "php.h"

/* Class entry */
extern zend_class_entry *AS_ContainerInterface_ce;

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_ContainerInterface_get, 0, 2, IS_MIXED, 0)
ZEND_ARG_TYPE_MASK(0, id, MAY_BE_STRING | MAY_BE_LONG, NULL)
/* The class list is stringified: the spaces clang-format would add around the
 * pipe become part of the resolved class names, so the line stays untouched. */
/* clang-format off */
ZEND_ARG_OBJ_TYPE_MASK(0, reflection, ReflectionParameter|ReflectionProperty, 0, NULL)
/* clang-format on */
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_ContainerInterface, get);

static const zend_function_entry class_AS_ContainerInterface_methods[] = {ZEND_ABSTRACT_ME_WITH_FLAGS(AS_ContainerInterface, get, arginfo_class_AS_ContainerInterface_get, ZEND_ACC_PUBLIC | ZEND_ACC_ABSTRACT)
                                                                              ZEND_FE_END};

/* Registration function */
void as_register_ContainerInterface_interface(void);

#endif /* AS_CONTAINER_INTERFACE_H */
