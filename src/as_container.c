#include "as_container.h"
#include "as_depends.h"
#include "as_exception.h"
#include "as_globals.h"
#include "Zend/zend_API.h"
#include "Zend/zend_closures.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_execute.h"
#include "Zend/zend_interfaces.h"
#include "zend_string.h"

zend_class_entry *AS_Container_ce;

/*
 * The reflection classes are only reachable by name: ext/reflection exports
 * its exception, reference and attribute class entries, not these two.
 */
static zend_class_entry *lookup_reflection_class(const char *lcname, size_t length)
{
    zend_string *name = zend_string_init(lcname, length, 0);
    zend_class_entry *ce = zend_lookup_class(name);
    zend_string_release(name);

    return ce;
}

static zend_class_entry *reflection_parameter_class(void)
{
    return lookup_reflection_class("ReflectionParameter", sizeof("ReflectionParameter") - 1);
}

static zend_class_entry *reflection_property_class(void)
{
    return lookup_reflection_class("ReflectionProperty", sizeof("ReflectionProperty") - 1);
}

/* Builds a construct-argument zval the engine accepts for a callable */
static bool reflection_callable_argument(zval *callable, zval *out)
{
    if (Z_TYPE_P(callable) == IS_OBJECT && !instanceof_function(Z_OBJCE_P(callable), zend_ce_closure)) {
        array_init(out);
        Z_ADDREF_P(callable);
        add_next_index_zval(out, callable);
        add_next_index_stringl(out, "__invoke", sizeof("__invoke") - 1);
        return true;
    }

    if (Z_TYPE_P(callable) != IS_STRING && Z_TYPE_P(callable) != IS_ARRAY && Z_TYPE_P(callable) != IS_OBJECT) {
        return false;
    }

    ZVAL_COPY(out, callable);
    return true;
}

bool as_reflection_parameter(zval *callable, uint32_t index, zval *out)
{
    zval target;

    if (callable == NULL || !reflection_callable_argument(callable, &target)) {
        zend_throw_exception(class_AS_Exceptions_InvalidBaseModelException, "The callable cannot be reflected.", 0);
        return false;
    }

    zend_class_entry *ce = reflection_parameter_class();
    if (ce == NULL) {
        zval_ptr_dtor(&target);
        zend_throw_exception(class_AS_Exceptions_InvalidBaseModelException, "The ReflectionParameter class is not available.", 0);
        return false;
    }

    zval index_value;
    ZVAL_LONG(&index_value, (zend_long)index);

    object_init_ex(out, ce);
    zend_call_method_with_2_params(Z_OBJ_P(out), ce, &ce->constructor, "__construct", NULL, &target, &index_value);
    zval_ptr_dtor(&target);

    if (UNEXPECTED(EG(exception) != NULL)) {
        zval_ptr_dtor(out);
        ZVAL_UNDEF(out);
        return false;
    }

    return true;
}

bool as_reflection_property(zend_class_entry *ce, zend_string *name, zval *out)
{
    if (ce == NULL || name == NULL) {
        return false;
    }

    zend_class_entry *reflection_ce = reflection_property_class();
    if (reflection_ce == NULL) {
        zend_throw_exception(class_AS_Exceptions_InvalidBaseModelException, "The ReflectionProperty class is not available.", 0);
        return false;
    }

    zval class_value;
    ZVAL_STR_COPY(&class_value, ce->name);

    zval name_value;
    ZVAL_STR_COPY(&name_value, name);

    object_init_ex(out, reflection_ce);
    zend_call_method_with_2_params(Z_OBJ_P(out), reflection_ce, &reflection_ce->constructor, "__construct", NULL, &class_value, &name_value);

    zval_ptr_dtor(&class_value);
    zval_ptr_dtor(&name_value);

    if (UNEXPECTED(EG(exception) != NULL)) {
        zval_ptr_dtor(out);
        ZVAL_UNDEF(out);
        return false;
    }

    return true;
}

