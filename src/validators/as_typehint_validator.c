#include "php.h"
#include "zend_string.h"
#include "zend_type_info.h"
#include "zend_types.h"
#include "Zend/zend_API.h"
#include "Zend/zend_compile.h"
#include "Zend/zend_enum.h"
#include "Zend/zend_exceptions.h"
#include "../as_model_configs.h"
#include "../as_base_model.h"
#include "../as_exception.h"
#include "../fields/constraints/as_datetime.h"
#include "../helpers/as_error_messages.h"
#include <stdint.h>
#include "as_typehint_validator.h"
#include <math.h>
#include "../helpers/as_string.h"
#include "../helpers/as_wrappers.h"

zend_class_entry *datetime_ce;
zend_class_entry *datetime_interface_ce;

/*
 * Cached pieces of the string-to-DateTime coercion: the format string
 * and the resolved date_create_from_format live for the whole request,
 * so coercions make no per-call allocations and no callable resolution.
 */
static zend_string *as_datetime_format;
static zend_function *as_date_create_from_format_fn;

/**
 * Initializes necessary class entries.
 */
void as_init_typehint_validator()
{
    zend_string *datetime_str = zend_string_init("DateTime", sizeof("DateTime") - 1, 0);
    datetime_ce = zend_lookup_class_ex(datetime_str, NULL, ZEND_FETCH_CLASS_NO_AUTOLOAD);
    zend_string_release(datetime_str);

    zend_string *datetime_interface_str = zend_string_init("DateTimeInterface", sizeof("DateTimeInterface") - 1, 0);
    datetime_interface_ce = zend_lookup_class_ex(datetime_interface_str, NULL, ZEND_FETCH_CLASS_NO_AUTOLOAD);
    zend_string_release(datetime_interface_str);

    /* ext/date is part of every PHP build and declared as a dependency in
     * config.m4/config.w32, so these lookups cannot fail. */
    as_datetime_format = zend_string_init("X-m-d\\TH:i:sP", sizeof("X-m-d\\TH:i:sP") - 1, 0);

    zend_string *fn_name = zend_string_init("date_create_from_format", sizeof("date_create_from_format") - 1, 0);
    as_date_create_from_format_fn = zend_hash_find_ptr(EG(function_table), fn_name);
    zend_string_release(fn_name);
}

void as_shutdown_typehint_validator(void)
{
    if (as_datetime_format != NULL) {
        zend_string_release(as_datetime_format);
        as_datetime_format = NULL;
    }
}

static zend_class_entry *resolve_single_class_type(zend_string *name, zend_class_entry *self_ce);
static bool handle_intersection(as_field *field, as_property_info *prop_info, const zend_type *value_type);
static bool coerce_datetime(zval *value, zend_class_entry *target_ce, as_model_configs_properties *properties, as_compiled_field *cf);
static bool coerce_enum(zval *value, zend_class_entry *ce);
static bool is_datetime_class(zend_class_entry *ce);
static bool is_basemodel_class_type_hint(as_property_info *prop_info, const zend_type *property_type);
static bool validate_intersection_group(as_field *field, as_compiled_field *cf, as_property_info *prop_info, zval *errors);

/*
 * Resolves one name of a type hint. The lookup autoloads, like the engine
 * does when it checks a typed property: a hint naming an enum or a class
 * that no code has touched yet must still resolve, otherwise the arm is
 * skipped and a scalar that would coerce to a case is rejected.
 */
static zend_class_entry *resolve_single_class_type(zend_string *name, zend_class_entry *self_ce)
{
    if (zend_string_equals_literal_ci(name, "self")) {
        return self_ce;
    } else if (zend_string_equals_literal_ci(name, "parent")) {
        return self_ce->parent;
    } else {
        return zend_lookup_class_ex(name, NULL, ZEND_FETCH_CLASS_DEFAULT);
    }
}

zend_class_entry *as_get_ce_from_type(zend_property_info *info, const zend_type *type)
{
    ZEND_ASSERT(ZEND_TYPE_HAS_NAME(*type));
    zend_string *name = ZEND_TYPE_NAME(*type);
    if (ZSTR_HAS_CE_CACHE(name)) {
        zend_class_entry *ce = ZSTR_GET_CE_CACHE(name);
        if (!ce) {
            ce = zend_lookup_class_ex(name, NULL, ZEND_FETCH_CLASS_DEFAULT);
        }
        return ce;
    }
    return resolve_single_class_type(name, info->ce);
}

