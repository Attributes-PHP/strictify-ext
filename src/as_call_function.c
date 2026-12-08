#include "as_call_function.h"
#include "as_base_model.h"
#include "as_compiled_model.h"
#include "as_exception.h"
#include "as_validate_function.h"
#include "as_globals.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_closures.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_interfaces.h"
#include "zend_hash.h"
#include "zend_string.h"
#include "zend_types.h"
#include <string.h>

/*
 * The dependencies source: a plain array or an ArrayAccess container.
 *
 * Array entries are borrowed from the hash table; offsetGet() results are
 * owned zvals the fetch releases after use. Containers are only asked for
 * the dependencies the call actually consumes, so a lazy container
 * builds a service only when a parameter needs it.
 */
typedef struct {
    zval *source;
    bool is_array;
    uint32_t positional_cursor;
} as_dependencies;

/* A fetched dependency: owned only when it came from offsetGet() */
typedef struct {
    zval value;
    bool owned;
} as_dependency;

static bool target_has_user_arg_info(const zend_function *function);
static bool parameter_is_sensitive(const zend_function *function, uint32_t index);
static zend_string *parameter_field_name(const zend_function *function, uint32_t index, zend_string *name, zval *aliases);
static zend_class_entry *parameter_class_ce(const zend_arg_info *arg_info, zend_class_entry *scope, zend_string **missing_class);
static bool report_missing_class_error(const zend_function *function, uint32_t index, zend_string *field_name, zend_string *class_name, const char *raw_name, const char *callable_name);
static void as_dependency_release(as_dependency *dependency);
static bool array_access_offset_call(as_dependencies *dependencies, const char *method, zval *offset, zval *retval);
static bool fetch_dependency_by_name(as_dependencies *dependencies, zend_string *name, as_dependency *dependency);
static bool fetch_next_positional_dependency(as_dependencies *dependencies, as_dependency *dependency);
static bool closure_is_depends(zend_object *closure);

/*
 * Whether the target's arg_info uses the userland layout (zend_arg_info
 * with zend_string names). Internal functions keep a different layout
 * (zend_internal_arg_info with char* names) and cannot declare model
 * parameters, so they receive their dependencies positionally only.
 */
static bool target_has_user_arg_info(const zend_function *function)
{
    return function->type != ZEND_INTERNAL_FUNCTION || (function->common.fn_flags & ZEND_ACC_USER_ARG_INFO) != 0;
}

/*
 * Whether the target's i-th parameter (0-based index) carries
 * #[\SensitiveParameter]. Parameter attributes live on the function's
 * attribute table; zend_get_parameter_attribute_str() takes the 0-based
 * index and applies the 1-based offset internally, so this works for
 * userland functions and for internal functions alike.
 */
static bool parameter_is_sensitive(const zend_function *function, uint32_t index)
{
    if (function->common.attributes == NULL) {
        return false;
    }

    return zend_get_parameter_attribute_str(function->common.attributes, "sensitiveparameter", sizeof("sensitiveparameter") - 1, index) != NULL;
}

/*
 * The name a parameter reads its payload from, and the prefix of its error
 * paths: the #[Alias] name when the parameter carries one, its own name
 * otherwise.
 *
 * The attribute value is stored in $aliases, which owns it for the rest of the
 * call: the returned name points into it. Returns NULL with a pending
 * exception for a malformed alias.
 */
