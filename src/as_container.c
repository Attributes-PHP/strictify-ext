#include "as_container.h"
#include "as_depends.h"
#include "as_exception.h"
#include "as_globals.h"
#include "as_type.h"
#include "as_type_hint_container.h"
#include "fields/as_intersection.h"
#include "Zend/zend_API.h"
#include "Zend/zend_closures.h"
#include "Zend/zend_compile.h"
#include "Zend/zend_enum.h"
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

zend_class_entry *reflection_parameter_class(void)
{
    return lookup_reflection_class("ReflectionParameter", sizeof("ReflectionParameter") - 1);
}

zend_class_entry *reflection_property_class(void)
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

/*
 * Whether the container is a TypeHintContainer: only those receive the type
 * context. Every other container — the built-in Container and any other
 * ContainerInterface implementation — keeps the plain calling convention:
 * one call, no type-arm name, no arm iteration.
 */
static bool container_is_type_hint_container(zval *container)
{
    return instanceof_function(Z_OBJCE_P(container), AS_TypeHintContainer_ce);
}

/*
 * Calls the container's get() with the type descriptor as a third argument,
 * mirroring as_container_get()'s contract: a caught NotFoundException is
 * AS_CONTAINER_MISSING, any other pending exception is AS_CONTAINER_FAILED,
 * and an undefined return is AS_CONTAINER_MISSING. $id, $reflection and
 * $descriptor are borrowed and outlive the call.
 */