static bool handle_intersection(as_field *field, as_property_info *prop_info, const zend_type *value_type)
{
    const zend_type *intersection_type;
    ZEND_ASSERT(ZEND_TYPE_IS_INTERSECTION(*value_type));

    // Only objects can satisfy an intersection of classes; checking a
    // non-object value against a class entry would dereference garbage
    if (Z_TYPE_P(field->value) != IS_OBJECT) {
        return false;
    }

    ZEND_TYPE_LIST_FOREACH(ZEND_TYPE_LIST(*value_type), intersection_type)
    {
        ZEND_ASSERT(!ZEND_TYPE_HAS_LIST(*intersection_type));

        zend_class_entry *ce = as_get_ce_from_type(prop_info->property, intersection_type);
        if (!ce || !instanceof_function(Z_OBJCE_P(field->value), ce)) {
            return false;
        }
    }
    ZEND_TYPE_LIST_FOREACH_END();
    return true;
}

/**
 * Check if a class entry is DateTime or implements DateTimeInterface.
 */
static bool is_datetime_class(zend_class_entry *ce)
{
    if (!ce)
        return false;
    return (ce == datetime_ce || ce == datetime_interface_ce || instanceof_function(ce, datetime_interface_ce));
}

static bool coerce_datetime(zval *value, zend_class_entry *target_ce, as_model_configs_properties *properties, as_compiled_field *cf)
{
    ZEND_ASSERT(Z_TYPE_P(value) == IS_STRING);
    ZEND_ASSERT(as_datetime_format != NULL && as_date_create_from_format_fn != NULL);

    const zend_string *str = Z_STR_P(value);

    // A #[DateTime(format: ..., timezone: ...)] constraint on the field
    // overrides the default parse format and timezone for string ->
    // DateTime coercion, so the hydrated object is resolved in the
    // declared timezone (the format alone leaves the time of day at the
    // current time, which would roll the date on timezone conversion)
    zend_string *fmt = as_datetime_format;
    zval *tz = NULL;
    if (cf != NULL) {
        for (uint32_t c = 0; c < cf->constraints_count; c++) {
            zval *inst = &cf->constraints[c].instance;
            if (Z_TYPE_P(inst) == IS_OBJECT && instanceof_function(Z_OBJCE_P(inst), AS_Fields_Constraints_DateTime_ce)) {
                zval rv;
                zval *f = zend_read_property(Z_OBJCE_P(inst), Z_OBJ_P(inst), "format", sizeof("format") - 1, false, &rv);
                if (Z_TYPE_P(f) == IS_STRING) {
                    fmt = Z_STR_P(f);
                }
                zval rv_tz;
                zval *t = zend_read_property(AS_Fields_Constraints_DateTime_ce, Z_OBJ_P(inst), "timezone_obj", sizeof("timezone_obj") - 1, false, &rv_tz);
                if (Z_TYPE_P(t) == IS_OBJECT) {
                    tz = t;
                }
                break;
            }
        }
    }

    // The call frame copies and releases its own parameter references:
    // args[0] borrows the request-lifetime format string, args[1] owns
    // the single reference released after the call, args[2] borrows the
    // constraint's timezone object
    zval args[3];
    ZVAL_STR(&args[0], fmt);
    ZVAL_COPY(&args[1], value);
    if (tz != NULL) {
        ZVAL_COPY(&args[2], tz);
    } else {
        ZVAL_NULL(&args[2]);
    }

    zval datetime_obj;
    ZVAL_UNDEF(&datetime_obj);

    zend_call_known_function(as_date_create_from_format_fn, NULL, NULL, &datetime_obj, 3, args, NULL);

    zval_ptr_dtor(&args[1]);
    zval_ptr_dtor(&args[2]);

    if (Z_TYPE(datetime_obj) == IS_OBJECT && Z_OBJCE_P(&datetime_obj) == datetime_ce) {
        zval_ptr_dtor(value);
        // Move the single reference owned by the retval instead of
        // copying: ZVAL_COPY would leak one reference per coercion
        ZVAL_COPY_VALUE(value, &datetime_obj);
        return true;
    }

    if (Z_TYPE(datetime_obj) != IS_UNDEF) {
        zval_ptr_dtor(&datetime_obj);
    }

    return false;
}

/*
 * Resolves a value to an enum case: the backing value for backed enums
 * (string or int) and the case name for pure enums. Runs in both strict
 * and loose mode, like the string-to-DateTime coercion. Case objects are
 * owned by the class constants table, so the field value takes its own
 * reference.
 */
