#include "as_depends.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"

zend_class_entry *AS_Depends_ce;

void as_register_Depends_class(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "Depends", class_AS_Depends_methods);
    AS_Depends_ce = zend_register_internal_class_ex(&ce, NULL);
    ZEND_ASSERT(AS_Depends_ce != NULL);
    AS_Depends_ce->ce_flags |= ZEND_ACC_READONLY_CLASS;

    /* Register as an internal attribute that can be used on functions and methods */
    zend_internal_attribute_register(AS_Depends_ce, ZEND_ATTRIBUTE_TARGET_FUNCTION | ZEND_ATTRIBUTE_TARGET_METHOD);
}
