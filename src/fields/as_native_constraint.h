#ifndef AS_FIELDS_NativeConstraint_H
#define AS_FIELDS_NativeConstraint_H

#include "php.h"

/* A constraint implemented in C: the engine validates it, so it declares no
 * validate() or message(). Userland constraints implement the Constraint
 * interface instead. */
extern zend_class_entry *AS_Fields_NativeConstraint_ce;

static const zend_function_entry class_AS_Fields_NativeConstraint_methods[] = {ZEND_FE_END};

/* Registration function */
void as_register_NativeConstraint_interface(void);

#endif /* AS_FIELDS_NativeConstraint_H */