static zend_string *parameter_field_name(const zend_function *function, uint32_t index, zend_string *name, zval *aliases)
{
    if (function->common.attributes == NULL) {
        return name;
    }

    zend_attribute *attribute = zend_get_parameter_attribute_str(function->common.attributes, "attributes\\strictify\\fields\\alias", sizeof("attributes\\strictify\\fields\\alias") - 1, index);
    if (attribute == NULL || attribute->argc == 0) {
        return name;
    }

    zval value;
    if (zend_get_attribute_value(&value, attribute, 0, function->common.scope) != SUCCESS) {
        return NULL;
    }

    const bool not_a_string = Z_TYPE(value) != IS_STRING;
    if (UNEXPECTED(not_a_string || Z_STRLEN(value) == 0)) {
        const char *callable_name = function->common.function_name != NULL ? ZSTR_VAL(function->common.function_name) : "the callable";
        const char *parameter_name = name != NULL ? ZSTR_VAL(name) : "";

        if (not_a_string) {
            zend_throw_exception_ex(class_AS_Exceptions_InvalidBaseModelException, 0, "The #[Alias] name of parameter $%s of %s() must be a string, %s given.", parameter_name, callable_name, zend_zval_type_name(&value));
        } else {
            zend_throw_exception_ex(class_AS_Exceptions_InvalidBaseModelException, 0, "The #[Alias] name of parameter $%s of %s() must not be empty.", parameter_name, callable_name);
        }

        zval_ptr_dtor(&value);
        return NULL;
    }

    if (Z_TYPE_P(aliases) == IS_UNDEF) {
        array_init(aliases);
    }
    zend_hash_next_index_insert(Z_ARRVAL_P(aliases), &value);

    return Z_STR(value);
}

/*
 * Resolves the class entry of a userland parameter type hint, or NULL when the
 * parameter has no single class type.
 *
 * $missing_class receives the class name of a hint that does not resolve, so
 * the caller can report it: no value can satisfy such a hint. A nullable hint
 * is left alone, since null still satisfies it.
 */
static zend_class_entry *parameter_class_ce(const zend_arg_info *arg_info, zend_class_entry *scope, zend_string **missing_class)
{
    *missing_class = NULL;

    if (!ZEND_TYPE_IS_SET(arg_info->type) || ZEND_TYPE_HAS_LIST(arg_info->type) || !ZEND_TYPE_HAS_NAME(arg_info->type)) {
        return NULL;
    }

    zend_string *name = ZEND_TYPE_NAME(arg_info->type);

    if (zend_string_equals_literal_ci(name, "self")) {
        return scope;
    }

    if (zend_string_equals_literal_ci(name, "parent")) {
        return scope != NULL ? scope->parent : NULL;
    }

    /* zend_lookup_class_ex() honours the CE cache of the hint and autoloads, so
     * a model the run has not loaded yet still hydrates */
    zend_class_entry *ce = zend_lookup_class_ex(name, NULL, ZEND_FETCH_CLASS_DEFAULT);

    if (ce == NULL && EG(exception) == NULL && !ZEND_TYPE_ALLOW_NULL(arg_info->type)) {
        *missing_class = name;
    }

    return ce;
}

/*
 * Reports a parameter whose type hint names a class that does not exist.
 *
 * No value can satisfy such a hint, so the parameter fails like any other
 * field instead of reaching the callable and making the engine raise a
 * TypeError that points at library internals.
 */
static bool report_missing_class_error(const zend_function *function, uint32_t index, zend_string *field_name, zend_string *class_name, const char *raw_name, const char *callable_name)
{
    zval errors;
    array_init(&errors);

    zval error_list;
    array_init(&error_list);

    /* A #[\SensitiveParameter] parameter is reported positionally: the named
     * message would disclose the parameter name in the error. */
    if (raw_name != NULL && !parameter_is_sensitive(function, index)) {
        add_next_index_str(&error_list, zend_strpprintf(0, "The type hint class %s of parameter $%s of %s() does not exist.", ZSTR_VAL(class_name), raw_name, callable_name));
    } else {
        add_next_index_str(&error_list, zend_strpprintf(0, "The type hint class %s of parameter %u of %s() does not exist.", ZSTR_VAL(class_name), (unsigned)(index + 1), callable_name));
    }

    zend_hash_update(Z_ARRVAL(errors), field_name != NULL ? field_name : class_name, &error_list);
    as_throw_validation_exception(&errors);
    zval_ptr_dtor(&errors);

    return false;
}

