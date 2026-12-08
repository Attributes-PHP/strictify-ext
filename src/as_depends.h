#ifndef AS_DEPENDS_H
#define AS_DEPENDS_H

#include "php.h"

/* Class entry */
extern zend_class_entry *AS_Depends_ce;

static const zend_function_entry class_AS_Depends_methods[] = {ZEND_FE_END};

/* Registration function */
void as_register_Depends_class(void);

#endif /* AS_DEPENDS_H */
