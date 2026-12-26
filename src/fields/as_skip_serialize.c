#include "as_skip_serialize.h"
#include "as_field.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"

zend_class_entry *AS_Fields_SkipSerialize_ce;

void as_register_SkipSerialize_class(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Fields", "SkipSerialize", class_AS_Fields_SkipSerialize_methods);
    AS_Fields_SkipSerialize_ce = zend_register_internal_class_ex(&ce, NULL);
    ZEND_ASSERT(AS_Fields_SkipSerialize_ce != NULL);
    AS_Fields_SkipSerialize_ce->ce_flags |= ZEND_ACC_READONLY_CLASS;

    ZEND_ASSERT(AS_Fields_Field_ce != NULL);
    zend_class_implements(AS_Fields_SkipSerialize_ce, 1, AS_Fields_Field_ce);

    zend_internal_attribute_register(AS_Fields_SkipSerialize_ce, ZEND_ATTRIBUTE_TARGET_PROPERTY);
}