static void as_dependency_release(as_dependency *dependency)
{
    if (dependency->owned) {
        zval_ptr_dtor(&dependency->value);
    }
}

/*
 * Calls offsetExists()/offsetGet() on the container. Returns false without
 * touching retval when the call fails; a container exception propagates
 * as-is through the pending exception.
 */
static bool array_access_offset_call(as_dependencies *dependencies, const char *method, zval *offset, zval *retval)
{
    ZVAL_UNDEF(retval);

    if (zend_call_method(Z_OBJ_P(dependencies->source), NULL, NULL, method, strlen(method), retval, 1, offset, NULL) == NULL || EG(exception) != NULL) {
        if (Z_TYPE_P(retval) != IS_UNDEF) {
            zval_ptr_dtor(retval);
            ZVAL_UNDEF(retval);
        }
        return false;
    }

    return true;
}

/* Fetches a dependency by parameter name, without touching the cursor */
static bool fetch_dependency_by_name(as_dependencies *dependencies, zend_string *name, as_dependency *dependency)
{
    if (dependencies->source == NULL || name == NULL) {
        return false;
    }

    if (dependencies->is_array) {
        zval *entry = zend_hash_find(Z_ARRVAL_P(dependencies->source), name);
        if (entry == NULL) {
            return false;
        }

        ZVAL_COPY_VALUE(&dependency->value, entry);
        dependency->owned = false;
        return true;
    }

    zval offset;
    ZVAL_STR(&offset, name);

    zval exists;
    if (!array_access_offset_call(dependencies, "offsetexists", &offset, &exists)) {
        return false;
    }
    bool has_dependency = zend_is_true(&exists);
    zval_ptr_dtor(&exists);
    if (!has_dependency) {
        return false;
    }

    if (!array_access_offset_call(dependencies, "offsetget", &offset, &dependency->value)) {
        return false;
    }

    dependency->owned = true;
    return true;
}

/*
 * Takes the next unused positional entry of the dependencies source.
 *
 * Positional entries are consumed in order; named entries are matched
 * against parameter names in build_call_arguments() and skipped here.
 * Containers expose their positional entries through integer offsets, so
 * an ArrayObject behaves exactly like the equivalent array.
 */
static bool fetch_next_positional_dependency(as_dependencies *dependencies, as_dependency *dependency)
{
    if (dependencies->source == NULL) {
        return false;
    }

    uint32_t cursor = dependencies->positional_cursor;

    if (dependencies->is_array) {
        while (cursor < zend_hash_num_elements(Z_ARRVAL_P(dependencies->source))) {
            zval *entry = zend_hash_index_find(Z_ARRVAL_P(dependencies->source), cursor);
            cursor++;

            if (entry != NULL) {
                dependencies->positional_cursor = cursor;
                ZVAL_COPY_VALUE(&dependency->value, entry);
                dependency->owned = false;
                return true;
            }
        }

        dependencies->positional_cursor = cursor;
        return false;
    }

    zval offset;
    ZVAL_LONG(&offset, (zend_long)cursor);

    zval exists;
    if (!array_access_offset_call(dependencies, "offsetexists", &offset, &exists)) {
        return false;
    }
    bool has_dependency = zend_is_true(&exists);
    zval_ptr_dtor(&exists);
    dependencies->positional_cursor = cursor + 1;
    if (!has_dependency) {
        return false;
    }

    if (!array_access_offset_call(dependencies, "offsetget", &offset, &dependency->value)) {
        return false;
    }

    dependency->owned = true;
    return true;
}

/*
 * The params source: the raw data call() was given. An entry keyed by the
 * parameter name feeds that parameter; the entries keyed 0, 1, 2... feed the
 * parameters in declaration order. A named entry is never consumed
 * positionally, so mixing the two ways of keying the same array works.
 */
typedef struct {
    zval *source;
    uint32_t positional_cursor;
} as_params;

/* The params entry stored under $name, or NULL */
static zval *params_named(as_params *params, zend_string *name)
{
    if (name == NULL) {
        return NULL;
    }

    return zend_hash_find(Z_ARRVAL_P(params->source), name);
}

