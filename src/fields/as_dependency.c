#include "as_dependency.h"
#include "Zend/zend_API.h"

zend_class_entry *AS_Fields_Dependency_ce;

void as_register_Dependency_interface(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Fields", "Dependency", class_AS_Fields_Dependency_methods);
    AS_Fields_Dependency_ce = zend_register_internal_interface(&ce);
    ZEND_ASSERT(AS_Fields_Dependency_ce != NULL);
}