as_container_result as_container_get(zval *container, zval *id, zval *reflection, zval *out)
{
    ZVAL_UNDEF(out);

    if (container == NULL || Z_TYPE_P(container) != IS_OBJECT) {
        return AS_CONTAINER_MISSING;
    }

    zval has_retval;
    ZVAL_UNDEF(&has_retval);

    zend_call_method_with_2_params(Z_OBJ_P(container), Z_OBJCE_P(container), NULL, "has", &has_retval, id, reflection);

    if (UNEXPECTED(EG(exception) != NULL)) {
        zval_ptr_dtor(&has_retval);
        return AS_CONTAINER_FAILED;
    }

    const bool has_definition = zend_is_true(&has_retval);
    zval_ptr_dtor(&has_retval);

    if (!has_definition) {
        return AS_CONTAINER_MISSING;
    }

    zval retval;
    ZVAL_UNDEF(&retval);

    zend_call_method_with_2_params(Z_OBJ_P(container), Z_OBJCE_P(container), NULL, "get", &retval, id, reflection);

    if (UNEXPECTED(EG(exception) != NULL)) {
        if (instanceof_function(EG(exception)->ce, class_AS_Exceptions_NotFoundException)) {
            zend_clear_exception();
            return AS_CONTAINER_MISSING;
        }

        return AS_CONTAINER_FAILED;
    }

    if (Z_TYPE(retval) == IS_UNDEF) {
        return AS_CONTAINER_MISSING;
    }

    ZVAL_COPY_VALUE(out, &retval);
    return AS_CONTAINER_FOUND;
}

as_container_result as_dependency_fetch(zval *source, zend_string *id, zval *callable, uint32_t index, zval *out)
{
    if (source == NULL || id == NULL) {
        return AS_CONTAINER_MISSING;
    }

    if (Z_TYPE_P(source) == IS_ARRAY) {
        zval *entry = zend_hash_find(Z_ARRVAL_P(source), id);

        if (entry == NULL) {
            return AS_CONTAINER_MISSING;
        }

        ZVAL_COPY(out, entry);

        return AS_CONTAINER_FOUND;
    }

    zval reflection;
    if (!as_reflection_parameter(callable, index, &reflection)) {
        return AS_CONTAINER_FAILED;
    }

    zval offset;
    ZVAL_STR(&offset, id);

    const as_container_result result = as_container_get(source, &offset, &reflection, out);

    zval_ptr_dtor(&reflection);

    return result;
}

as_container_result as_container_fetch_property(as_compiled_field *field, zval *out)
{
    zval *container = AS_G(dependencies);

    if (container == NULL || field->name == NULL || field->prop == NULL) {
        return AS_CONTAINER_MISSING;
    }

    const bool depends = as_property_depends(field->prop);
    const bool caches = depends && as_property_caches(field->prop);
    if (caches && as_depends_value_fetch(field->name, out)) {
        return AS_CONTAINER_FOUND;
    }

    zval definition;
    ZVAL_UNDEF(&definition);

    if (Z_TYPE_P(container) == IS_ARRAY) {
        /* A plain map of definitions serves a marked property only: the
         * payload stays the only source of an unmarked one. */
        zval *entry = depends ? zend_hash_find(Z_ARRVAL_P(container), field->name) : NULL;

        if (entry == NULL) {
            return AS_CONTAINER_MISSING;
        }

        ZVAL_COPY(&definition, entry);
    } else {
        zval reflection;
        if (!as_reflection_property(field->declaring_ce, field->prop->name, &reflection)) {
            return AS_CONTAINER_FAILED;
        }

        zval id;
        ZVAL_STR(&id, field->name);

        const as_container_result result = as_container_get(container, &id, &reflection, &definition);

        zval_ptr_dtor(&reflection);

        if (result != AS_CONTAINER_FOUND) {
            return result;
        }

        if (!depends) {
            ZVAL_COPY_VALUE(out, &definition);
            return AS_CONTAINER_FOUND;
        }
    }

    if (!as_dependency_build(&definition, container, "property", field->name, out)) {
        zval_ptr_dtor(&definition);
        return AS_CONTAINER_FAILED;
    }

    zval_ptr_dtor(&definition);

    as_depends_value_store(field->name, out);

    return AS_CONTAINER_FOUND;
}

zval *as_apply_dependencies(zval *dependencies)
{
    zval *previous = AS_G(dependencies);

    // A nested call() reuses the values the run it was called from filed, so
    // only a fresh run starts from an empty cache. In "request" scope the filed
    // values outlive the run, and only cacheClear() or the request end drop them
    if (AS_G(call_depth) == 0 && !AS_G(depends_cache_per_request)) {
        as_clear_depends_cache();
    }

    AS_G(call_depth)++;

    const bool source = dependencies != NULL && (Z_TYPE_P(dependencies) == IS_ARRAY || (Z_TYPE_P(dependencies) == IS_OBJECT && instanceof_function(Z_OBJCE_P(dependencies), AS_Container_ce)));

    AS_G(dependencies) = source ? dependencies : NULL;

    return previous;
}

void as_restore_dependencies(zval *previous)
{
    AS_G(dependencies) = previous;
    AS_G(call_depth)--;
}

ZEND_METHOD(AS_Container, __construct)
{
    zval *definitions = NULL;

    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY(definitions)
    ZEND_PARSE_PARAMETERS_END();

    if (definitions != NULL) {
        zend_update_property(AS_Container_ce, Z_OBJ_P(getThis()), "definitions", sizeof("definitions") - 1, definitions);
    }
}

