#include "as_container_interface.h"

zend_class_entry *AS_ContainerInterface_ce;

void as_register_ContainerInterface_interface(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "ContainerInterface", class_AS_ContainerInterface_methods);
    AS_ContainerInterface_ce = zend_register_internal_interface(&ce);
    ZEND_ASSERT(AS_ContainerInterface_ce != NULL);
}
