#ifndef AS_FIELDS_Dependency_H
#define AS_FIELDS_Dependency_H

#include "php.h"

extern zend_class_entry *AS_Fields_Dependency_ce;

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Fields_Dependency_resolve, 0, 0, IS_MIXED, 0)
ZEND_ARG_VARIADIC_TYPE_INFO(0, args, IS_MIXED, 0)
ZEND_END_ARG_INFO()

static const zend_function_entry class_AS_Fields_Dependency_methods[] = {ZEND_ABSTRACT_ME_WITH_FLAGS(AS_Fields_Dependency, resolve, arginfo_class_AS_Fields_Dependency_resolve, ZEND_ACC_PUBLIC | ZEND_ACC_ABSTRACT)
                                                                             ZEND_FE_END};

void as_register_Dependency_interface(void);

#endif /* AS_FIELDS_Dependency_H */