static bool coerce_enum(zval *value, zend_class_entry *ce)
{
    if (Z_TYPE_P(value) == IS_OBJECT) {
        return instanceof_function(Z_OBJCE_P(value), ce);
    }

    zend_object *case_obj = NULL;

    if (ce->enum_backing_type == IS_STRING && Z_TYPE_P(value) == IS_STRING) {
        if (zend_enum_get_case_by_value(&case_obj, ce, 0, Z_STR_P(value), true) == FAILURE) {
            return false;
        }
    } else if (ce->enum_backing_type == IS_LONG && Z_TYPE_P(value) == IS_LONG) {
        if (zend_enum_get_case_by_value(&case_obj, ce, Z_LVAL_P(value), NULL, true) == FAILURE) {
            return false;
        }
    } else if (ce->enum_backing_type == IS_UNDEF && Z_TYPE_P(value) == IS_STRING) {
        // Pure enum: match the case name in the constants table. Unlike
        // zend_enum_get_case(), this guards the miss instead of asserting.
        if (ce->type == ZEND_USER_CLASS && !(ce->ce_flags & ZEND_ACC_CONSTANTS_UPDATED)) {
            if (zend_update_class_constants(ce) == FAILURE) {
                return false;
            }
        }
        zend_class_constant *c = zend_hash_find_ptr(CE_CONSTANTS_TABLE(ce), Z_STR_P(value));
        if (c != NULL && (ZEND_CLASS_CONST_FLAGS(c) & ZEND_CLASS_CONST_IS_CASE) != 0) {
            if (Z_TYPE(c->value) == IS_CONSTANT_AST && zval_update_constant_ex(&c->value, ce) == FAILURE) {
                return false;
            }
            if (Z_TYPE(c->value) == IS_OBJECT) {
                case_obj = Z_OBJ(c->value);
            }
        }
    } else {
        return false;
    }

    if (case_obj == NULL) {
        return false;
    }

    zval_ptr_dtor(value);
    ZVAL_OBJ_COPY(value, case_obj);
    return true;
}

/*
 * Validates a value against a single class entry: accepts existing
 * instances, coerces strings for DateTime-like classes, resolves scalars
 * to enum cases and hydrates raw arrays into nested BaseModel instances.
 * Shared with the array type-hint validator, whose arms reuse the exact
 * class semantics.
 */
bool as_handle_class_by_ce(as_field *field, as_property_info *prop_info, zend_class_entry *ce, as_model_configs_properties *properties, zval *errors, as_compiled_field *cf)
{
    ZEND_ASSERT(ce != NULL);

    if (ce->ce_flags & ZEND_ACC_ENUM) {
        return coerce_enum(field->value, ce);
    }

    if (Z_TYPE_P(field->value) == IS_STRING && is_datetime_class(ce)) {
        return coerce_datetime(field->value, ce, properties, cf);
    }

    if (Z_TYPE_P(field->value) == IS_OBJECT) {
        return instanceof_function(Z_OBJCE_P(field->value), ce);
    }

    if (Z_TYPE_P(field->value) == IS_ARRAY) {
        if (ce == AS_BaseModel_ce || !instanceof_function(ce, AS_BaseModel_ce))
            return false;

        zval model_obj;
        object_init_ex(&model_obj, ce);

        // The field parent excludes the property's own name, so the
        // nested validation path composes the full dot path here
        zend_string *nested_path = as_string_dot_concat(field->parent, field->name);
        if (nested_path == NULL) {
            nested_path = zend_string_copy(field->name);
        }

        // A nested model always validates with its own class's ModelConfigs
        // (which may be inherited from a parent class); the enclosing
        // model's configs never propagate into it
        as_model_configs_properties nested_props;
        zval nested_configs_obj;
        as_get_model_configs(&nested_configs_obj, &model_obj, &nested_props, false);
        if (UNEXPECTED(EG(exception) != NULL)) {
            zval_ptr_dtor(&model_obj);
            zend_string_release(nested_path);
            return false;
        }

        bool result = as_compiled_validate_model(field->value, &model_obj, &nested_props, errors, nested_path);

        zend_string_release(nested_path);

        if (result) {
            zval_ptr_dtor(field->value);
            // Move the single reference owned by model_obj instead of
            // copying: ZVAL_COPY would leak one reference per hydration
            ZVAL_COPY_VALUE(field->value, &model_obj);
        } else {
            zval_ptr_dtor(&model_obj);
        }

        return result;
    }

    return false;
}

