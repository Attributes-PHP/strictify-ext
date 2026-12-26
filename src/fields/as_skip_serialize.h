#ifndef AS_FIELDS_SkipSerialize_H
#define AS_FIELDS_SkipSerialize_H

#include "php.h"

extern zend_class_entry *AS_Fields_SkipSerialize_ce;

static const zend_function_entry class_AS_Fields_SkipSerialize_methods[] = {ZEND_FE_END};

void as_register_SkipSerialize_class(void);

#endif
