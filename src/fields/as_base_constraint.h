#ifndef AS_FIELDS_BaseConstraint_H
#define AS_FIELDS_BaseConstraint_H

#include "php.h"

/* The root of every constraint: Constraint extends it for a userland class
 * the engine runs through validate()/message(), NativeConstraint extends it
 * for a built-in the extension implements in C. */
extern zend_class_entry *AS_Fields_BaseConstraint_ce;

static const zend_function_entry class_AS_Fields_BaseConstraint_methods[] = {ZEND_FE_END};

/* Registration function */
void as_register_BaseConstraint_interface(void);

#endif /* AS_FIELDS_BaseConstraint_H */
