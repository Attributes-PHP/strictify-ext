#include "as_call_function.h"
#include "as_base_model.h"
#include "as_container.h"
#include "as_depends.h"
#include "as_compiled_model.h"
#include "fields/as_constraint.h"
#include "fields/as_dependency.h"
#include "as_call_configs.h"
#include "as_exception.h"
#include "validators/as_typehint_validator.h"
#include "as_validate_function.h"
#include "as_globals.h"
#include "helpers/as_error_messages.h"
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
 * The dependencies source: a plain array or a Container.
 *
 * Array entries are borrowed from the hash table; Container::get() results
 * are owned zvals the fetch releases after use. Containers are only asked
 * for the dependencies the call actually consumes, so a lazy container
 * builds a service only when a parameter needs it, and each fetch hands the
 * container the ReflectionParameter of the parameter it serves.
 */
typedef struct {
    zval *source;
    zval *callable;
    bool is_array;
    uint32_t positional_cursor;
} as_dependencies;

/* A fetched dependency: owned only when it came from offsetGet() */
typedef struct {
    zval value;
    bool owned;
} as_dependency;

/*
 * The class arms of a parameter type hint, resolved once before a value is
 * looked up.
 *
 * $models holds the BaseModel arms in hydration order. $missing owns the
 * class names of a hint no non-null value can satisfy, so the caller can
 * report them.
 */
typedef struct {
    zend_class_entry **models;
    uint32_t model_count;
    bool model_from_union;
    zval missing;
    bool unsatisfiable;
    bool nullable;
} as_parameter_hint;

static bool target_has_user_arg_info(const zend_function *function);
static bool parameter_is_sensitive(const zend_function *function, uint32_t index);
static bool validate_parameter(zend_function *function, uint32_t index, zend_string *field_name, zval *value, const as_model_configs_properties *configs, bool from_payload);
static bool parameter_has_dependency(zend_function *function, uint32_t index);
static bool validate_dependency_parameter(zend_function *function, uint32_t index, zend_string *field_name, zval *value, const as_model_configs_properties *configs, bool from_payload, bool *dependency_provided);
static bool validate_parameter_type(zend_function *function, uint32_t index, zend_string *field_name, zval *value, const as_model_configs_properties *configs);
static zend_string *parameter_field_name(const zend_function *function, uint32_t index, zend_string *name, char alias_generator, zval *aliases);
static void hint_init(as_parameter_hint *hint);
static void hint_release(as_parameter_hint *hint);
static void resolve_parameter_hint(const zend_arg_info *arg_info, zend_class_entry *scope, as_parameter_hint *hint);
static bool order_union_model_arms(const zend_function *function, uint32_t index, as_parameter_hint *hint);
static bool capture_union_validation_error(const as_parameter_hint *hint, zval *error);
static bool report_missing_class_error(const zend_function *function, uint32_t index, zend_string *field_name, zval *class_names, const char *raw_name, const char *callable_name);
static bool report_missing_argument_error(const zend_function *function, uint32_t index, zend_string *field_name, const char *raw_name, size_t raw_name_len, const char *callable_name);
static void as_dependency_release(as_dependency *dependency);
static bool fetch_container_dependency(as_dependencies *dependencies, zval *id, uint32_t parameter_index, as_dependency *dependency);
static bool fetch_dependency_by_name(as_dependencies *dependencies, zend_string *name, uint32_t parameter_index, as_dependency *dependency);
static bool fetch_next_positional_dependency(as_dependencies *dependencies, uint32_t parameter_index, as_dependency *dependency);
static zend_class_entry *resolve_hint_class(zend_string *name, zend_class_entry *scope);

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
 * #[\SensitiveParameter] or the extension's own #[Sensitive] field
 * attribute. Parameter attributes live on the function's attribute table;
 * zend_get_parameter_attribute_str() takes the 0-based index and applies the
 * 1-based offset internally, so this works for userland functions and for
 * internal functions alike.
 *
 * Only the engine attribute reaches the stack trace: it substitutes the
 * argument with a SensitiveParameterValue. #[Sensitive] covers the errors
 * call() raises itself, and leaves the trace alone.
 */
static bool parameter_is_sensitive(const zend_function *function, uint32_t index)
{
    if (function->common.attributes == NULL) {
        return false;
    }

    return zend_get_parameter_attribute_str(function->common.attributes, "sensitiveparameter", sizeof("sensitiveparameter") - 1, index) != NULL ||
           zend_get_parameter_attribute_str(function->common.attributes, "attributes\\strictify\\fields\\sensitive", sizeof("attributes\\strictify\\fields\\sensitive") - 1, index) != NULL;
}

/*
 * Checks a scalar payload against the parameter's type hint.
 *
 * Only scalars are checked here: an array, an object or a resource is left to
 * the engine, and to the model hydration that owns the class arms. A null is
 * accepted by a nullable hint alone.
 *
 * A mismatch reports under the parameter's field name, so call() fails the way
 * validate() fails a property, instead of handing the engine a payload it would
 * silently coerce.
 */
static bool validate_parameter_type(zend_function *function, uint32_t index, zend_string *field_name, zval *value, const as_model_configs_properties *configs)
{
    if (!target_has_user_arg_info(function) || field_name == NULL) {
        return true;
    }

    const zend_arg_info *arg_info = &function->common.arg_info[index];

    if (!ZEND_TYPE_IS_SET(arg_info->type)) {
        return true;
    }

    const zend_uchar value_type = Z_TYPE_P(value);

    if (value_type != IS_NULL && value_type != IS_TRUE && value_type != IS_FALSE && value_type != IS_LONG && value_type != IS_DOUBLE && value_type != IS_STRING) {
        return true;
    }

    /* The builtin arms of a list hint live in its mask, not in its members */
    const uint32_t mask = ZEND_TYPE_PURE_MASK(arg_info->type) & (MAY_BE_LONG | MAY_BE_DOUBLE | MAY_BE_STRING | MAY_BE_BOOL | MAY_BE_NULL);

    if (mask == 0) {
        return true;
    }

    /* The mask bits are the zval type codes, so this is the containment fast
     * path validate() takes: an exact match holds in either mode, and only a
     * value of another scalar type reaches the coercion below */
    if ((mask & (1u << value_type)) != 0) {
        return true;
    }

    as_field field = {.parent = NULL, .name = field_name, .value = value};

    if (value_type != IS_NULL && as_coerce_scalar_mask(&field, mask & ~(uint32_t)MAY_BE_NULL, configs->strict)) {
        return true;
    }

    /* The scalar arms rejected the value: a class arm of the hint may still
     * accept it. An enum arm coerces a scalar in both strict and loose mode,
     * the same way validate() coerces a model property — backed enums take
     * their backing value, pure enums take the case name.
     *
     * ZEND_TYPE_FOREACH covers both encodings of a class arm sharing the hint
     * with builtin arms: a type list (several class arms) and a single class
     * name carrying a builtin mask (one class arm, e.g. int|Status). */
    if (value_type != IS_NULL) {
        const zend_type type = arg_info->type;
        const zend_type *arm;
        ZEND_TYPE_FOREACH(type, arm)
        {
            if (!ZEND_TYPE_HAS_NAME(*arm)) {
                continue;
            }

            zend_class_entry *ce = resolve_hint_class(ZEND_TYPE_NAME(*arm), function->common.scope);

            if (UNEXPECTED(EG(exception) != NULL)) {
                return false;
            }

            if (ce != NULL && (ce->ce_flags & ZEND_ACC_ENUM) && as_coerce_enum(value, ce)) {
                return true;
            }
        }
        ZEND_TYPE_FOREACH_END();
    }

    as_property_info property = {
        .model = NULL,
        .model_ce = function->common.scope,
        .property = NULL,
        .type = &arg_info->type,
        .sensitive = parameter_is_sensitive(function, index),
    };

    zval errors;
    array_init(&errors);
    as_add_field_error_with_prefix(AS_ERROR_TYPE, &field, &property, &errors);
    as_throw_validation_exception(&errors);
    zval_ptr_dtor(&errors);

    return false;
}