/* The next unused positional params entry, or NULL */
static zval *params_next_positional(as_params *params)
{
    const uint32_t count = zend_hash_num_elements(Z_ARRVAL_P(params->source));

    while (params->positional_cursor < count) {
        zval *entry = zend_hash_index_find(Z_ARRVAL_P(params->source), params->positional_cursor);
        params->positional_cursor++;

        if (entry != NULL) {
            return entry;
        }
    }

    return NULL;
}

/*
 * Whether the closure's function carries #[Depends], the marker that turns a
 * closure dependency into a factory. A closure built from a named function or
 * method (Closure::fromCallable(), first-class callable syntax) reports that
 * declaration's attributes, so the marker on the declaration counts too.
 */
static bool closure_is_depends(zend_object *closure)
{
    const zend_function *function = zend_get_closure_method_def(closure);

    if (function == NULL || function->common.attributes == NULL) {
        return false;
    }

    return zend_get_attribute_str(function->common.attributes, "attributes\\strictify\\depends", sizeof("attributes\\strictify\\depends") - 1) != NULL;
}

/*
 * A dependency holding a #[Depends] closure is a factory: it is called and its
 * result is injected. Any other value, an untagged closure included, is
 * injected as it is: the closure is the value.
 */
static bool dependency_value(zval *value, zval *out)
{
    if (Z_TYPE_P(value) != IS_OBJECT || !instanceof_function(Z_OBJCE_P(value), zend_ce_closure) || !closure_is_depends(Z_OBJ_P(value))) {
        ZVAL_COPY(out, value);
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

    return zend_call_function(&fci, &fcc) == SUCCESS && EG(exception) == NULL;
}

/*
 * The argument list being built. Past a skipped optional parameter every
 * value must be passed by name, or it would land on the wrong parameter.
 */
typedef struct {
    zval *positional;
    uint32_t positional_count;
    uint32_t positional_capacity;
    HashTable *named;
    bool gap;
} as_arguments;

static void arguments_push_positional(as_arguments *arguments, zval *value)
{
    if (arguments->positional_count == arguments->positional_capacity) {
        arguments->positional_capacity = arguments->positional_capacity > 0 ? arguments->positional_capacity * 2 : 4;
        arguments->positional = erealloc(arguments->positional, arguments->positional_capacity * sizeof(zval));
    }

    ZVAL_COPY(&arguments->positional[arguments->positional_count], value);
    arguments->positional_count++;
}

static void arguments_push(as_arguments *arguments, zval *value, const char *name, size_t name_len)
{
    if (!arguments->gap || name == NULL) {
        arguments_push_positional(arguments, value);
        return;
    }

    if (arguments->named == NULL) {
        arguments->named = emalloc(sizeof(HashTable));
        zend_hash_init(arguments->named, 4, NULL, ZVAL_PTR_DTOR, 0);
    }

    zval copy;
    ZVAL_COPY(&copy, value);
    zend_hash_str_update(arguments->named, name, name_len, &copy);
}

/*
 * The raw data of a model parameter: the params entry named after its field,
 * the next positional params entry, or a dependency named after its field. No
 * source at all is reported as a type error on the parameter, like any other
 * payload that is not an array or an instance of the model class.
 *
 * $field_name is the name the parameter reads its payload from and the prefix
 * of the errors the hydration raises.
 */
static bool model_argument(as_params *params, as_dependencies *dependencies, zend_string *field_name, zend_class_entry *ce, as_arguments *arguments, const char *raw_name, size_t raw_name_len)
{
    zval *raw = params_named(params, field_name);

    if (raw == NULL) {
        raw = params_next_positional(params);
    }

    zval dependency;
    ZVAL_UNDEF(&dependency);
    bool has_dependency = false;

    if (raw == NULL && field_name != NULL) {
        as_dependency fetched;
        if (fetch_dependency_by_name(dependencies, field_name, &fetched)) {
            if (!dependency_value(&fetched.value, &dependency)) {
                as_dependency_release(&fetched);
                return false;
            }
            as_dependency_release(&fetched);
            has_dependency = true;
            raw = &dependency;
        } else if (UNEXPECTED(EG(exception) != NULL)) {
            return false;
        }
    }

    if (raw != NULL && Z_TYPE_P(raw) == IS_OBJECT && instanceof_function(Z_OBJCE_P(raw), ce)) {
        // An already built model is passed through as it is
        arguments_push(arguments, raw, raw_name, raw_name_len);
        if (has_dependency) {
            zval_ptr_dtor(&dependency);
        }
        return true;
    }

    if (raw == NULL || Z_TYPE_P(raw) != IS_ARRAY) {
        // A model parameter with no usable payload, missing included, reports
        // its own type error
        zend_string *key = field_name != NULL ? zend_string_copy(field_name) : zend_string_copy(ce->name);
        zval errors;
        array_init(&errors);
        zval error_list;
        array_init(&error_list);
        add_next_index_str(&error_list, zend_strpprintf(0, "Must be %s", ZSTR_VAL(ce->name)));
        zend_hash_update(Z_ARRVAL(errors), key, &error_list);

        as_throw_validation_exception(&errors);
        zval_ptr_dtor(&errors);
        zend_string_release(key);
        if (has_dependency) {
            zval_ptr_dtor(&dependency);
        }
        return false;
    }

    zval model;
    object_init_ex(&model, ce);
    if (UNEXPECTED(EG(exception) != NULL)) {
        zval_ptr_dtor(&model);
        if (has_dependency) {
            zval_ptr_dtor(&dependency);
        }
        return false;
    }

    const zend_result hydrated = as_hydrate_model(raw, &model, field_name);
    if (has_dependency) {
        zval_ptr_dtor(&dependency);
    }

    if (hydrated == FAILURE) {
        zval_ptr_dtor(&model);
        return false;
    }

    arguments_push(arguments, &model, raw_name, raw_name_len);
    zval_ptr_dtor(&model);

    return true;
}

/*
 * Builds the argument list for the target function.
 *
 * A BaseModel parameter is hydrated from its raw data through the regular
 * validate() flow (ModelConfigs, hooks, ValidationException on invalid
 * data). Every other parameter takes the params entry named after it, the
 * next positional params entry, a dependency named after it, or the next
 * positional dependency, in that order. A parameter with an #[Alias] reads the
 * entry named by the alias instead, and reports its errors under the alias. A
 * skipped optional parameter falls back to its declared default, and the
 * arguments after it are passed by name. Leftover positional entries feed a
 * variadic target.
 */
static bool build_call_arguments(zend_function *function, zval *params_source, as_dependencies *dependencies, as_arguments *arguments)
{
    const bool user_arg_info = target_has_user_arg_info(function);
    const char *callable_name = function->common.function_name != NULL ? ZSTR_VAL(function->common.function_name) : "the callable";
    as_params params = {.source = params_source, .positional_cursor = 0};
    bool result = true;

    /* The #[Alias] values read for the parameters: the field names below point
     * into them, so they live until the argument list is built */
    zval aliases;
    ZVAL_UNDEF(&aliases);

    for (uint32_t i = 0; i < function->common.num_args; i++) {
        zend_string *name = NULL;
        const char *raw_name = NULL;
        size_t raw_name_len = 0;

        if (user_arg_info) {
            name = function->common.arg_info[i].name;
            if (name != NULL) {
                raw_name = ZSTR_VAL(name);
                raw_name_len = ZSTR_LEN(name);
            }
        } else if (function->common.arg_info != NULL) {
            const char *internal_name = ((const zend_internal_arg_info *)function->common.arg_info)[i].name;
            if (internal_name != NULL) {
                raw_name = internal_name;
                raw_name_len = strlen(internal_name);
            }
        }

        /*
         * Internal functions name their parameters inconsistently across
         * versions, so a name never matches one: they are fed positionally.
         */
        zend_string *field_name = name;

        if (user_arg_info) {
            field_name = parameter_field_name(function, i, name, &aliases);
            if (UNEXPECTED(field_name == NULL)) {
                result = false;
                break;
            }

            zend_string *missing_class = NULL;
            zend_class_entry *ce = parameter_class_ce(&function->common.arg_info[i], function->common.scope, &missing_class);

            if (UNEXPECTED(missing_class != NULL)) {
                result = report_missing_class_error(function, i, field_name, missing_class, raw_name, callable_name);
                break;
            }

            if (ce != NULL && instanceof_function(ce, AS_BaseModel_ce)) {
                if (!model_argument(&params, dependencies, field_name, ce, arguments, raw_name, raw_name_len)) {
                    result = false;
                    break;
                }
                continue;
            }
        }

        zval *value = params_named(&params, field_name);

        if (value == NULL) {
            value = params_next_positional(&params);
        }

        if (value != NULL) {
            arguments_push(arguments, value, raw_name, raw_name_len);
            continue;
        }

        as_dependency dependency;
        bool has_dependency = false;

        if (field_name != NULL && fetch_dependency_by_name(dependencies, field_name, &dependency)) {
            has_dependency = true;
        } else if (fetch_next_positional_dependency(dependencies, &dependency)) {
            has_dependency = true;
        }

        if (has_dependency) {
            zval resolved;
            if (!dependency_value(&dependency.value, &resolved)) {
                as_dependency_release(&dependency);
                result = false;
                break;
            }

            arguments_push(arguments, &resolved, raw_name, raw_name_len);
            zval_ptr_dtor(&resolved);
            as_dependency_release(&dependency);
            continue;
        }

        if (UNEXPECTED(EG(exception) != NULL)) {
            result = false;
            break;
        }

        // A declared default fills the parameter, and the gap widens
        if (i >= function->common.required_num_args) {
            arguments->gap = true;
            continue;
        }

        /* A #[\SensitiveParameter] parameter is reported positionally: the
         * named message would disclose the parameter name in the error. */
        if (raw_name != NULL && !parameter_is_sensitive(function, i)) {
            zend_throw_exception_ex(class_AS_Exceptions_CallException, 0, "No value provided for parameter $%s of %s().", raw_name, callable_name);
        } else {
            zend_throw_exception_ex(class_AS_Exceptions_CallException, 0, "No value provided for parameter %u of %s().", (unsigned)(i + 1), callable_name);
        }
        result = false;
        break;
    }

    // Variadic targets receive the leftover positional entries
    if (result && (function->common.fn_flags & ZEND_ACC_VARIADIC) != 0 && !arguments->gap) {
        zval *leftover;
        while ((leftover = params_next_positional(&params)) != NULL) {
            arguments_push_positional(arguments, leftover);
        }

        as_dependency dependency;
        while (fetch_next_positional_dependency(dependencies, &dependency)) {
            zval resolved;
            if (!dependency_value(&dependency.value, &resolved)) {
                as_dependency_release(&dependency);
                result = false;
                break;
            }

            arguments_push_positional(arguments, &resolved);
            zval_ptr_dtor(&resolved);
            as_dependency_release(&dependency);
        }

        if (UNEXPECTED(EG(exception) != NULL)) {
            result = false;
        }
    }

    if (Z_TYPE(aliases) != IS_UNDEF) {
        zval_ptr_dtor(&aliases);
    }

    return result;
}

static void release_call_arguments(zval *args, uint32_t args_count)
{
    for (uint32_t i = 0; i < args_count; i++) {
        zval_ptr_dtor(&args[i]);
    }
}

/*
 * Function implementation for call
 *
 * Calls a function with validated models: BaseModel parameters are
 * hydrated from the raw data array, other parameters come from the
 * dependencies array or ArrayAccess container. Returns the callable's
 * return value.
 */
static void as_call_with_arguments(INTERNAL_FUNCTION_PARAMETERS, zval *function, zval *params, zval *dependencies);

/* Function implementation for call */
ZEND_FUNCTION(call)
{
    zval *function;
    zval *params;
    zval *dependencies = NULL;
    zend_long max_depth = AS_MAX_VALIDATION_DEPTH;

    ZEND_PARSE_PARAMETERS_START(2, 4)
    Z_PARAM_ZVAL(function)
    Z_PARAM_ARRAY(params)
    Z_PARAM_OPTIONAL
    Z_PARAM_ZVAL(dependencies)
    Z_PARAM_LONG(max_depth)
    ZEND_PARSE_PARAMETERS_END();

    if (max_depth < 1) {
        zend_argument_value_error(4, "must be greater than 0, " ZEND_LONG_FMT " given", max_depth);
        RETURN_THROWS();
    }

    uint32_t previous_limit = as_apply_validation_depth_limit(max_depth);
    as_call_with_arguments(INTERNAL_FUNCTION_PARAM_PASSTHRU, function, params, dependencies);
    as_restore_validation_depth_limit(previous_limit);
}

/* The $maxDepth limit is already applied: build the arguments, validate the
 * model ones and dispatch the call. */
static void as_call_with_arguments(INTERNAL_FUNCTION_PARAMETERS, zval *function, zval *params, zval *dependencies)
{
    as_dependencies dependencies_source = {
        .source = dependencies,
        .is_array = dependencies != NULL && Z_TYPE_P(dependencies) == IS_ARRAY,
        .positional_cursor = 0,
    };

    // A container is only required to implement ArrayAccess: ArrayObject
    // and any lazy DI container qualify
    if (dependencies != NULL && !dependencies_source.is_array && (Z_TYPE_P(dependencies) != IS_OBJECT || !instanceof_function(Z_OBJCE_P(dependencies), zend_ce_arrayaccess))) {
        zend_argument_type_error(3, "must be of type array|ArrayAccess, %s given", zend_zval_type_name(dependencies));
        RETURN_THROWS();
    }

    char *error = NULL;
    zend_fcall_info fci;
    zend_fcall_info_cache fcc;

    if (zend_fcall_info_init(function, 0, &fci, &fcc, NULL, &error) != SUCCESS) {
        if (error != NULL) {
            zend_throw_exception(zend_ce_type_error, error, 0);
            efree(error);
        }
        RETURN_THROWS();
    }

    zend_function *target = fcc.function_handler;

    // The positional buffer grows on demand: a variadic target can receive
    // more arguments than the callable declares
    as_arguments arguments = {
        .positional = NULL,
        .positional_count = 0,
        .positional_capacity = 0,
        .named = NULL,
        .gap = false,
    };

    if (!build_call_arguments(target, params, &dependencies_source, &arguments)) {
        release_call_arguments(arguments.positional, arguments.positional_count);
        if (arguments.named != NULL) {
            zend_hash_destroy(arguments.named);
            efree(arguments.named);
        }
        RETURN_THROWS();
    }

    zval retval;
    ZVAL_UNDEF(&retval);

    fci.size = sizeof(fci);
    fci.object = fcc.object;
    fci.retval = &retval;
    fci.param_count = arguments.positional_count;
    fci.params = arguments.positional;
    fci.named_params = arguments.named;

    zend_result call_result = zend_call_function(&fci, &fcc);

    release_call_arguments(arguments.positional, arguments.positional_count);
    if (arguments.positional != NULL) {
        efree(arguments.positional);
    }
    if (arguments.named != NULL) {
        zend_hash_destroy(arguments.named);
        efree(arguments.named);
    }

    if (call_result != SUCCESS || UNEXPECTED(EG(exception) != NULL)) {
        if (Z_TYPE(retval) != IS_UNDEF) {
            zval_ptr_dtor(&retval);
        }
        RETURN_THROWS();
    }

    ZVAL_COPY_VALUE(return_value, &retval);
}
