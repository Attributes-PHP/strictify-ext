#include "as_container.h"
#include "as_exception.h"
#include "as_globals.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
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

/*
 * The #[Depends] marker of the closure's function, the attribute that turns a
 * closure dependency into a factory. A closure built from a named function or
 * method (Closure::fromCallable(), first-class callable syntax) reports that
 * declaration's attributes, so the marker on the declaration counts too.
 */
static zend_attribute *closure_depends_attribute(zend_object *closure)
{
    const zend_function *function = zend_get_closure_method_def(closure);

    if (function == NULL || function->common.attributes == NULL) {
        return NULL;
    }

    return zend_get_attribute_str(function->common.attributes, "attributes\\strictify\\depends", sizeof("attributes\\strictify\\depends") - 1);
}

/* Whether the marker carries cache: true, as a positional or a named argument */
static bool depends_caches(zend_attribute *attribute)
{
    for (uint32_t i = 0; i < attribute->argc; i++) {
        zend_attribute_arg *argument = &attribute->args[i];

        if (argument->name != NULL && !zend_string_equals_literal_ci(argument->name, "cache")) {
            continue;
        }

        zval value;
        if (zend_get_attribute_value(&value, attribute, i, NULL) != SUCCESS) {
            return false;
        }

        const bool caches = zend_is_true(&value);

        zval_ptr_dtor(&value);

        return caches;
    }

    return false;
}

/*
 * The value a cached factory already returned. The entry holds a reference to
 * the closure in its first slot, so the handle it is filed under cannot be
 * reused by another closure while the entry lives.
 */
static bool depends_cache_fetch(zend_object *closure, zval *out)
{
    HashTable *cache = AS_G(as_depends_cache);

    if (cache == NULL) {
        return false;
    }

    zval *entry = zend_hash_index_find(cache, (zend_ulong)(uintptr_t)closure);
    zval *cached = entry != NULL && Z_TYPE_P(entry) == IS_ARRAY ? zend_hash_index_find(Z_ARRVAL_P(entry), 1) : NULL;

    if (cached == NULL) {
        return false;
    }

    ZVAL_COPY(out, cached);

    return true;
}

static void depends_cache_store(zend_object *closure, zval *value)
{
    if (AS_G(as_depends_cache) == NULL) {
        ALLOC_HASHTABLE(AS_G(as_depends_cache));
        zend_hash_init(AS_G(as_depends_cache), 8, NULL, ZVAL_PTR_DTOR, 0);
    }

    zval entry;
    array_init_size(&entry, 2);

    zval factory;
    ZVAL_OBJ(&factory, closure);
    GC_ADDREF(closure);
    add_next_index_zval(&entry, &factory);

    zval cached;
    ZVAL_COPY(&cached, value);
    add_next_index_zval(&entry, &cached);

    zend_hash_index_update(AS_G(as_depends_cache), (zend_ulong)(uintptr_t)closure, &entry);
}

void as_clear_depends_cache(void)
{
    if (AS_G(as_depends_cache) == NULL) {
        return;
    }

    zend_hash_destroy(AS_G(as_depends_cache));
    FREE_HASHTABLE(AS_G(as_depends_cache));
    AS_G(as_depends_cache) = NULL;
}

bool as_dependency_value(zval *value, zval *out)
{
    if (Z_TYPE_P(value) != IS_OBJECT || !instanceof_function(Z_OBJCE_P(value), zend_ce_closure)) {
        ZVAL_COPY(out, value);
        return true;
    }

    zend_object *closure = Z_OBJ_P(value);
    zend_attribute *attribute = closure_depends_attribute(closure);

    if (attribute == NULL) {
        ZVAL_COPY(out, value);
        return true;
    }

    const bool caches = depends_caches(attribute);

    if (caches && depends_cache_fetch(closure, out)) {
        return true;
    }

    zend_fcall_info fci;
    zend_fcall_info_cache fcc;

    if (zend_fcall_info_init(value, 0, &fci, &fcc, NULL, NULL) != SUCCESS) {
        return false;
    }

    ZVAL_UNDEF(out);
    fci.size = sizeof(fci);
    fci.retval = out;
    fci.param_count = 0;
    fci.params = NULL;
    fci.named_params = NULL;

    // The factory may drop the definition holding it: keep it reachable until
    // its value is filed in the cache
    GC_ADDREF(closure);

    const bool called = zend_call_function(&fci, &fcc) == SUCCESS && EG(exception) == NULL;

    if (called && caches) {
        depends_cache_store(closure, out);
    }

    OBJ_RELEASE(closure);

    return called;
}

as_container_result as_container_get(zval *container, zval *id, zval *reflection, zval *out)
{
    ZVAL_UNDEF(out);

    if (container == NULL || Z_TYPE_P(container) != IS_OBJECT) {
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

as_container_result as_container_fetch_property(as_compiled_field *field, zval *out)
{
    zval *container = AS_G(dependencies);

    if (container == NULL || field->name == NULL || field->prop == NULL) {
        return AS_CONTAINER_MISSING;
    }

    zval reflection;
    if (!as_reflection_property(field->declaring_ce, field->prop->name, &reflection)) {
        return AS_CONTAINER_FAILED;
    }

    zval id;
    ZVAL_STR(&id, field->name);

    const as_container_result result = as_container_get(container, &id, &reflection, out);

    zval_ptr_dtor(&reflection);

    return result;
}

zval *as_apply_dependencies(zval *dependencies)
{
    zval *previous = AS_G(dependencies);

    AS_G(dependencies) = dependencies != NULL && Z_TYPE_P(dependencies) == IS_OBJECT && instanceof_function(Z_OBJCE_P(dependencies), AS_Container_ce) ? dependencies : NULL;

    return previous;
}

void as_restore_dependencies(zval *previous)
{
    AS_G(dependencies) = previous;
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

    zval resolved;
    if (!as_dependency_value(definition, &resolved)) {
        RETURN_THROWS();
    }

    RETURN_COPY_VALUE(&resolved);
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
