#include "as_depends.h"
#include "as_globals.h"
#include "helpers/as_wrappers.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_closures.h"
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
