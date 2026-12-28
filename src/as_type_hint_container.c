#include "as_type_hint_container.h"
#include "as_container.h"
#include "as_container_interface.h"
#include "as_exception.h"
#include "Zend/zend_API.h"
#include "Zend/zend_exceptions.h"

zend_class_entry *AS_TypeHintContainer_ce;

ZEND_METHOD(AS_TypeHintContainer, __construct)
{
    zval *definitions = NULL;

    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY(definitions)
    ZEND_PARSE_PARAMETERS_END();

    if (definitions != NULL) {
        zend_update_property(AS_TypeHintContainer_ce, Z_OBJ_P(getThis()), "definitions", sizeof("definitions") - 1, definitions);
    }
}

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

    zend_class_entry *parameter_ce = reflection_parameter_class();
    zend_class_entry *property_ce = reflection_property_class();
    const bool is_reflection = (parameter_ce != NULL && instanceof_function(Z_OBJCE_P(reflection), parameter_ce)) || (property_ce != NULL && instanceof_function(Z_OBJCE_P(reflection), property_ce));

    if (!is_reflection) {
        zend_argument_type_error(2, "must be of type ReflectionParameter|ReflectionProperty, %s given", zend_zval_type_name(reflection));
        RETURN_THROWS();
    }

    /*
     * The lookup key is the type-arm name the run is currently trying when
     * one was handed over, and the id itself otherwise (an intersection,
     * untyped or mixed declaration, or a direct userland call).
     */
    zval key;
    if (type_hint != NULL) {
        ZVAL_STR(&key, type_hint);
    } else {
        ZVAL_COPY_VALUE(&key, id);
    }

    zval rv;
    zval *definitions = zend_read_property(AS_TypeHintContainer_ce, Z_OBJ_P(getThis()), "definitions", sizeof("definitions") - 1, 0, &rv);

    zval *definition = NULL;

    if (Z_TYPE_P(definitions) == IS_ARRAY) {
        if (Z_TYPE(key) == IS_STRING) {
            definition = zend_hash_find(Z_ARRVAL_P(definitions), Z_STR(key));
        } else if (Z_TYPE(key) == IS_LONG) {
            definition = zend_hash_index_find(Z_ARRVAL_P(definitions), Z_LVAL(key));
        }
    }

    if (definition == NULL) {
        if (Z_TYPE(key) == IS_STRING) {
            zend_throw_exception_ex(class_AS_Exceptions_NotFoundException, 0, "No definition for \"%s\".", Z_STRVAL(key));
        } else {
            zend_throw_exception_ex(class_AS_Exceptions_NotFoundException, 0, "No definition for dependency " ZEND_LONG_FMT ".", Z_LVAL(key));
        }

        RETURN_THROWS();
    }

    RETURN_COPY(definition);
}

void as_register_TypeHintContainer_class(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "TypeHintContainer", class_AS_TypeHintContainer_methods);
    AS_TypeHintContainer_ce = zend_register_internal_class(&ce);
    ZEND_ASSERT(AS_TypeHintContainer_ce != NULL);
    zend_class_implements(AS_TypeHintContainer_ce, 1, AS_ContainerInterface_ce);

    /* The definitions the constructor seeds, keyed by type-arm name ("int",
     * "string", a class name); a null type hint falls back to the id. */
    zval definitions_default;
    ZVAL_EMPTY_ARRAY(&definitions_default);
    zend_string *property_name = zend_string_init("definitions", sizeof("definitions") - 1, 1);
    zend_declare_typed_property(AS_TypeHintContainer_ce, property_name, &definitions_default, ZEND_ACC_PRIVATE, NULL, (zend_type)ZEND_TYPE_INIT_MASK(MAY_BE_ARRAY));
    zend_string_release(property_name);
}