static as_container_result container_get_call_typed(zval *container, zval *id, zval *reflection, zval *descriptor, zval *out)
{
    ZVAL_UNDEF(out);

    zval method_name;
    ZVAL_STRINGL(&method_name, "get", sizeof("get") - 1);

    zval params[3];
    ZVAL_COPY_VALUE(&params[0], id);
    ZVAL_COPY_VALUE(&params[1], reflection);

    if (descriptor != NULL) {
        ZVAL_COPY_VALUE(&params[2], descriptor);
    } else {
        ZVAL_NULL(&params[2]);
    }

    zval retval;
    ZVAL_UNDEF(&retval);

    call_user_function(EG(function_table), container, &method_name, &retval, 3, params);

    zval_ptr_dtor(&method_name);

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

/* Upper bound of the type arms a hint is tried with; realistic hints have far fewer. */
#define AS_MAX_HINT_ARMS 16

/*
 * Appends the Type enum case $case_value as an owned descriptor zval. Enum
 * case objects are owned by the class constants table, so the case object
 * comes back borrowed and ZVAL_OBJ_COPY takes the descriptor's own reference,
 * mirroring coerce_enum()'s int-backed lookup.
 */
static void append_type_case(zval *descriptors, uint32_t *count, zend_long case_value)
{
    if (*count >= AS_MAX_HINT_ARMS) {
        return;
    }

    zend_object *case_obj = NULL;
    if (zend_enum_get_case_by_value(&case_obj, AS_Type_ce, case_value, NULL, false) == SUCCESS && case_obj != NULL) {
        ZVAL_OBJ_COPY(&descriptors[*count], case_obj);
        (*count)++;
    }
}

/*
 * Appends the descriptors of the builtin arms of $mask in the engine's
 * coercion order (int, float, string, bool, array, object, null), each an
 * owned zval holding the arm's Type enum case. A mixed mask carries no single
 * descriptor and appends nothing.
 */
static void append_mask_descriptors(uint32_t mask, zval *descriptors, uint32_t *count)
{
    if (mask == MAY_BE_ANY) {
        return;
    }

    if (mask & MAY_BE_LONG) {
        append_type_case(descriptors, count, AS_TYPE_INT);
    }

    if (mask & MAY_BE_DOUBLE) {
        append_type_case(descriptors, count, AS_TYPE_FLOAT);
    }

    if (mask & MAY_BE_STRING) {
        append_type_case(descriptors, count, AS_TYPE_STRING);
    }

    if (mask & MAY_BE_BOOL) {
        append_type_case(descriptors, count, AS_TYPE_BOOL);
    }

    if (mask & MAY_BE_ARRAY) {
        append_type_case(descriptors, count, AS_TYPE_ARRAY);
    }

    if (mask & MAY_BE_OBJECT) {
        append_type_case(descriptors, count, AS_TYPE_OBJECT);
    }

    if (mask & MAY_BE_NULL) {
        append_type_case(descriptors, count, AS_TYPE_NULL);
    }
}

/*
 * Builds the Intersection attribute instance of a native intersection hint,
 * its ->of set to the member class names, by calling the attribute's own
 * constructor with those names — the same way a declared #[Intersection(...)]
 * attribute is built, so the readonly ->of property is initialized in scope.
 * Returns 0 on success with $out owning the instance, -1 with an exception
 * pending when a member does not resolve to a class or interface.
 */
static int build_intersection_descriptor(zend_type type, zval *out)
{
    uint32_t count = 0;
    const zend_type *member;

    ZEND_TYPE_LIST_FOREACH(ZEND_TYPE_LIST(type), member)
    {
        count++;
    }
    ZEND_TYPE_LIST_FOREACH_END();

    zval *params = safe_emalloc(count, sizeof(zval), 0);
    uint32_t i = 0;

    ZEND_TYPE_LIST_FOREACH(ZEND_TYPE_LIST(type), member)
    {
        ZVAL_STR_COPY(&params[i], ZEND_TYPE_NAME(*member));
        i++;
    }
    ZEND_TYPE_LIST_FOREACH_END();

    object_init_ex(out, AS_Fields_Intersection_ce);

    zend_function *constructor = AS_Fields_Intersection_ce->constructor;
    if (constructor != NULL) {
        zend_call_known_function(constructor, Z_OBJ_P(out), AS_Fields_Intersection_ce, NULL, count, params, NULL);
    }

    for (uint32_t j = 0; j < count; j++) {
        zval_ptr_dtor(&params[j]);
    }
    efree(params);

    if (EG(exception) != NULL) {
        zval_ptr_dtor(out);
        ZVAL_UNDEF(out);
        return -1;
    }

    return 0;
}

/*
 * Appends the descriptors of $type's arms in validation order into
 * $descriptors: the class arms of a list in declaration order (a
 * full-namespace class-name string, or the Intersection instance of an
 * intersection member), then the builtin arms of the mask as Type enum cases.
 * Each entry is an owned zval the caller releases. Returns 0 on success, -1
 * with an exception pending when an intersection member fails to build.
 */
static int append_arm_descriptors(zend_type type, zval *descriptors, uint32_t *count)
{
    if (ZEND_TYPE_HAS_LIST(type)) {
        const zend_type *member;

        ZEND_TYPE_LIST_FOREACH(ZEND_TYPE_LIST(type), member)
        {
            if (*count >= AS_MAX_HINT_ARMS) {
                break;
            }

            if (ZEND_TYPE_IS_INTERSECTION(*member)) {
                if (build_intersection_descriptor(*member, &descriptors[*count]) != 0) {
                    return -1;
                }
                (*count)++;
            } else if (ZEND_TYPE_HAS_NAME(*member)) {
                ZVAL_STR_COPY(&descriptors[*count], ZEND_TYPE_NAME(*member));
                (*count)++;
            } else {
                append_mask_descriptors(ZEND_TYPE_PURE_MASK(*member), descriptors, count);
            }
        }
        ZEND_TYPE_LIST_FOREACH_END();

        /* The builtin arms of a list hint live in its own mask */
        append_mask_descriptors(ZEND_TYPE_PURE_MASK(type), descriptors, count);

        return 0;
    }

    if (ZEND_TYPE_HAS_NAME(type) && *count < AS_MAX_HINT_ARMS) {
        ZVAL_STR_COPY(&descriptors[*count], ZEND_TYPE_NAME(type));
        (*count)++;
    }

    append_mask_descriptors(ZEND_TYPE_PURE_MASK(type), descriptors, count);

    return 0;
}

as_container_result as_container_fetch_typed(zval *container, zval *id, zval *reflection, zend_type type, zval *out)
{
    ZVAL_UNDEF(out);

    if (container == NULL || Z_TYPE_P(container) != IS_OBJECT) {
        return AS_CONTAINER_MISSING;
    }

    const bool typed = container_is_type_hint_container(container);

    /* A container that is not a TypeHintContainer keeps the plain calling
     * convention: one call, no type context, no arm iteration. */
    if (!typed) {
        return as_container_get(container, id, reflection, out);
    }

    /* An untyped or mixed declaration carries no type descriptor. */
    if (!ZEND_TYPE_IS_SET(type)) {
        return container_get_call_typed(container, id, reflection, NULL, out);
    }

    /* An intersection is one call for all of its type-hints, carrying the
     * Intersection instance whose ->of lists the member class names. */
    if (ZEND_TYPE_IS_INTERSECTION(type)) {
        zval descriptor;
        ZVAL_UNDEF(&descriptor);

        if (build_intersection_descriptor(type, &descriptor) != 0) {
            return AS_CONTAINER_FAILED;
        }

        const as_container_result result = container_get_call_typed(container, id, reflection, &descriptor, out);

        zval_ptr_dtor(&descriptor);

        return result;
    }

    zval descriptors[AS_MAX_HINT_ARMS];
    uint32_t count = 0;

    for (uint32_t i = 0; i < AS_MAX_HINT_ARMS; i++) {
        ZVAL_UNDEF(&descriptors[i]);
    }

    if (append_arm_descriptors(type, descriptors, &count) != 0) {
        for (uint32_t i = 0; i < count; i++) {
            if (Z_TYPE(descriptors[i]) != IS_UNDEF) {
                zval_ptr_dtor(&descriptors[i]);
            }
        }
        return AS_CONTAINER_FAILED;
    }

    if (count == 0) {
        return container_get_call_typed(container, id, reflection, NULL, out);
    }

    as_container_result result = AS_CONTAINER_MISSING;
    uint32_t i = 0;

    for (; i < count; i++) {
        result = container_get_call_typed(container, id, reflection, &descriptors[i], out);

        if (Z_TYPE(descriptors[i]) != IS_UNDEF) {
            zval_ptr_dtor(&descriptors[i]);
            ZVAL_UNDEF(&descriptors[i]);
        }

        if (result != AS_CONTAINER_MISSING) {
            i++;
            break;
        }
    }

    for (; i < count; i++) {
        if (Z_TYPE(descriptors[i]) != IS_UNDEF) {
            zval_ptr_dtor(&descriptors[i]);
        }
    }

    return result;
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

        const as_container_result result = as_container_fetch_typed(container, &id, &reflection, field->prop->type, &definition);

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

    const bool source = dependencies != NULL && (Z_TYPE_P(dependencies) == IS_ARRAY || (Z_TYPE_P(dependencies) == IS_OBJECT && instanceof_function(Z_OBJCE_P(dependencies), AS_ContainerInterface_ce)));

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

/*
 * The lookup shared by Container::get() and TypeHintContainer::get():
 * validates the reflection, reads the definitions property of $object and
 * finds $id in it. The definitions property is private to Container, so the
 * read scope is AS_Container_ce for subclasses too. Returns the definition
 * (borrowed from the definitions array) on success, or NULL with a pending
 * exception — a type error for a reflection that is neither a
 * ReflectionParameter nor a ReflectionProperty, or a NotFoundException for
 * an id the container does not hold.
 */
zval *as_container_find_definition(zval *object, zval *id, zval *reflection)
{
    zend_class_entry *parameter_ce = reflection_parameter_class();
    zend_class_entry *property_ce = reflection_property_class();
    const bool is_reflection = (parameter_ce != NULL && instanceof_function(Z_OBJCE_P(reflection), parameter_ce)) || (property_ce != NULL && instanceof_function(Z_OBJCE_P(reflection), property_ce));

    if (!is_reflection) {
        zend_argument_type_error(2, "must be of type ReflectionParameter|ReflectionProperty, %s given", zend_zval_type_name(reflection));
        return NULL;
    }

    zval rv;
    zval *definitions = zend_read_property(AS_Container_ce, Z_OBJ_P(object), "definitions", sizeof("definitions") - 1, 0, &rv);

    zval *definition = NULL;

    if (Z_TYPE_P(definitions) == IS_ARRAY) {
        if (Z_TYPE_P(id) == IS_STRING) {
            definition = zend_hash_find(Z_ARRVAL_P(definitions), Z_STR_P(id));
        } else if (Z_TYPE_P(id) == IS_LONG) {
            definition = zend_hash_index_find(Z_ARRVAL_P(definitions), Z_LVAL_P(id));
        }
    }

    if (definition == NULL) {
        if (Z_TYPE_P(id) == IS_STRING) {
            zend_throw_exception_ex(class_AS_Exceptions_NotFoundException, 0, "No definition for \"%s\".", Z_STRVAL_P(id));
        } else {
            zend_throw_exception_ex(class_AS_Exceptions_NotFoundException, 0, "No definition for dependency " ZEND_LONG_FMT ".", Z_LVAL_P(id));
        }

        return NULL;
    }

    return definition;
}

ZEND_METHOD(AS_Container, get)
{
    zval *id;
    zval *reflection;

    ZEND_PARSE_PARAMETERS_START(2, 2)
    Z_PARAM_ZVAL(id)
    Z_PARAM_OBJECT(reflection)
    ZEND_PARSE_PARAMETERS_END();

    zval *definition = as_container_find_definition(getThis(), id, reflection);

    if (definition == NULL) {
        RETURN_THROWS();
    }

    /* A definition is handed over as it is: the #[Depends] marker of the
     * parameter or property that consumes it is what asks for a build. */
    RETURN_COPY(definition);
}

void as_register_Container_class(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "Container", class_AS_Container_methods);
    AS_Container_ce = zend_register_internal_class(&ce);
    ZEND_ASSERT(AS_Container_ce != NULL);
    zend_class_implements(AS_Container_ce, 1, AS_ContainerInterface_ce);

    /* The definitions the constructor seeds: string keys are the field names
     * of a call() parameter or of a model property, integer keys the
     * positional entries a variadic target or an internal function consumes. */
    zval definitions_default;
    ZVAL_EMPTY_ARRAY(&definitions_default);
    zend_string *property_name = zend_string_init("definitions", sizeof("definitions") - 1, 1);
    zend_declare_typed_property(AS_Container_ce, property_name, &definitions_default, ZEND_ACC_PRIVATE, NULL, (zend_type)ZEND_TYPE_INIT_MASK(MAY_BE_ARRAY));
    zend_string_release(property_name);
}
