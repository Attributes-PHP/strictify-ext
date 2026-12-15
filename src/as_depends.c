#include "as_depends.h"
#include "as_container.h"
#include "as_exception.h"
#include "as_globals.h"
#include "helpers/as_wrappers.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_closures.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_execute.h"

zend_class_entry *AS_Depends_ce;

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

/*
 * The value a parameter marked #[Depends(cache: true)] receives, filed under the
 * id it resolved: the first injection builds it, the later ones of that id reuse
 * it. The key is the id and not the factory, so a parameter that does not ask
 * for a cache still gets a value of its own from the same factory.
 */
bool as_depends_value_fetch(zend_string *id, zval *out)
{
    if (AS_G(as_depends_cache) == NULL) {
        return false;
    }

    zval *cached = zend_hash_find(AS_G(as_depends_cache), id);

    if (cached == NULL) {
        return false;
    }

    ZVAL_COPY(out, cached);

    return true;
}

void as_depends_value_store(zend_string *id, zval *value)
{
    if (AS_G(as_depends_cache) == NULL) {
        ALLOC_HASHTABLE(AS_G(as_depends_cache));
        zend_hash_init(AS_G(as_depends_cache), 8, NULL, ZVAL_PTR_DTOR, 0);
    }

    zval cached;
    ZVAL_COPY(&cached, value);

    zend_hash_update(AS_G(as_depends_cache), id, &cached);
}

/* Whether the parameter declares #[Depends], and asks its value to be cached */
bool as_parameter_caches(const zend_function *function, uint32_t index)
{
    if (function->common.attributes == NULL) {
        return false;
    }

    zend_attribute *attribute = zend_get_parameter_attribute_str(function->common.attributes, "attributes\\strictify\\depends", sizeof("attributes\\strictify\\depends") - 1, index);

    return attribute != NULL && depends_caches(attribute);
}

/*
 * The id a factory parameter asks for: the name its #[Alias] declares, its own
 * name otherwise. A definition named "db.read" is not a valid parameter name,
 * so the alias is the only way to consume it. Returns a string the caller
 * releases, or NULL with a pending exception.
 */
static zend_string *factory_argument_id(const zend_function *function, uint32_t index, const char *factory_name)
{
    zend_string *name = function->common.arg_info[index].name;

    if (function->common.attributes == NULL) {
        return zend_string_copy(name);
    }

    zend_attribute *attribute = zend_get_parameter_attribute_str(function->common.attributes, "attributes\\strictify\\fields\\alias", sizeof("attributes\\strictify\\fields\\alias") - 1, index);

    if (attribute == NULL || attribute->argc == 0) {
        return zend_string_copy(name);
    }

    zval value;
    if (zend_get_attribute_value(&value, attribute, 0, function->common.scope) != SUCCESS) {
        return NULL;
    }

    if (Z_TYPE(value) != IS_STRING || Z_STRLEN(value) == 0) {
        if (Z_TYPE(value) != IS_STRING) {
            zend_throw_exception_ex(
                class_AS_Exceptions_InvalidBaseModelException, 0, "The #[Alias] name of parameter $%s of the #[Depends] factory %s() must be a string, %s given.", ZSTR_VAL(name), factory_name, zend_zval_type_name(&value)
            );
        } else {
            zend_throw_exception_ex(class_AS_Exceptions_InvalidBaseModelException, 0, "The #[Alias] name of parameter $%s of the #[Depends] factory %s() must not be empty.", ZSTR_VAL(name), factory_name);
        }

        zval_ptr_dtor(&value);
        return NULL;
    }

    zend_string *id = zend_string_copy(Z_STR(value));

    zval_ptr_dtor(&value);

    return id;
}

typedef enum {
    AS_ARGUMENT_STORED,
    AS_ARGUMENT_SKIPPED,
    AS_ARGUMENT_FAILED,
} as_argument_result;

/*
 * Resolves one factory parameter into $arguments. The definition is asked for
 * $id, its #[Alias] name or its own, while the argument travels under the
 * parameter name the call itself needs. A parameter the source holds no
 * definition for is skipped when it declares a default, and fails when it is
 * required. The value a #[Depends(cache: true)] parameter filed under $id
 * answers before the source is asked again.
 */