bool as_coerce_bool(as_field *field)
{
    zend_uchar type_code = Z_TYPE_P(field->value);

    switch (type_code) {
        case IS_LONG: {
            zend_long lval = Z_LVAL_P(field->value);
            if (lval == 0) {
                ZVAL_FALSE(field->value);
                return true;
            }

            if (lval == 1) {
                ZVAL_TRUE(field->value);
                return true;
            }

            break;
        }
        case IS_DOUBLE: {
            double dval = Z_DVAL_P(field->value);
            if (fabs(dval - 1.0) <= AS_EPSILON) {
                ZVAL_TRUE(field->value);
                return true;
            }

            if (fabs(dval - 0.0) <= AS_EPSILON) {
                ZVAL_FALSE(field->value);
                return true;
            }

            break;
        }
        case IS_STRING: {
            zend_string *s = Z_STR_P(field->value);
            size_t len = ZSTR_LEN(s);
            char *str = ZSTR_VAL(s);

            switch (len) {
                case 1: // '1', 't', 'y' vs '0', 'f', 'n'
                    if (str[0] == '1' || str[0] == 't' || str[0] == 'T' || str[0] == 'y' || str[0] == 'Y') {
                        ZVAL_TRUE(field->value);
                        return true;
                    }
                    if (str[0] == '0' || str[0] == 'f' || str[0] == 'F' || str[0] == 'n' || str[0] == 'N') {
                        ZVAL_FALSE(field->value);
                        return true;
                    }

                    break;
                case 2: // "on" vs "no"
                    if (zend_binary_strcasecmp(str, 2, "on", 2) == 0) {
                        ZVAL_TRUE(field->value);
                        return true;
                    }
                    if (zend_binary_strcasecmp(str, 2, "no", 2) == 0) {
                        ZVAL_FALSE(field->value);
                        return true;
                    }

                    break;

                case 3: // "yes" vs "off"
                    if (zend_binary_strcasecmp(str, 3, "yes", 3) == 0) {
                        ZVAL_TRUE(field->value);
                        return true;
                    }
                    if (zend_binary_strcasecmp(str, 3, "off", 3) == 0) {
                        ZVAL_FALSE(field->value);
                        return true;
                    }

                    break;

                case 4: // "true"
                    if (zend_binary_strcasecmp(str, 4, "true", 4) == 0) {
                        ZVAL_TRUE(field->value);
                        return true;
                    }

                    break;

                case 5: // "false"
                    if (zend_binary_strcasecmp(str, 5, "false", 5) == 0) {
                        ZVAL_FALSE(field->value);
                        return true;
                    }

                    break;
            }

            break;
        }
    }

    return false;
}

/*
 * Whether the scalar arms of one mask accept the value, coercing it in place
 * when the mode is loose. A string-only arm takes a boolean as the word and a
 * null as the empty string, where the engine would write "1"/"" or reject the
 * null. The other scalars coerce in the loose-mode int, float, string, bool
 * order: the engine takes the first three, and the boolean bit is kept out of
 * its mask so its truthiness never stands in for as_coerce_bool()'s spellings.
 *
 * A null is the caller's business: the mask is expected without MAY_BE_NULL.
 */
bool as_coerce_scalar_mask(as_field *field, uint32_t mask, bool strict)
{
    if (!strict && (mask & MAY_BE_STRING) != 0 && (mask & (MAY_BE_LONG | MAY_BE_DOUBLE | MAY_BE_BOOL)) == 0 && as_string_arm_rewrite(field->value)) {
        return true;
    }

    const uint32_t scalar_mask = mask & ~(uint32_t)MAY_BE_BOOL;

    if (scalar_mask != 0 && zend_verify_scalar_type_hint(scalar_mask, field->value, strict, 0)) {
        return true;
    }

    return !strict && (mask & MAY_BE_BOOL) != 0 && as_coerce_bool(field);
}

static bool is_basemodel_class_type_hint(as_property_info *prop_info, const zend_type *property_type)
{
    uint32_t pure_mask = ZEND_TYPE_PURE_MASK(*property_type);
    bool is_single_class = !ZEND_TYPE_HAS_LIST(*property_type) && ZEND_TYPE_HAS_NAME(*property_type) && (pure_mask & (pure_mask - 1)) == 0;
    if (!is_single_class)
        return false;

    zend_class_entry *model_ce = as_get_ce_from_type(prop_info->property, property_type);
    return model_ce && instanceof_function(model_ce, AS_BaseModel_ce);
}

/*
 * A pure intersection hint (A&B) requires every class arm to match;
 * the containment fast path and the any-arm union walk do not apply.
 */