bool as_validate_parameter_type(zend_function *function, uint32_t index, zend_string *field_name, zval *value, const as_model_configs_properties *configs)
{
    return validate_parameter_type(function, index, field_name, value, configs);
}

/*
 * Applies the string normalizations of the #[CallConfigs] of the callable
 * (stripWhitespace, strToLower, strToUpper) to a parameter value, the way
 * validate() normalizes a model property: only a string bound for a hint that
 * accepts one is touched, and the normalized string replaces the value in
 * place, so the constraints and the callable see it.
 */
static void transform_parameter_value(zval *value, const zend_arg_info *arg_info, const as_model_configs_properties *configs)
{
    if (!(configs->strip_whitespace || configs->str_to_lower || configs->str_to_upper) || Z_TYPE_P(value) != IS_STRING) {
        return;
    }

    if (ZEND_TYPE_IS_SET(arg_info->type) && (ZEND_TYPE_PURE_MASK(arg_info->type) & (1u << IS_STRING)) == 0) {
        return;
    }

    zend_string *transformed = as_apply_string_transforms(Z_STR_P(value), configs);
    zval_ptr_dtor(value);
    ZVAL_STR(value, transformed);
}

static bool parameter_has_dependency(zend_function *function, uint32_t index)
{
    if (function->common.attributes == NULL || !target_has_user_arg_info(function)) {
        return false;
    }

    zend_attribute *attribute;
    ZEND_HASH_FOREACH_PTR(function->common.attributes, attribute)
    {
        if (attribute->offset != index + 1) {
            continue;
        }

        zend_class_entry *ce = zend_lookup_class(attribute->name);
        if (ce != NULL && instanceof_function(ce, AS_Fields_Dependency_ce)) {
            return true;
        }
    }
    ZEND_HASH_FOREACH_END();

    return false;
}

/*
 * Applies the string normalizations, the type hint and the constraint
 * attributes of a parameter to the value it takes, reporting a failure under
 * the parameter's field name like validate() reports a property one.
 *
 * The value follows the #[CallConfigs] of the callable the way a model property
 * follows the ModelConfigs of its class: the string normalizations run first, so
 * every later check sees the normalized value, strict, the default, requires
 * the exact type, and loose coerces a scalar the way validate() coerces a
 * loose-mode property.
 *
 * shortcut: the constraint instances are built on every call, since there is no
 * compiled per-parameter plan to own them; upgrade to a per-function cache if
 * constrained parameters ever show up in a hot call() path.
 */
static bool validate_parameter(zend_function *function, uint32_t index, zend_string *field_name, zval *value, const as_model_configs_properties *configs, bool from_payload)
{
    if (parameter_has_dependency(function, index)) {
        return validate_dependency_parameter(function, index, field_name, value, configs, from_payload, NULL);
    }

    if (target_has_user_arg_info(function)) {
        transform_parameter_value(value, &function->common.arg_info[index], configs);
    }

    if (!validate_parameter_type(function, index, field_name, value, configs)) {
        return false;
    }

    if (function->common.attributes == NULL || !target_has_user_arg_info(function) || field_name == NULL) {
        return true;
    }

    /* The parameter attributes are the entries of the function's table whose
     * offset is the 1-based parameter index */
    HashTable attributes;
    zend_hash_init(&attributes, 4, NULL, NULL, 0);

    zend_attribute *attribute;
    ZEND_HASH_FOREACH_PTR(function->common.attributes, attribute)
    {
        if (attribute->offset == index + 1) {
            zend_hash_next_index_insert_ptr(&attributes, attribute);
        }
    }
    ZEND_HASH_FOREACH_END();

    if (zend_hash_num_elements(&attributes) == 0) {
        zend_hash_destroy(&attributes);
        return true;
    }

    const zend_arg_info *arg_info = &function->common.arg_info[index];
    const char *callable_name = function->common.function_name != NULL ? ZSTR_VAL(function->common.function_name) : "the callable";

    zend_string *target = arg_info->name != NULL ? zend_strpprintf(0, "parameter $%s of %s()", ZSTR_VAL(arg_info->name), callable_name) : zend_strpprintf(0, "parameter %u of %s()", (unsigned)(index + 1), callable_name);

    as_compiled_constraint *constraints = NULL;
    uint32_t count = 0;
    const bool compiled = as_compile_constraints(&attributes, function->common.scope, target, &constraints, &count);

    zend_string_release(target);
    zend_hash_destroy(&attributes);

    if (!compiled) {
        return false;
    }

    if (count == 0) {
        return true;
    }

    as_field field = {.parent = NULL, .name = field_name, .value = value};
    as_property_info property = {
        .model = NULL,
        .model_ce = function->common.scope,
        .property = NULL,
        .type = &arg_info->type,
        .sensitive = parameter_is_sensitive(function, index),
        .configs = configs,
    };

    zval errors;
    array_init(&errors);

    bool valid = true;
    for (uint32_t i = 0; i < count; i++) {
        if (!constraints[i].validate(&constraints[i].instance, &field, &property, &errors)) {
            valid = false;
        }

        /* A constraint may throw instead of reporting an error (a userland
         * one, for example): let the exception propagate. */
        if (UNEXPECTED(EG(exception) != NULL)) {
            as_free_constraints(constraints, count);
            zval_ptr_dtor(&errors);
            return false;
        }
    }

    as_free_constraints(constraints, count);

    if (valid) {
        zval_ptr_dtor(&errors);
        return true;
    }

    as_throw_validation_exception(&errors);
    zval_ptr_dtor(&errors);

    return false;
}