static as_argument_result depends_argument(const zend_function *function, uint32_t index, zend_string *id, zval *factory, zval *source, const char *factory_name, HashTable *arguments)
{
    zend_string *name = function->common.arg_info[index].name;
    const bool caches = as_parameter_caches(function, index);
    zval argument;

    if (caches && as_depends_value_fetch(id, &argument)) {
        zend_hash_update(arguments, name, &argument);
        return AS_ARGUMENT_STORED;
    }

    zval resolved;
    const as_container_result result = as_dependency_fetch(source, id, factory, index, &resolved);

    if (result == AS_CONTAINER_FAILED) {
        return AS_ARGUMENT_FAILED;
    }

    if (result == AS_CONTAINER_MISSING) {
        if (index >= function->common.required_num_args) {
            return AS_ARGUMENT_SKIPPED;
        }

        zend_throw_exception_ex(class_AS_Exceptions_InvalidBaseModelException, 0, "The #[Depends] factory %s() needs a definition for \"%s\".", factory_name, ZSTR_VAL(id));
        return AS_ARGUMENT_FAILED;
    }

    // A definition holding a factory of its own is built here
    if (!as_dependency_value(&resolved, source, &argument)) {
        zval_ptr_dtor(&resolved);
        return AS_ARGUMENT_FAILED;
    }

    zval_ptr_dtor(&resolved);

    if (caches) {
        as_depends_value_store(id, &argument);
    }

    zend_hash_update(arguments, name, &argument);

    return AS_ARGUMENT_STORED;
}

/*
 * The arguments of a factory: each declared parameter names a definition of
 * the same source, resolved exactly as the parameter of a call() target is.
 * The arguments travel as named arguments, so a parameter left to its default
 * costs nothing.
 */
static bool depends_arguments(zval *factory, zval *source, HashTable *arguments)
{
    const zend_function *function = zend_get_closure_method_def(Z_OBJ_P(factory));

    if (function == NULL || function->type == ZEND_INTERNAL_FUNCTION) {
        return true;
    }

    const char *factory_name = function->common.function_name != NULL ? ZSTR_VAL(function->common.function_name) : "the factory";

    for (uint32_t i = 0; i < function->common.num_args; i++) {
        const zend_arg_info *arg_info = &function->common.arg_info[i];

        if (ZEND_ARG_IS_VARIADIC(arg_info)) {
            continue;
        }

        if (ZEND_ARG_SEND_MODE(arg_info) == ZEND_SEND_BY_REF) {
            zend_throw_exception_ex(class_AS_Exceptions_InvalidBaseModelException, 0, "The #[Depends] factory %s() cannot take $%s by reference.", factory_name, ZSTR_VAL(arg_info->name));
            return false;
        }

        zend_string *id = factory_argument_id(function, i, factory_name);

        if (id == NULL) {
            return false;
        }

        const as_argument_result result = depends_argument(function, i, id, factory, source, factory_name, arguments);

        zend_string_release(id);

        if (result == AS_ARGUMENT_FAILED) {
            return false;
        }
    }

    return true;
}

bool as_dependency_value(zval *value, zval *source, zval *out)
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

    const uint32_t limit = AS_G(validation_depth_limit);

    // ponytail: a cycle of factories stops at the depth limit instead of being
    // detected by id; an in-progress marker in the cache would name the cycle
    if (UNEXPECTED(AS_G(validation_depth) >= limit)) {
        zend_throw_exception_ex(class_AS_Exceptions_MaxDepthException, 0, "Maximum dependency nesting depth of %u exceeded: the #[Depends] factories resolve each other too deeply.", limit);
        return false;
    }

    HashTable arguments;
    zend_hash_init(&arguments, 4, NULL, ZVAL_PTR_DTOR, 0);

    // Every level of the chain holds C stack: the arguments resolve other
    // factories, and the call itself may reach back into this function
    AS_G(validation_depth)++;

    bool called = false;

    if (depends_arguments(value, source, &arguments)) {
        ZVAL_UNDEF(out);
        fci.size = sizeof(fci);
        fci.retval = out;
        fci.param_count = 0;
        fci.params = NULL;
        fci.named_params = zend_hash_num_elements(&arguments) == 0 ? NULL : &arguments;

        // The factory may drop the definition holding it: keep it reachable until
        // its value is filed in the cache
        GC_ADDREF(closure);

        called = zend_call_function(&fci, &fcc) == SUCCESS && EG(exception) == NULL;

        if (called && caches) {
            depends_cache_store(closure, out);
        }

        OBJ_RELEASE(closure);
    }

    AS_G(validation_depth)--;
    zend_hash_destroy(&arguments);

    return called;
}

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

    /* Register as an internal attribute for factories and for the parameters
     * they fill: #[Depends(cache: true)] on a parameter caches its value */
    zend_internal_attribute_register(AS_Depends_ce, ZEND_ATTRIBUTE_TARGET_FUNCTION | ZEND_ATTRIBUTE_TARGET_METHOD | ZEND_ATTRIBUTE_TARGET_PARAMETER);
}
