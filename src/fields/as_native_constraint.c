#include "as_native_constraint.h"
#include "as_base_constraint.h"
#include "Zend/zend_API.h"

zend_class_entry *AS_Fields_NativeConstraint_ce;

void as_register_NativeConstraint_interface(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Fields", "NativeConstraint", class_AS_Fields_NativeConstraint_methods);
    AS_Fields_NativeConstraint_ce = zend_register_internal_interface(&ce);
    ZEND_ASSERT(AS_Fields_NativeConstraint_ce != NULL);

    ZEND_ASSERT(AS_Fields_BaseConstraint_ce != NULL);
    zend_class_implements(AS_Fields_NativeConstraint_ce, 1, AS_Fields_BaseConstraint_ce);
}
