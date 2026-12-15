#include "as_depends.h"
#include "as_container.h"
#include "helpers/as_wrappers.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"

zend_class_entry *AS_Depends_ce;

ZEND_METHOD(AS_Depends, __construct)
{
    bool cache = false;

    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_BOOL(cache)
    ZEND_PARSE_PARAMETERS_END();

    zend_update_property_bool(AS_Depends_ce, Z_OBJ_P(getThis()), "cache", sizeof("cache") - 1, cache);
}

ZEND_METHOD(AS_Depends, clearCache)
{
    ZEND_PARSE_PARAMETERS_NONE();

    as_clear_depends_cache();
}

void as_register_Depends_class(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "Depends", class_AS_Depends_methods);
    AS_Depends_ce = zend_register_internal_class_ex(&ce, NULL);
    ZEND_ASSERT(AS_Depends_ce != NULL);
    AS_Depends_ce->ce_flags |= ZEND_ACC_READONLY_CLASS;

    /* No default: on a readonly class one would fill the property, and the
     * constructor's single write would fail. The constructor always sets it. */
    as_declare_typed_property(AS_Depends_ce, "cache", ZEND_ACC_PUBLIC | ZEND_ACC_READONLY, (zend_type)ZEND_TYPE_INIT_MASK(MAY_BE_BOOL));

    /* Register as an internal attribute that can be used on functions and methods */
    zend_internal_attribute_register(AS_Depends_ce, ZEND_ATTRIBUTE_TARGET_FUNCTION | ZEND_ATTRIBUTE_TARGET_METHOD);
}
