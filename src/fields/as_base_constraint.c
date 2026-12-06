#include "as_base_constraint.h"
#include "as_field.h"
#include "Zend/zend_API.h"

zend_class_entry *AS_Fields_BaseConstraint_ce;

void as_register_BaseConstraint_interface(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Fields", "BaseConstraint", class_AS_Fields_BaseConstraint_methods);
    AS_Fields_BaseConstraint_ce = zend_register_internal_interface(&ce);
    ZEND_ASSERT(AS_Fields_BaseConstraint_ce != NULL);

    ZEND_ASSERT(AS_Fields_Field_ce != NULL);
    zend_class_implements(AS_Fields_BaseConstraint_ce, 1, AS_Fields_Field_ce);
}