static bool validate_dependency_parameter(zend_function *function, uint32_t index, zend_string *field_name, zval *value, const as_model_configs_properties *configs, bool from_payload, bool *dependency_provided)
{
    if (dependency_provided != NULL) {
        *dependency_provided = false;
    }

    as_compiled_constraint *constraints = NULL;
    uint32_t count = 0;

    if (function->common.attributes != NULL && target_has_user_arg_info(function) && field_name != NULL) {
        HashTable attributes;
        zend_hash_init(&attributes, 4, NULL, NULL, 0);

        zend_attribute *attribute;
        ZEND_HASH_FOREACH_PTR(function->common.attributes, attribute)
        {
            if (attribute->offset == index + 1) {
                zend_hash_next_index_insert_ptr(&attributes, attribute);
            }
        }
        ZEND_HASH_FOREACH_END();

        if (zend_hash_num_elements(&attributes) > 0) {
            const zend_arg_info *arg_info = &function->common.arg_info[index];
            const char *callable_name = function->common.function_name != NULL ? ZSTR_VAL(function->common.function_name) : "the callable";
            zend_string *target =
                arg_info->name != NULL ? zend_strpprintf(0, "parameter $%s of %s()", ZSTR_VAL(arg_info->name), callable_name) : zend_strpprintf(0, "parameter %u of %s()", (unsigned)(index + 1), callable_name);

            const bool compiled = as_compile_constraints(&attributes, function->common.scope, target, &constraints, &count);
            zend_string_release(target);
            if (!compiled) {
                zend_hash_destroy(&attributes);
                return false;
            }
        }
        zend_hash_destroy(&attributes);
    }

    const zend_arg_info *arg_info = target_has_user_arg_info(function) ? &function->common.arg_info[index] : NULL;
    as_field field = {.parent = NULL, .name = field_name, .value = value};
    as_property_info property = {
        .model = NULL,
        .model_ce = function->common.scope,
        .property = NULL,
        .type = arg_info != NULL ? &arg_info->type : NULL,
        .sensitive = arg_info != NULL && parameter_is_sensitive(function, index),
        .configs = configs,
    };

    bool provided = false;
    /* The payload always wins: a dependency attribute resolves only when
     * the payload omits the key, exactly like a definition. */
    for (uint32_t i = 0; i < count; i++) {
        if (!constraints[i].dependency || from_payload) {
            continue;
        }
        const as_dependency_result resolution = as_resolve_dependency_constraint(&constraints[i].instance, &field, &property, value);
        if (resolution == AS_DEPENDENCY_FAILED) {
            as_free_constraints(constraints, count);
            return false;
        }
        if (resolution == AS_DEPENDENCY_FOUND) {
            provided = true;
        }
    }

    if (Z_TYPE_P(value) == IS_UNDEF) {
        as_free_constraints(constraints, count);
        return true;
    }

    if (provided && dependency_provided != NULL) {
        *dependency_provided = true;
    }

    if (!provided && target_has_user_arg_info(function)) {
        transform_parameter_value(value, &function->common.arg_info[index], configs);
    }

    if (!validate_parameter_type(function, index, field_name, value, configs)) {
        as_free_constraints(constraints, count);
        return false;
    }

    if (count == 0) {
        as_free_constraints(constraints, count);
        return true;
    }

    zval errors;
    array_init(&errors);
    bool valid = true;

    for (uint32_t i = 0; i < count; i++) {
        if (constraints[i].validate == NULL) {
            continue;
        }
        if (!constraints[i].validate(&constraints[i].instance, &field, &property, &errors)) {
            valid = false;
        }
        if (UNEXPECTED(EG(exception) != NULL)) {
            as_free_constraints(constraints, count);
            zval_ptr_dtor(&errors);
            return false;
        }
    }

    as_free_constraints(constraints, count);
    if (valid) {
        zval_ptr_dtor(&errors);
        return true;
    }

    as_throw_validation_exception(&errors);
    zval_ptr_dtor(&errors);
    return false;
}

/*
 * Validates a value the call() does not own, on a copy of it: a loose coercion
 * or a string normalization rewrites the value in place, and the array it was
 * read from belongs to the caller — it is taken by value and may be an
 * immutable literal shared with every other execution of the same expression.
 *
 * Returns false with a pending exception, having released the copy. The caller
 * owns $value on success and must release it.
 */
static bool validate_borrowed_parameter(zend_function *function, uint32_t index, zend_string *field_name, zval *source, const as_model_configs_properties *configs, zval *value, bool from_payload)
{
    ZVAL_COPY(value, source);

    if (!validate_parameter(function, index, field_name, value, configs, from_payload)) {
        zval_ptr_dtor(value);
        return false;
    }

    return true;
}

/*
 * The name a parameter without an #[Alias] reads its payload from: its own
 * name, or the one the #[CallConfigs] aliasGenerator of the callable derives from
 * it, the way validate() derives the expected key of a model property. The
 * generated name is stored in $aliases, which owns it for the rest of the call.
 */
static zend_string *generated_field_name(zend_string *name, char alias_generator, zval *aliases)
{
    if (name == NULL || alias_generator == false) {
        return name;
    }

    zval generated;
    ZVAL_STR(&generated, as_generate_field_name(name, alias_generator));

    if (Z_TYPE_P(aliases) == IS_UNDEF) {
        array_init(aliases);
    }
    zend_hash_next_index_insert(Z_ARRVAL_P(aliases), &generated);

    return Z_STR(generated);
}

/*
 * The name a parameter reads its payload from, and the prefix of its error
 * paths: the #[Alias] name when the parameter carries one, the name the
 * aliasGenerator derives otherwise, and its own name when it carries neither.
 *
 * The resolved name is stored in $aliases, which owns it for the rest of the
 * call: the returned name points into it. Returns NULL with a pending
 * exception for a malformed alias.
 */
