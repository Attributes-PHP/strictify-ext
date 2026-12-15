#ifndef AS_DEPENDS_H
#define AS_DEPENDS_H

#include "php.h"

/* Class entry */
extern zend_class_entry *AS_Depends_ce;

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_Depends___construct, 0, 0, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, cache, _IS_BOOL, 0, "false")
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Depends, __construct);

static const zend_function_entry class_AS_Depends_methods[] = {ZEND_ME(AS_Depends, __construct, arginfo_class_AS_Depends___construct, ZEND_ACC_PUBLIC) ZEND_FE_END};

/* Registration function */
void as_register_Depends_class(void);

#endif /* AS_DEPENDS_H */