static bool validate_intersection_group(as_field *field, as_compiled_field *cf, as_property_info *prop_info, zval *errors)
{
    bool valid = Z_TYPE_P(field->value) == IS_OBJECT;

    for (uint32_t i = 0; valid && i < cf->arms_count; i++) {
        as_compiled_arm *arm = &cf->arms[i];
        ZEND_ASSERT(arm->kind == AS_ARM_CLASS);

        zend_class_entry *ce = arm->ce != NULL ? arm->ce : as_get_ce_from_type(prop_info->property, arm->origin);
        if (ce != NULL) {
            arm->ce = ce;
        }
        valid = ce != NULL && instanceof_function(Z_OBJCE_P(field->value), ce);
    }

    if (!valid) {
        as_add_field_error_with_prefix(AS_ERROR_TYPE, field, prop_info, errors);
    }

    return valid;
}

/**
 * Validates that a value matches the property's compiled type arms.
 *
 * The compiled plan flattens the zend_type once per property; this
 * dispatcher replays the interpreter's semantics arm by arm: the
 * native-hint containment fast path, then intersection, class and
 * basic arms in declaration order.
 *
 * @param field         The field related structure
 * @param cf            The compiled field slot
 * @param prop_info     Property type information (error rendering)
 * @param properties    Model configuration properties (for recursive validation)
 * @param errors        Error collection array
 * @return              true if validation succeeds, false otherwise
 */
/* Reports a Sequence/Dict-declared field whose value is not an array */
static void as_add_array_expected_error(as_field *field, as_property_info *prop_info, zval *errors)
{
    zend_string *expected = zend_string_init("array", sizeof("array") - 1, 0);
    as_add_field_error_with_expected(AS_ERROR_TYPE, field, prop_info, errors, expected);
    zend_string_release(expected);
}

bool as_validate_compiled_type_hint(as_field *field, as_compiled_field *cf, as_property_info *prop_info, as_model_configs_properties *properties, zval *errors)
{
    ZEND_ASSERT(field->value != NULL);

    if (cf->untyped) {
        // No native hint to check, but the array type-hint attributes
        // still apply when the value is an array
        if (Z_TYPE_P(field->value) == IS_ARRAY) {
            return as_validate_array_typehint_cached(field, cf, prop_info, properties, errors);
        }
        if (cf->has_array_attr) {
            // Sequence/Dict on an untyped property: a non-array value
            // cannot satisfy them
            as_add_array_expected_error(field, prop_info, errors);
            return false;
        }
        return true;
    }

    if (cf->is_intersection_group) {
        return validate_intersection_group(field, cf, prop_info, errors);
    }

    if (cf->contains_code & (1u << Z_TYPE_P(field->value))) {
        if (Z_TYPE_P(field->value) == IS_ARRAY) {
            // The native hint accepted the array: enforce the array
            // type-hint attributes (Sequence, Intersection, Dict), when
            // the property declares any
            return as_validate_array_typehint_cached(field, cf, prop_info, properties, errors);
        }

        if (cf->has_array_attr && ZEND_TYPE_PURE_MASK(prop_info->property->type) == MAY_BE_ANY) {
            // mixed with #[Sequence(...)] and a non-array value: the
            // hint accepts anything, so the attribute would silently
            // never apply — report it instead. Typed hints that also
            // accept the value's type (e.g. ?array with null) pass.
            as_add_array_expected_error(field, prop_info, errors);
            return false;
        }

        return true;
    }

    for (uint32_t i = 0; i < cf->arms_count; i++) {
        as_compiled_arm *arm = &cf->arms[i];

        if (arm->kind == AS_ARM_INTERSECTION) {
            if (handle_intersection(field, prop_info, arm->origin))
                return true;
            continue;
        }

        if (arm->kind == AS_ARM_CLASS) {
            zend_class_entry *ce = arm->ce != NULL ? arm->ce : as_get_ce_from_type(prop_info->property, arm->origin);
            if (ce != NULL) {
                // Memoize the late resolution: identical to what the
                // ce cache would return on every retry
                arm->ce = ce;
                if (as_handle_class_by_ce(field, prop_info, ce, properties, errors, cf))
                    return true;
            }
            continue;
        }

        if (as_coerce_scalar_mask(field, arm->mask, properties->strict))
            return true;
    }

    if (!is_basemodel_class_type_hint(prop_info, &prop_info->property->type)) {
        as_add_field_error_with_prefix(AS_ERROR_TYPE, field, prop_info, errors);
    }

    return false;
}