static zend_string *parameter_field_name(const zend_function *function, uint32_t index, zend_string *name, char alias_generator, zval *aliases)
{
    zend_attribute *attribute = NULL;

    if (function->common.attributes != NULL) {
        attribute = zend_get_parameter_attribute_str(function->common.attributes, "attributes\\strictify\\fields\\alias", sizeof("attributes\\strictify\\fields\\alias") - 1, index);
    }

    if (attribute == NULL || attribute->argc == 0) {
        return generated_field_name(name, alias_generator, aliases);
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
 * Resolves a class name the way the engine resolves a type hint: `self` and
 * `parent` against the declaring scope, every other name with autoloading, so
 * a model the run has not loaded yet still resolves.
 */
static zend_class_entry *resolve_hint_class(zend_string *name, zend_class_entry *scope)
{
    if (zend_string_equals_literal_ci(name, "self")) {
        return scope;
    }

    if (zend_string_equals_literal_ci(name, "parent")) {
        return scope != NULL ? scope->parent : NULL;
    }

    /* zend_lookup_class_ex() honours the CE cache of the hint and autoloads, so
     * a model the run has not loaded yet still hydrates */
    return zend_lookup_class_ex(name, NULL, ZEND_FETCH_CLASS_DEFAULT);
}

/*
 * Whether one arm of a hint accepts a non-null value. A class name that does
 * not resolve cannot, so it is added to $missing for the caller to report. A
 * null-only arm accepts no non-null value either, but it names no class.
 */
static bool named_arm_satisfiable(zend_type type, zend_class_entry *scope, zval *missing)
{
    if (ZEND_TYPE_HAS_NAME(type)) {
        zend_string *name = ZEND_TYPE_NAME(type);

        if (resolve_hint_class(name, scope) != NULL) {
            return true;
        }

        if (EG(exception) == NULL) {
            add_next_index_str(missing, zend_string_copy(name));
        }

        return false;
    }

    return (ZEND_TYPE_PURE_MASK(type) & ~MAY_BE_NULL) != 0;
}

/* Every member of an intersection must resolve: the value has to be an
 * instance of all of them. */
static bool intersection_satisfiable(zend_type type, zend_class_entry *scope, zval *missing)
{
    bool satisfiable = true;
    const zend_type *member;

    ZEND_TYPE_LIST_FOREACH(ZEND_TYPE_LIST(type), member)
    {
        if (!named_arm_satisfiable(*member, scope, missing)) {
            satisfiable = false;
        }

        if (EG(exception) != NULL) {
            return true;
        }
    }
    ZEND_TYPE_LIST_FOREACH_END();

    return satisfiable;
}

/* Any single arm of a union satisfies the whole hint */
static bool union_satisfiable(zend_type type, zend_class_entry *scope, zval *missing)
{
    /* The builtin arms of a type list live in its mask, not in its members */
    bool satisfiable = (ZEND_TYPE_PURE_MASK(type) & ~MAY_BE_NULL) != 0;
    const zend_type *arm;

    ZEND_TYPE_LIST_FOREACH(ZEND_TYPE_LIST(type), arm)
    {
        const bool arm_satisfiable = ZEND_TYPE_IS_INTERSECTION(*arm) ? intersection_satisfiable(*arm, scope, missing) : named_arm_satisfiable(*arm, scope, missing);

        if (arm_satisfiable) {
            satisfiable = true;
        }

        if (EG(exception) != NULL) {
            return true;
        }
    }
    ZEND_TYPE_LIST_FOREACH_END();

    return satisfiable;
}

/* The direct BaseModel arms of a union, in hydration order. */
static void union_model_arms(zend_type type, zend_class_entry *scope, as_parameter_hint *hint)
{
    const zend_type *arm;

    ZEND_TYPE_LIST_FOREACH(ZEND_TYPE_LIST(type), arm)
    {
        if (ZEND_TYPE_IS_INTERSECTION(*arm) || !ZEND_TYPE_HAS_NAME(*arm)) {
            continue;
        }

        zend_class_entry *ce = resolve_hint_class(ZEND_TYPE_NAME(*arm), scope);

        if (EG(exception) != NULL) {
            return;
        }

        if (ce != NULL && instanceof_function(ce, AS_BaseModel_ce)) {
            hint->models = erealloc(hint->models, (hint->model_count + 1) * sizeof(*hint->models));
            hint->models[hint->model_count++] = ce;
        }
    }
    ZEND_TYPE_LIST_FOREACH_END();
}

static void hint_init(as_parameter_hint *hint)
{
    hint->models = NULL;
    hint->model_count = 0;
    hint->model_from_union = false;
    hint->unsatisfiable = false;
    hint->nullable = false;
    ZVAL_UNDEF(&hint->missing);
}

static void hint_release(as_parameter_hint *hint)
{
    if (hint->models != NULL) {
        efree(hint->models);
        hint->models = NULL;
        hint->model_count = 0;
    }

    if (Z_TYPE(hint->missing) != IS_UNDEF) {
        zval_ptr_dtor(&hint->missing);
        ZVAL_UNDEF(&hint->missing);
    }
}

static bool order_union_model_arms(const zend_function *function, uint32_t index, as_parameter_hint *hint)
{
    if (hint->model_count < 2 || function->common.attributes == NULL) {
        return true;
    }

    zend_attribute *attribute = zend_get_parameter_attribute_str(function->common.attributes, "attributes\\strictify\\fields\\union", sizeof("attributes\\strictify\\fields\\union") - 1, index);
    if (attribute == NULL) {
        return true;
    }

    uint32_t ordered = 0;
    for (uint32_t i = 0; i < attribute->argc; i++) {
        zval value;
        if (zend_get_attribute_value(&value, attribute, i, function->common.scope) != SUCCESS) {
            return false;
        }

        if (Z_TYPE(value) == IS_STRING) {
            zend_class_entry *ce = resolve_hint_class(Z_STR(value), function->common.scope);
            if (EG(exception) != NULL) {
                zval_ptr_dtor(&value);
                return false;
            }

            if (ce != NULL) {
                for (uint32_t j = ordered; j < hint->model_count; j++) {
                    if (hint->models[j] != ce) {
                        continue;
                    }

                    zend_class_entry *swap = hint->models[ordered];
                    hint->models[ordered] = hint->models[j];
                    hint->models[j] = swap;
                    ordered++;
                    break;
                }
            }
        }

        zval_ptr_dtor(&value);
    }

    return true;
}

static bool capture_union_validation_error(const as_parameter_hint *hint, zval *error)
{
    if (!hint->model_from_union || hint->model_count < 2 || EG(exception) == NULL || !instanceof_function(EG(exception)->ce, class_AS_Exceptions_ValidationException)) {
        return false;
    }

    if (Z_TYPE_P(error) != IS_UNDEF) {
        zval_ptr_dtor(error);
    }

    ZVAL_OBJ_COPY(error, EG(exception));
    zend_clear_exception();

    return true;
}

/*
 * Resolves the class arms of a userland parameter type hint before any value is
 * looked up: the models to hydrate and the class names that do not exist.
 *
 * A hint no non-null value can satisfy is reported instead of passing the raw
 * payload to the callable, which would only make the engine raise a TypeError
 * that points at library internals. A nullable hint still accepts null, so its
 * missing classes are reported only once a non-null value is chosen.
 */
static void resolve_parameter_hint(const zend_arg_info *arg_info, zend_class_entry *scope, as_parameter_hint *hint)
{
    if (!ZEND_TYPE_IS_SET(arg_info->type)) {
        return;
    }

    const zend_type type = arg_info->type;
    hint->nullable = ZEND_TYPE_ALLOW_NULL(type);

    if (ZEND_TYPE_HAS_LIST(type)) {
        zval missing;
        array_init(&missing);

        const bool intersection = ZEND_TYPE_IS_INTERSECTION(type);
        const bool satisfiable = intersection ? intersection_satisfiable(type, scope, &missing) : union_satisfiable(type, scope, &missing);

        if (satisfiable) {
            if (!intersection && EG(exception) == NULL) {
                union_model_arms(type, scope, hint);
                hint->model_from_union = hint->model_count > 0;
            }

            zval_ptr_dtor(&missing);
            return;
        }

        hint->missing = missing;
        hint->unsatisfiable = true;
        return;
    }

    if (!ZEND_TYPE_HAS_NAME(type)) {
        return;
    }

    zend_string *name = ZEND_TYPE_NAME(type);
    zend_class_entry *ce = resolve_hint_class(name, scope);

    if (EG(exception) != NULL) {
        return;
    }

    /* A lonely class arm may share the hint with builtin arms, which the engine
     * folds into the type mask instead of building a type list */
    const bool builtin_arm = (ZEND_TYPE_PURE_MASK(type) & ~MAY_BE_NULL) != 0;

    if (ce != NULL) {
        if (instanceof_function(ce, AS_BaseModel_ce)) {
            hint->models = emalloc(sizeof(*hint->models));
            hint->models[0] = ce;
            hint->model_count = 1;
            hint->model_from_union = builtin_arm;
        }
        return;
    }

    if (builtin_arm) {
        return;
    }

    array_init(&hint->missing);
    add_next_index_str(&hint->missing, zend_string_copy(name));
    hint->unsatisfiable = true;
}

/*
 * Reports the class names of a parameter whose type hint no non-null value can
 * satisfy, one message each.
 *
 * No value can satisfy such a hint, so the parameter fails like any other field
 * instead of reaching the callable and making the engine raise a TypeError that
 * points at library internals.
 */
static bool report_missing_class_error(const zend_function *function, uint32_t index, zend_string *field_name, zval *class_names, const char *raw_name, const char *callable_name)
{
    zval errors;
    array_init(&errors);

    zval error_list;
    array_init(&error_list);

    /* A #[\SensitiveParameter] parameter is reported positionally: the named
     * message would disclose the parameter name in the error. */
    const bool named = raw_name != NULL && !parameter_is_sensitive(function, index);

    zval *class_name;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(class_names), class_name)
    {
        if (named) {
            add_next_index_str(&error_list, zend_strpprintf(0, "The type hint class %s of parameter $%s of %s() does not exist.", Z_STRVAL_P(class_name), raw_name, callable_name));
        } else {
            add_next_index_str(&error_list, zend_strpprintf(0, "The type hint class %s of parameter %u of %s() does not exist.", Z_STRVAL_P(class_name), (unsigned)(index + 1), callable_name));
        }
    }
    ZEND_HASH_FOREACH_END();

    zval *first = zend_hash_index_find(Z_ARRVAL_P(class_names), 0);
    zend_string *key = field_name != NULL ? field_name : (first != NULL ? Z_STR_P(first) : NULL);

    if (key != NULL) {
        zend_hash_update(Z_ARRVAL(errors), key, &error_list);
    } else {
        zval_ptr_dtor(&error_list);
    }

    as_throw_validation_exception(&errors);
    zval_ptr_dtor(&errors);

    return false;
}

/*
 * Reports a declared parameter that was given no value: a field error under the
 * parameter's field name, like every other failure of that parameter. A
 * #[\SensitiveParameter] has no field name that does not disclose it, so it
 * keeps the positionally worded CallException.
 */
static bool report_missing_argument_error(const zend_function *function, uint32_t index, zend_string *field_name, const char *raw_name, size_t raw_name_len, const char *callable_name)
{
    if (raw_name == NULL || parameter_is_sensitive(function, index)) {
        zend_throw_exception_ex(class_AS_Exceptions_CallException, 0, "No value provided for parameter %u of %s().", (unsigned)(index + 1), callable_name);
        return false;
    }

    /* An internal function keeps its parameter names as char*, not
     * zend_string: the field key only materializes on this error path. */
    zend_string *key = field_name != NULL ? field_name : zend_string_init(raw_name, raw_name_len, 0);

    zval errors;
    array_init(&errors);
    as_add_required_field_error(key, &errors);

    if (key != field_name) {
        zend_string_release(key);
    }

    if (UNEXPECTED(EG(exception) == NULL)) {
        as_throw_validation_exception(&errors);
    }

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
 * Fetches $id from the container, handing it the ReflectionParameter of the
 * parameter being filled. A definition the container does not hold is a
 * caught NotFoundException, so the caller keeps its default / field-error
 * path; any other container exception propagates as-is. Returns false without
 * touching the dependency when the lookup found nothing.
 */
static bool fetch_container_dependency(as_dependencies *dependencies, zval *id, uint32_t parameter_index, as_dependency *dependency)
{
    zval reflection;
    if (!as_reflection_parameter(dependencies->callable, parameter_index, &reflection)) {
        return false;
    }

    zval resolved;
    const as_container_result result = as_container_get(dependencies->source, id, &reflection, &resolved);

    zval_ptr_dtor(&reflection);

    if (result != AS_CONTAINER_FOUND) {
        return false;
    }

    ZVAL_COPY_VALUE(&dependency->value, &resolved);
    dependency->owned = true;
    return true;
}

/*
 * Fetches a dependency by parameter name, without touching the cursor. The
 * container is handed the declaration of the parameter being filled.
 */
static bool fetch_dependency_by_name(as_dependencies *dependencies, zend_string *name, uint32_t parameter_index, as_dependency *dependency)
{
    if (dependencies->source == NULL || name == NULL) {
        return false;
    }

    if (as_dependency_fetch(dependencies->source, name, dependencies->callable, parameter_index, &dependency->value) != AS_CONTAINER_FOUND) {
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
 * A container exposes its positional entries through integer ids, so it
 * behaves exactly like the equivalent array.
 */
static bool fetch_next_positional_dependency(as_dependencies *dependencies, uint32_t parameter_index, as_dependency *dependency)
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
    dependencies->positional_cursor = cursor + 1;

    return fetch_container_dependency(dependencies, &offset, parameter_index, dependency);
}

/*
 * The value the parameter takes from the dependencies: the memo of a parameter
 * marked #[Depends(useCache: true)] answers first, keyed by the id it resolves, so
 * a second injection of that id reuses the value. Every build is filed, so a
 * cached point reuses what an earlier point of the field produced. Returns
 * false when the dependencies hold no definition for the parameter; a factory
 * that failed leaves an exception pending.
 */
static bool resolve_dependency(as_dependencies *dependencies, const zend_function *function, uint32_t index, zend_string *field_name, zval *out)
{
    const bool depends = as_parameter_depends(function, index);
    const bool caches = depends && field_name != NULL && as_parameter_caches(function, index);

    if (caches && as_depends_value_fetch(field_name, out)) {
        return true;
    }

    as_dependency dependency;
    bool found = false;

    if (field_name != NULL && fetch_dependency_by_name(dependencies, field_name, index, &dependency)) {
        found = true;
    } else if (fetch_next_positional_dependency(dependencies, index, &dependency)) {
        found = true;
    }

    if (!found) {
        return false;
    }

    if (depends) {
        const bool built = as_dependency_build(&dependency.value, dependencies->source, "parameter", field_name, out);

        as_dependency_release(&dependency);

        if (built && field_name != NULL) {
            as_depends_value_store(field_name, out);
        }

        return built;
    }

    if (dependency.owned) {
        ZVAL_COPY_VALUE(out, &dependency.value);
        ZVAL_UNDEF(&dependency.value);
    } else {
        ZVAL_COPY(out, &dependency.value);
    }

    as_dependency_release(&dependency);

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
 * Whether a model parameter took the argument. A payload may belong to another
 * arm of a union hint, which leaves the generic parameter path to place it.
 */
typedef enum {
    AS_MODEL_ARGUMENT_PUSHED,
    AS_MODEL_ARGUMENT_UNHANDLED,
    AS_MODEL_ARGUMENT_FAILED,
} as_model_argument_result;

/*
 * The raw data of a model parameter: the params entry named after its field,
 * the next positional params entry, or a dependency named after its field. A
 * source that is neither an array nor an instance of the model class is
 * reported as a type error on the parameter; a null source satisfies a
 * nullable hint and is passed through as it is.
 *
 * $union_arm marks a model that is one arm of a union hint: a payload that is
 * not an array may belong to another arm, so it is passed through untouched.
 * A missing payload is left to the generic parameter path either way when the
 * parameter declares a default, so the default fills it.
 *
 * $field_name is the name the parameter reads its payload from and the prefix
 * of the errors the hydration raises.
 *
 * The argument the parameter hands over, a built model included, still passes
 * the constraint attributes of $index in $function.
 */
static as_model_argument_result model_argument(
    as_params *params, as_dependencies *dependencies, zend_function *function, uint32_t index, zend_string *field_name, as_parameter_hint *hint, as_arguments *arguments, const char *raw_name, size_t raw_name_len,
    const as_model_configs_properties *configs
)
{
    const bool union_arm = hint->model_from_union;
    zend_class_entry *ce = hint->models[0];
    zval *raw = params_named(params, field_name);

    if (raw == NULL) {
        raw = params_next_positional(params);
    }

    zval dependency;
    ZVAL_UNDEF(&dependency);
    bool has_dependency = false;

    if (raw == NULL && field_name != NULL) {
        if (resolve_dependency(dependencies, function, index, field_name, &dependency)) {
            has_dependency = true;
            raw = &dependency;
        } else if (UNEXPECTED(EG(exception) != NULL)) {
            return AS_MODEL_ARGUMENT_FAILED;
        }
    }

    /* The payload always wins: the attribute resolves only when the payload
     * omits the key. */
    if (parameter_has_dependency(function, index) && (raw == NULL || has_dependency)) {
        zval provided;
        ZVAL_UNDEF(&provided);
        bool dependency_provided = false;

        if (!validate_dependency_parameter(function, index, field_name, &provided, configs, false, &dependency_provided)) {
            if (Z_TYPE(provided) != IS_UNDEF) {
                zval_ptr_dtor(&provided);
            }
            if (has_dependency) {
                zval_ptr_dtor(&dependency);
            }
            return AS_MODEL_ARGUMENT_FAILED;
        }

        if (dependency_provided) {
            arguments_push(arguments, &provided, raw_name, raw_name_len);
            zval_ptr_dtor(&provided);
            if (has_dependency) {
                zval_ptr_dtor(&dependency);
            }
            return AS_MODEL_ARGUMENT_PUSHED;
        }
    }

    if (raw == NULL && (union_arm || index >= function->common.required_num_args)) {
        // A declared default fills the parameter, and a union arm leaves the
        // missing payload to the generic parameter path
        return AS_MODEL_ARGUMENT_UNHANDLED;
    }

    if (raw != NULL && Z_TYPE_P(raw) == IS_OBJECT && instanceof_function(Z_OBJCE_P(raw), ce)) {
        // An already built model is passed through as it is
        zval passed;

        if (!validate_borrowed_parameter(function, index, field_name, raw, configs, &passed, !has_dependency)) {
            if (has_dependency) {
                zval_ptr_dtor(&dependency);
            }
            return AS_MODEL_ARGUMENT_FAILED;
        }

        arguments_push(arguments, &passed, raw_name, raw_name_len);
        zval_ptr_dtor(&passed);

        if (has_dependency) {
            zval_ptr_dtor(&dependency);
        }
        return AS_MODEL_ARGUMENT_PUSHED;
    }

    const bool nullable = ZEND_TYPE_ALLOW_NULL(function->common.arg_info[index].type);

    if (raw != NULL && Z_TYPE_P(raw) != IS_ARRAY && (union_arm || (nullable && Z_TYPE_P(raw) == IS_NULL))) {
        // Another arm of the hint may accept the payload: an arm of the union,
        // or the null arm of a nullable hint
        zval passed;

        if (!validate_borrowed_parameter(function, index, field_name, raw, configs, &passed, !has_dependency)) {
            if (has_dependency) {
                zval_ptr_dtor(&dependency);
            }
            return AS_MODEL_ARGUMENT_FAILED;
        }

        arguments_push(arguments, &passed, raw_name, raw_name_len);
        zval_ptr_dtor(&passed);

        if (has_dependency) {
            zval_ptr_dtor(&dependency);
        }
        return AS_MODEL_ARGUMENT_PUSHED;
    }

    if (raw == NULL || Z_TYPE_P(raw) != IS_ARRAY) {
        // A required model parameter with no usable payload reports its own
        // type error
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
        return AS_MODEL_ARGUMENT_FAILED;
    }

    const bool try_each_model = union_arm && hint->model_count > 1;
    if (try_each_model && !order_union_model_arms(function, index, hint)) {
        if (has_dependency) {
            zval_ptr_dtor(&dependency);
        }
        return AS_MODEL_ARGUMENT_FAILED;
    }

    as_model_argument_result result = AS_MODEL_ARGUMENT_FAILED;
    zval validation_error;
    ZVAL_UNDEF(&validation_error);

    for (uint32_t i = 0; i < hint->model_count; i++) {
        ce = hint->models[i];
        zval model;
        object_init_ex(&model, ce);
        if (UNEXPECTED(EG(exception) != NULL)) {
            zval_ptr_dtor(&model);
            break;
        }

        zval raw_copy;
        ZVAL_UNDEF(&raw_copy);
        zval *attempt_raw = raw;
        if (try_each_model) {
            ZVAL_COPY(&raw_copy, raw);
            attempt_raw = &raw_copy;
        }

        const zend_result hydrated = as_hydrate_model(attempt_raw, &model, field_name);
        if (Z_TYPE(raw_copy) != IS_UNDEF) {
            zval_ptr_dtor(&raw_copy);
        }

        if (hydrated == FAILURE) {
            zval_ptr_dtor(&model);
            if (capture_union_validation_error(hint, &validation_error)) {
                continue;
            }
            break;
        }

        if (!validate_parameter(function, index, field_name, &model, configs, !has_dependency)) {
            zval_ptr_dtor(&model);
            if (capture_union_validation_error(hint, &validation_error)) {
                continue;
            }
            break;
        }

        arguments_push(arguments, &model, raw_name, raw_name_len);
        zval_ptr_dtor(&model);
        result = AS_MODEL_ARGUMENT_PUSHED;
        break;
    }

    if (has_dependency) {
        zval_ptr_dtor(&dependency);
    }

    if (result == AS_MODEL_ARGUMENT_PUSHED || EG(exception) != NULL) {
        if (Z_TYPE(validation_error) != IS_UNDEF) {
            zval_ptr_dtor(&validation_error);
        }
    } else if (Z_TYPE(validation_error) != IS_UNDEF) {
        zend_throw_exception_object(&validation_error);
    }

    return result;
}

/*
 * Builds the argument list for the target function.
 *
 * A BaseModel parameter is hydrated from its raw data through the regular
 * validate() flow (ModelConfigs, hooks, ValidationException on invalid
 * data). Every other parameter takes the params entry named after it, the
 * next positional params entry, a dependency named after it, or the next
 * positional dependency, in that order. A parameter with an #[Alias] reads the
 * entry named by the alias instead, one covered by the aliasGenerator of the
 * callable the entry named by the generated key, and either reports its errors
 * under that name. A skipped optional parameter falls back to its declared
 * default, and the arguments after it are passed by name. Leftover positional
 * entries feed a variadic target.
 *
 * A hint no non-null value can satisfy is reported before the callable runs,
 * under the parameter's field name, for every hint shape: a plain class, a
 * union, an intersection or a DNF group. A nullable hint is reported only once
 * it is given a non-null value.
 *
 * The value of a parameter follows the #[CallConfigs] of the callable the way a
 * model property follows the ModelConfigs of its class: the string normalizations
 * and the aliasGenerator apply, strict, the default, requires the exact type,
 * and loose coerces a scalar the way validate() coerces a loose-mode property.
 * A scalar mismatch reports under the parameter's field name.
 *
 * The constraint attributes of a parameter run against the value it takes,
 * the hydrated model of a model parameter included, each one reporting under
 * the parameter's field name.
 */
static bool build_call_arguments(zend_function *function, zval *params_source, as_dependencies *dependencies, as_arguments *arguments, const as_model_configs_properties *configs)
{
    const bool user_arg_info = target_has_user_arg_info(function);
    const char *callable_name = function->common.function_name != NULL ? ZSTR_VAL(function->common.function_name) : "the callable";
    as_params params = {.source = params_source, .positional_cursor = 0};
    bool result = true;

    /* The #[Alias] values read for the parameters: the field names below point
     * into them, so they live until the argument list is built */
    zval aliases;
    ZVAL_UNDEF(&aliases);

    /* The class arms of the parameter being processed; released before the
     * next parameter, and after the loop for the last one */
    as_parameter_hint hint;
    bool hint_active = false;

    /* A variadic parameter sits right after the declared ones, which num_args
     * excludes it from: it never enters the loop, and its field name also
     * reports for the leftover entries passed after it. */
    const bool variadic = (function->common.fn_flags & ZEND_ACC_VARIADIC) != 0;
    const uint32_t variadic_index = function->common.num_args;
    zend_string *variadic_field_name = NULL;

    if (variadic && user_arg_info) {
        variadic_field_name = parameter_field_name(function, variadic_index, function->common.arg_info[variadic_index].name, configs->alias_generator, &aliases);
        if (UNEXPECTED(variadic_field_name == NULL)) {
            if (Z_TYPE(aliases) != IS_UNDEF) {
                zval_ptr_dtor(&aliases);
            }
            return false;
        }
    }

    for (uint32_t i = 0; i < function->common.num_args; i++) {
        if (hint_active) {
            hint_release(&hint);
            hint_active = false;
        }
        hint_init(&hint);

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
            field_name = parameter_field_name(function, i, name, configs->alias_generator, &aliases);
            if (UNEXPECTED(field_name == NULL)) {
                result = false;
                break;
            }

            resolve_parameter_hint(&function->common.arg_info[i], function->common.scope, &hint);
            hint_active = true;

            if (UNEXPECTED(EG(exception) != NULL)) {
                result = false;
                break;
            }

            if (hint.unsatisfiable && !hint.nullable) {
                result = report_missing_class_error(function, i, field_name, &hint.missing, raw_name, callable_name);
                break;
            }

            if (hint.model_count > 0) {
                const as_model_argument_result model_result = model_argument(&params, dependencies, function, i, field_name, &hint, arguments, raw_name, raw_name_len, configs);
                if (model_result == AS_MODEL_ARGUMENT_FAILED) {
                    result = false;
                    break;
                }
                if (model_result == AS_MODEL_ARGUMENT_PUSHED) {
                    continue;
                }
            }
        }

        zval *value = params_named(&params, field_name);

        if (value == NULL) {
            value = params_next_positional(&params);
        }

        if (value != NULL) {
            if (hint.unsatisfiable && Z_TYPE_P(value) != IS_NULL) {
                result = report_missing_class_error(function, i, field_name, &hint.missing, raw_name, callable_name);
                break;
            }

            zval candidate;

            if (!validate_borrowed_parameter(function, i, field_name, value, configs, &candidate, true)) {
                result = false;
                break;
            }

            arguments_push(arguments, &candidate, raw_name, raw_name_len);
            zval_ptr_dtor(&candidate);
            continue;
        }

        zval resolved;

        if (resolve_dependency(dependencies, function, i, field_name, &resolved)) {
            if (hint.unsatisfiable && Z_TYPE(resolved) != IS_NULL) {
                zval_ptr_dtor(&resolved);
                result = report_missing_class_error(function, i, field_name, &hint.missing, raw_name, callable_name);
                break;
            }

            if (!validate_parameter(function, i, field_name, &resolved, configs, false)) {
                zval_ptr_dtor(&resolved);
                result = false;
                break;
            }

            arguments_push(arguments, &resolved, raw_name, raw_name_len);
            zval_ptr_dtor(&resolved);
            continue;
        }

        if (UNEXPECTED(EG(exception) != NULL)) {
            result = false;
            break;
        }

        if (parameter_has_dependency(function, i)) {
            zval provided;
            ZVAL_UNDEF(&provided);
            bool dependency_provided = false;

            if (!validate_dependency_parameter(function, i, field_name, &provided, configs, false, &dependency_provided)) {
                if (Z_TYPE(provided) != IS_UNDEF) {
                    zval_ptr_dtor(&provided);
                }
                result = false;
                break;
            }

            if (dependency_provided) {
                if (hint.unsatisfiable && Z_TYPE(provided) != IS_NULL) {
                    zval_ptr_dtor(&provided);
                    result = report_missing_class_error(function, i, field_name, &hint.missing, raw_name, callable_name);
                    break;
                }

                arguments_push(arguments, &provided, raw_name, raw_name_len);
                zval_ptr_dtor(&provided);
                continue;
            }
        }

        // A declared default fills the parameter, and the gap widens
        if (i >= function->common.required_num_args) {
            arguments->gap = true;
            continue;
        }

        result = report_missing_argument_error(function, i, field_name, raw_name, raw_name_len, callable_name);
        break;
    }

    // Variadic targets receive the leftover positional entries
    if (result && variadic && !arguments->gap) {
        zval *leftover;
        while (result && (leftover = params_next_positional(&params)) != NULL) {
            zval candidate;

            if (!validate_borrowed_parameter(function, variadic_index, variadic_field_name, leftover, configs, &candidate, true)) {
                result = false;
                break;
            }

            arguments_push_positional(arguments, &candidate);
            zval_ptr_dtor(&candidate);
        }

        const bool variadic_depends = as_parameter_depends(function, variadic_index);

        as_dependency dependency;
        while (result && fetch_next_positional_dependency(dependencies, variadic_index, &dependency)) {
            zval resolved;

            if (variadic_depends) {
                const bool built = as_dependency_build(&dependency.value, dependencies->source, "parameter", variadic_field_name, &resolved);
                as_dependency_release(&dependency);

                if (!built) {
                    result = false;
                    break;
                }
            } else if (dependency.owned) {
                ZVAL_COPY_VALUE(&resolved, &dependency.value);
                ZVAL_UNDEF(&dependency.value);
                as_dependency_release(&dependency);
            } else {
                ZVAL_COPY(&resolved, &dependency.value);
                as_dependency_release(&dependency);
            }

            if (!validate_parameter(function, variadic_index, variadic_field_name, &resolved, configs, false)) {
                zval_ptr_dtor(&resolved);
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

    if (hint_active) {
        hint_release(&hint);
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
 * dependencies array or Container. Returns the callable's
 * return value.
 */
static void as_call_with_arguments(INTERNAL_FUNCTION_PARAMETERS, zval *function, zval *params, zval *dependencies, bool run_strict);

/* Function implementation for call */
ZEND_FUNCTION(call)
{
    zval *function;
    zval *params;
    zval *dependencies = NULL;
    zend_long max_depth = AS_MAX_VALIDATION_DEPTH;
    bool strict = false;
    bool strict_is_null = true;

    ZEND_PARSE_PARAMETERS_START(2, 5)
    Z_PARAM_ZVAL(function)
    Z_PARAM_ARRAY(params)
    Z_PARAM_OPTIONAL
    Z_PARAM_ZVAL(dependencies)
    Z_PARAM_LONG(max_depth)
    Z_PARAM_BOOL_OR_NULL(strict, strict_is_null)
    ZEND_PARSE_PARAMETERS_END();

    if (max_depth < 1) {
        zend_argument_value_error(4, "must be greater than 0, " ZEND_LONG_FMT " given", max_depth);
        RETURN_THROWS();
    }

    // The mode of the run, resolved before it is entered: the $strict argument,
    // else the mode of the run that called this one, else the strict_types of
    // the file that called call() at the top. A #[CallConfigs(strict:)] or
    // #[ModelConfigs(strict:)] of the target still wins
    const bool *explicit_mode = strict_is_null ? NULL : &strict;
    as_run_strict_state previous_strict;
    const bool run_strict = as_apply_run_strict(explicit_mode, &previous_strict);

    uint32_t previous_limit = as_apply_validation_depth_limit(max_depth);
    zval *previous_dependencies = as_apply_dependencies(dependencies);
    as_call_with_arguments(INTERNAL_FUNCTION_PARAM_PASSTHRU, function, params, dependencies, run_strict);
    as_restore_dependencies(previous_dependencies);
    as_restore_validation_depth_limit(previous_limit);
    as_restore_run_strict(&previous_strict);
}

/* The $maxDepth limit is already applied: build the arguments, validate the
 * model ones and dispatch the call. */
static void as_call_with_arguments(INTERNAL_FUNCTION_PARAMETERS, zval *function, zval *params, zval *dependencies, bool run_strict)
{
    // The target is checked before any dependency work: a name that resolves to
    // no function or method reports the call itself, not a field of it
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

    as_dependencies dependencies_source = {
        .source = dependencies,
        .callable = function,
        .is_array = dependencies != NULL && Z_TYPE_P(dependencies) == IS_ARRAY,
        .positional_cursor = 0,
    };

    // Only a plain array or the library's own Container feeds the arguments:
    // the container is the single seam that receives the declaration behind
    // every parameter it resolves
    if (dependencies != NULL && !dependencies_source.is_array && (Z_TYPE_P(dependencies) != IS_OBJECT || !instanceof_function(Z_OBJCE_P(dependencies), AS_Container_ce))) {
        zend_argument_type_error(3, "must be of type array|Attributes\\Strictify\\Container, %s given", zend_zval_type_name(dependencies));
        RETURN_THROWS();
    }

    as_model_configs_properties configs;

    if (!as_get_call_configs(target, &configs)) {
        RETURN_THROWS();
    }

    // A #[CallConfigs(strict:)] the callable declares wins over the run, the
    // $strict argument included. Without one the run decides, and the configs
    // object the parameter constraints receive reports that mode
    if (!configs.strict_declared) {
        configs.strict = run_strict;
        configs.strict_declared = true;
    }

    // The positional buffer grows on demand: a variadic target can receive
    // more arguments than the callable declares
    as_arguments arguments = {
        .positional = NULL,
        .positional_count = 0,
        .positional_capacity = 0,
        .named = NULL,
        .gap = false,
    };

    if (!build_call_arguments(target, params, &dependencies_source, &arguments, &configs)) {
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
