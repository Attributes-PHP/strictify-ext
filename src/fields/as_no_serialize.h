#ifndef AS_FIELDS_NoSerialize_H
#define AS_FIELDS_NoSerialize_H

#include "php.h"

extern zend_class_entry *AS_Fields_NoSerialize_ce;

static const zend_function_entry class_AS_Fields_NoSerialize_methods[] = {ZEND_FE_END};

void as_register_NoSerialize_class(void);

#endif
