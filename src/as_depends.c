#include "as_depends.h"
#include "as_base_model.h"
#include "as_call_configs.h"
#include "as_call_function.h"
#include "as_container.h"
#include "as_exception.h"
#include "as_globals.h"
#include "as_validate_function.h"
#include "helpers/as_wrappers.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_execute.h"

zend_class_entry *AS_Depends_ce;
zend_class_entry *AS_DependsMarker_ce;

/* Whether the marker carries useCache: true, as a positional or a named argument */
static bool depends_caches(zend_attribute *attribute)
{
    for (uint32_t i = 0; i < attribute->argc; i++) {
        zend_attribute_arg *argument = &attribute->args[i];

        if (argument->name != NULL && !zend_string_equals_literal_ci(argument->name, "useCache")) {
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
 * Whether an attribute marks a dependency point: the internal Depends, by
 * its lowercased name so the common case never touches the class table, or
 * any userland attribute class implementing DependsMarker. Unresolvable
 * classes and classes not implementing the interface are skipped, exactly
 * like any other attribute the engine does not know (doc attributes,
 * typos).
 *
 * ponytail: the class lookup runs on every run that reads a marker, not
 * once per compile the way the constraint lookup does; a per-function cache
 * if a profile ever shows it.
 */
static bool is_depends_marker(zend_attribute *attribute)
{
    if (zend_string_equals_literal_ci(attribute->lcname, "attributes\\strictify\\depends")) {
        return true;
    }

    zend_class_entry *ce = zend_lookup_class(attribute->name);

    return ce != NULL && instanceof_function(ce, AS_DependsMarker_ce);
}

/*
 * The marker of a parameter: parameter attributes are the entries of the
 * function's table whose offset is the 1-based parameter index.
 */
static zend_attribute *parameter_depends_attribute(const zend_function *function, uint32_t index)
{
    if (function->common.attributes == NULL) {
        return NULL;
    }

    zend_attribute *attribute;
    ZEND_HASH_FOREACH_PTR(function->common.attributes, attribute)
    {
        if (attribute->offset == index + 1 && is_depends_marker(attribute)) {
            return attribute;
        }
    }
    ZEND_HASH_FOREACH_END();

    return NULL;
}

static zend_attribute *property_depends_attribute(const zend_property_info *property)
{
    if (property->attributes == NULL) {
        return NULL;
    }

    zend_attribute *attribute;
    ZEND_HASH_FOREACH_PTR(property->attributes, attribute)
    {
        if (is_depends_marker(attribute)) {
            return attribute;
        }
    }
    ZEND_HASH_FOREACH_END();

    return NULL;
}

bool as_parameter_depends(const zend_function *function, uint32_t index)
{
    return parameter_depends_attribute(function, index) != NULL;
}

bool as_parameter_caches(const zend_function *function, uint32_t index)
{
    zend_attribute *attribute = parameter_depends_attribute(function, index);

    return attribute != NULL && depends_caches(attribute);
}

bool as_property_depends(const zend_property_info *property)
{
    return property_depends_attribute(property) != NULL;
}

bool as_property_caches(const zend_property_info *property)
{
    zend_attribute *attribute = property_depends_attribute(property);

    return attribute != NULL && depends_caches(attribute);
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
 * The values the builds filed, keyed by the field name each one resolved. Every
 * marked point files what it built, so a marker carrying useCache: true finds the
 * value an earlier point of that field produced. A marker without the flag
 * never reads the file, so it still builds a value of its own.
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
 * The model class a factory parameter declares, or NULL when its hint names
 * anything else. Only a plain class hint hydrates: a union, an intersection or
 * a builtin arm keeps its definition as it is, since the engine owns those.
 */
static zend_class_entry *factory_parameter_model(zend_function *function, uint32_t index)
{
    const zend_type type = function->common.arg_info[index].type;

    if (!ZEND_TYPE_IS_SET(type) || ZEND_TYPE_HAS_LIST(type) || !ZEND_TYPE_HAS_NAME(type)) {
        return NULL;
    }

    zend_string *name = ZEND_TYPE_NAME(type);
    zend_class_entry *ce;

    if (zend_string_equals_literal_ci(name, "self")) {
        ce = function->common.scope;
    } else if (zend_string_equals_literal_ci(name, "parent")) {
        ce = function->common.scope != NULL ? function->common.scope->parent : NULL;
    } else {
        // zend_lookup_class_ex() autoloads, so a model the run has not loaded
        // yet still hydrates
        ce = zend_lookup_class_ex(name, NULL, ZEND_FETCH_CLASS_DEFAULT);
    }

    if (EG(exception) != NULL || ce == NULL || !instanceof_function(ce, AS_BaseModel_ce)) {
        return NULL;
    }

    return ce;
}

/*
 * Hydrates an array definition into the model a factory parameter declares,
 * through the validate() flow a call() parameter goes through, so the factory
 * receives the same model either way. The errors travel under $id, the
 * definition the parameter resolved.
 *
 * Returns false with a pending exception, leaving $definition alone; a
 * definition that is not an array, or a parameter that declares no model class,
 * is handed over as it is.
 */
static bool depends_hydrate_definition(zend_function *function, uint32_t index, zend_string *id, zval *definition)
{
    if (Z_TYPE_P(definition) != IS_ARRAY) {
        return true;
    }

    zend_class_entry *ce = factory_parameter_model(function, index);

    if (ce == NULL) {
        return EG(exception) == NULL;
    }

    zval model;
    object_init_ex(&model, ce);

    if (UNEXPECTED(EG(exception) != NULL) || as_hydrate_model(definition, &model, id) == FAILURE) {
        zval_ptr_dtor(&model);
        return false;
    }

    zval_ptr_dtor(definition);
    ZVAL_COPY_VALUE(definition, &model);

    return true;
}

/*
 * Resolves one factory parameter into $arguments. The definition is asked for
 * $id, its #[Alias] name or its own, while the argument travels under the
 * parameter name the call itself needs. A parameter the source holds no
 * definition for is skipped when it declares a default, and fails when it is
 * required. A parameter marked #[Depends] is built like any other marked point;
 * an unmarked one receives the definition as it is, a model parameter hydrating
 * an array into the model it declares.
 *
 * Either way the argument passes the type check of the parameter, under the
 * #[CallConfigs] of the factory: strict requires the declared type, loose
 * coerces a scalar, and a mismatch reports under $id.
 */
static as_argument_result
depends_argument(zend_function *function, uint32_t index, zend_string *id, zval *factory, zval *source, const char *factory_name, HashTable *arguments, const as_model_configs_properties *configs)
{
    zend_string *name = function->common.arg_info[index].name;
    const bool depends = as_parameter_depends(function, index);
    const bool caches = depends && as_parameter_caches(function, index);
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

    if (depends) {
        if (!as_dependency_build(&resolved, source, "factory parameter", id, &argument)) {
            zval_ptr_dtor(&resolved);
            return AS_ARGUMENT_FAILED;
        }

        as_depends_value_store(id, &argument);
    } else {
        ZVAL_COPY_VALUE(&argument, &resolved);

        if (!depends_hydrate_definition(function, index, id, &argument)) {
            zval_ptr_dtor(&argument);
            return AS_ARGUMENT_FAILED;
        }
    }

    if (!as_validate_parameter_type(function, index, id, &argument, configs)) {
        zval_ptr_dtor(&argument);
        return AS_ARGUMENT_FAILED;
    }

    zend_hash_update(arguments, name, &argument);

    return AS_ARGUMENT_STORED;
}

/*
 * The arguments of a factory: each declared parameter names a definition of the
 * same source, resolved exactly as the parameter of a call() target is. The
 * arguments travel as named arguments, so a parameter left to its default costs
 * nothing.
 */
static bool depends_arguments(zend_function *function, zval *factory, zval *source, HashTable *arguments)
{
    if (function == NULL || function->type == ZEND_INTERNAL_FUNCTION) {
        return true;
    }

    as_model_configs_properties configs;

    if (!as_get_call_configs(function, &configs)) {
        return false;
    }

    // A factory that declares no strict follows the run it builds in, the way a
    // parameter of the call() target does
    if (!configs.strict_declared) {
        configs.strict = AS_G(run_strict);
        configs.strict_declared = true;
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

        const as_argument_result result = depends_argument(function, i, id, factory, source, factory_name, arguments, &configs);

        zend_string_release(id);

        if (result == AS_ARGUMENT_FAILED) {
            return false;
        }
    }

    return true;
}

bool as_dependency_build(zval *definition, zval *source, const char *kind, zend_string *id, zval *out)
{
    if (!zend_is_callable(definition, 0, NULL)) {
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidDependencyException, 0, "The #[Depends] %s needs a callable factory for \"%s\", %s given.", kind, id != NULL ? ZSTR_VAL(id) : "", zend_zval_type_name(definition)
        );
        return false;
    }

    const uint32_t limit = AS_G(validation_depth_limit);

    // ponytail: a cycle of factories stops at the depth limit instead of being
    // detected by id; an in-progress marker in the cache would name the cycle
    if (UNEXPECTED(AS_G(validation_depth) >= limit)) {
        zend_throw_exception_ex(class_AS_Exceptions_MaxDepthException, 0, "Maximum dependency nesting depth of %u exceeded: the #[Depends] factories resolve each other too deeply.", limit);
        return false;
    }

    zend_fcall_info fci;
    zend_fcall_info_cache fcc;

    if (zend_fcall_info_init(definition, 0, &fci, &fcc, NULL, NULL) != SUCCESS) {
        return false;
    }

    // The definition may be dropped while it runs: keep the callable alive
    zval factory;
    ZVAL_COPY(&factory, definition);

    HashTable arguments;
    zend_hash_init(&arguments, 4, NULL, ZVAL_PTR_DTOR, 0);

    // Every level of the chain holds C stack: the arguments resolve other
    // factories, and the call itself may reach back into this function
    AS_G(validation_depth)++;

    bool built = false;

    if (depends_arguments(fcc.function_handler, &factory, source, &arguments)) {
        ZVAL_UNDEF(out);
        fci.size = sizeof(fci);
        fci.retval = out;
        fci.param_count = 0;
        fci.params = NULL;
        fci.named_params = zend_hash_num_elements(&arguments) == 0 ? NULL : &arguments;

        built = zend_call_function(&fci, &fcc) == SUCCESS && EG(exception) == NULL;
    }

    AS_G(validation_depth)--;
    zend_hash_destroy(&arguments);
    zval_ptr_dtor(&factory);

    return built;
}

ZEND_METHOD(AS_Depends, __construct)
{
    bool useCache = false;

    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_BOOL(useCache)
    ZEND_PARSE_PARAMETERS_END();

    zend_update_property_bool(AS_Depends_ce, Z_OBJ_P(getThis()), "useCache", sizeof("useCache") - 1, useCache);
}

ZEND_METHOD(AS_Depends, cacheScope)
{
    zend_string *per = NULL;

    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_STR(per)
    ZEND_PARSE_PARAMETERS_END();

    bool per_request;

    if (per == NULL || zend_string_equals_literal_ci(per, "run")) {
        per_request = false;
    } else if (zend_string_equals_literal_ci(per, "request")) {
        per_request = true;
    } else {
        zend_argument_value_error(1, "must be \"request\" or \"run\", \"%s\" given", ZSTR_VAL(per));
        RETURN_THROWS();
    }

    // A scope change starts from an empty file: a value filed under the other
    // lifetime is not the value this one promises. RSHUTDOWN still drops the
    // values of the request scope
    if (per_request != AS_G(depends_cache_per_request)) {
        as_clear_depends_cache();
    }

    AS_G(depends_cache_per_request) = per_request;
}

ZEND_METHOD(AS_Depends, cacheClear)
{
    ZEND_PARSE_PARAMETERS_NONE();

    as_clear_depends_cache();
}

void as_register_DependsMarker_interface(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "DependsMarker", class_AS_DependsMarker_methods);
    AS_DependsMarker_ce = zend_register_internal_interface(&ce);
    ZEND_ASSERT(AS_DependsMarker_ce != NULL);
}

void as_register_Depends_class(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify", "Depends", class_AS_Depends_methods);
    AS_Depends_ce = zend_register_internal_class_ex(&ce, NULL);
    ZEND_ASSERT(AS_Depends_ce != NULL);
    AS_Depends_ce->ce_flags |= ZEND_ACC_READONLY_CLASS;

    ZEND_ASSERT(AS_DependsMarker_ce != NULL);
    zend_class_implements(AS_Depends_ce, 1, AS_DependsMarker_ce);

    /* No default: on a readonly class one would fill the property, and the
     * constructor's single write would fail. The constructor always sets it. */
    as_declare_typed_property(AS_Depends_ce, "useCache", ZEND_ACC_PUBLIC | ZEND_ACC_READONLY, (zend_type)ZEND_TYPE_INIT_MASK(MAY_BE_BOOL));

    /* The marker belongs to the point that consumes a dependency, not to the
     * factory: a function or method carrying it reports a compile error. */
    zend_internal_attribute_register(AS_Depends_ce, ZEND_ATTRIBUTE_TARGET_PARAMETER | ZEND_ATTRIBUTE_TARGET_PROPERTY);
}
