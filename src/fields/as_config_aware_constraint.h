#ifndef AS_FIELDS_ConfigAwareConstraint_H
#define AS_FIELDS_ConfigAwareConstraint_H

#include "php.h"

/* Class entry */
extern zend_class_entry *AS_Fields_ConfigAwareConstraint_ce;

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Fields_ConfigAwareConstraint_setConfigs, 0, 1, IS_VOID, 0)
/* The class list is stringified: the spaces clang-format would add around the
 * pipe become part of the resolved class names, so the line stays untouched. */
/* clang-format off */
ZEND_ARG_OBJ_TYPE_MASK(0, configs, Attributes\\Strictify\\ModelConfigs|Attributes\\Strictify\\CallConfigs, 0, NULL)
/* clang-format on */
ZEND_END_ARG_INFO()

static const zend_function_entry class_AS_Fields_ConfigAwareConstraint_methods[] = {
    ZEND_ABSTRACT_ME_WITH_FLAGS(AS_Fields_ConfigAwareConstraint, setConfigs, arginfo_class_AS_Fields_ConfigAwareConstraint_setConfigs, ZEND_ACC_PUBLIC | ZEND_ACC_ABSTRACT) ZEND_FE_END
};

/* Registration function */
void as_register_ConfigAwareConstraint_interface(void);

#endif /* AS_FIELDS_ConfigAwareConstraint_H */
