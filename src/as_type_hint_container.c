#include "as_type_hint_container.h"
#include "as_container.h"
#include "as_exception.h"
#include "Zend/zend_API.h"

zend_class_entry *AS_TypeHintContainer_ce;

ZEND_METHOD(AS_TypeHintContainer, get)
{
    zval *id;
    zval *reflection;
    zend_string *type_hint = NULL;

    ZEND_PARSE_PARAMETERS_START(2, 3)
    Z_PARAM_ZVAL(id)
    Z_PARAM_OBJECT(reflection)
    Z_PARAM_OPTIONAL
    Z_PARAM_STR_OR_NULL(type_hint)
    ZEND_PARSE_PARAMETERS_END();

    /*
     * The default behavior is the Container's: the same definitions are
     * looked up by id and the type hint is ignored, so a plain
     * TypeHintContainer resolves exactly like a Container. The type hint is
     * handed over so a subclass overriding get() can let the arm being
     * validated change which value is returned — serving a different
     * definition per arm, or throwing NotFoundException for an arm it
     * cannot serve so the run tries the next one.
     */
    zval *definition = as_container_find_definition(getThis(), id, reflection);

    if (definition == NULL) {
        RETURN_THROWS();
    }

    RETURN_COPY(definition);
}

void as_register_TypeHintContainer_class(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "TypeHintContainer", class_AS_TypeHintContainer_methods);
    AS_TypeHintContainer_ce = zend_register_internal_class_ex(&ce, AS_Container_ce);
    ZEND_ASSERT(AS_TypeHintContainer_ce != NULL);

    /* The definitions property, the constructor and the ContainerInterface
     * implementation are inherited from Container: a TypeHintContainer
     * receives the same definitions and, by default, resolves like one. */
}