ZEND_METHOD(AS_Container, get)
{
    zval *id;
    zval *reflection;

    ZEND_PARSE_PARAMETERS_START(2, 2)
    Z_PARAM_ZVAL(id)
    Z_PARAM_OBJECT(reflection)
    ZEND_PARSE_PARAMETERS_END();

    zend_class_entry *parameter_ce = reflection_parameter_class();
    zend_class_entry *property_ce = reflection_property_class();
    const bool is_reflection = (parameter_ce != NULL && instanceof_function(Z_OBJCE_P(reflection), parameter_ce)) || (property_ce != NULL && instanceof_function(Z_OBJCE_P(reflection), property_ce));

    if (!is_reflection) {
        zend_argument_type_error(2, "must be of type ReflectionParameter|ReflectionProperty, %s given", zend_zval_type_name(reflection));
        RETURN_THROWS();
    }

    zval rv;
    zval *definitions = zend_read_property(AS_Container_ce, Z_OBJ_P(getThis()), "definitions", sizeof("definitions") - 1, 0, &rv);

    zval *definition = NULL;

    if (Z_TYPE_P(definitions) != IS_ARRAY) {
        definition = NULL;
    } else if (Z_TYPE_P(id) == IS_STRING) {
        definition = zend_hash_find(Z_ARRVAL_P(definitions), Z_STR_P(id));
    } else if (Z_TYPE_P(id) == IS_LONG) {
        definition = zend_hash_index_find(Z_ARRVAL_P(definitions), Z_LVAL_P(id));
    }

    if (definition == NULL) {
        if (Z_TYPE_P(id) == IS_STRING) {
            zend_throw_exception_ex(class_AS_Exceptions_NotFoundException, 0, "No definition for \"%s\".", Z_STRVAL_P(id));
        } else {
            zend_throw_exception_ex(class_AS_Exceptions_NotFoundException, 0, "No definition for dependency " ZEND_LONG_FMT ".", Z_LVAL_P(id));
        }

        RETURN_THROWS();
    }

    /* A definition is handed over as it is: the #[Depends] marker of the
     * parameter or property that consumes it is what asks for a build. */
    RETURN_COPY(definition);
}

ZEND_METHOD(AS_Container, has)
{
    zval *id;
    zval *reflection;

    ZEND_PARSE_PARAMETERS_START(2, 2)
    Z_PARAM_ZVAL(id)
    Z_PARAM_OBJECT(reflection)
    ZEND_PARSE_PARAMETERS_END();

    zend_class_entry *parameter_ce = reflection_parameter_class();
    zend_class_entry *property_ce = reflection_property_class();
    const bool is_reflection = (parameter_ce != NULL && instanceof_function(Z_OBJCE_P(reflection), parameter_ce)) || (property_ce != NULL && instanceof_function(Z_OBJCE_P(reflection), property_ce));

    if (!is_reflection) {
        zend_argument_type_error(2, "must be of type ReflectionParameter|ReflectionProperty, %s given", zend_zval_type_name(reflection));
        RETURN_THROWS();
    }

    zval rv;
    zval *definitions = zend_read_property(AS_Container_ce, Z_OBJ_P(getThis()), "definitions", sizeof("definitions") - 1, 0, &rv);
    bool exists = false;

    if (Z_TYPE_P(definitions) == IS_ARRAY) {
        if (Z_TYPE_P(id) == IS_STRING) {
            exists = zend_hash_exists(Z_ARRVAL_P(definitions), Z_STR_P(id));
        } else if (Z_TYPE_P(id) == IS_LONG) {
            exists = zend_hash_index_exists(Z_ARRVAL_P(definitions), Z_LVAL_P(id));
        }
    }

    RETURN_BOOL(exists);
}

void as_register_Container_class(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "Container", class_AS_Container_methods);
    AS_Container_ce = zend_register_internal_class(&ce);
    ZEND_ASSERT(AS_Container_ce != NULL);

    /* The definitions the constructor seeds: string keys are the field names
     * of a call() parameter or of a model property, integer keys the
     * positional entries a variadic target or an internal function consumes. */
    zval definitions_default;
    ZVAL_EMPTY_ARRAY(&definitions_default);
    zend_string *property_name = zend_string_init("definitions", sizeof("definitions") - 1, 1);
    zend_declare_typed_property(AS_Container_ce, property_name, &definitions_default, ZEND_ACC_PRIVATE, NULL, (zend_type)ZEND_TYPE_INIT_MASK(MAY_BE_ARRAY));
    zend_string_release(property_name);
}
