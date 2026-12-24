#include "as_array_typehint_validator.h"
#include "../as_exception.h"
#include "../as_globals.h"
#include "../as_base_model.h"
#include "../as_type.h"
#include "../fields/as_dict.h"
#include "../fields/as_intersection.h"
#include "../fields/as_sequence.h"
#include "../fields/as_union.h"
#include "../helpers/as_error_messages.h"
#include "../helpers/as_string.h"
#include "../helpers/as_type_names.h"
#include "../helpers/as_wrappers.h"
#include "as_typehint_validator.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_enum.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_smart_str.h"
#include "zend_type_info.h"
#include <stdint.h>
#include <string.h>

/*
 * Resolved form of an attribute arm. Specs are built once per validation
 * call: class arms are resolved eagerly (an unresolvable class is a spec
 * error and must throw regardless of the validated data) and freed with
 * free_spec() afterwards.
 */
typedef struct as_arm as_arm;
typedef struct as_spec as_spec;

struct as_arm {
    uint32_t basic_mask;     // basic type bit, 0 when not a basic arm
    zend_class_entry *ce;    // resolved class arm, NULL otherwise
    zend_string *class_name; // class name as written, for error messages
    as_spec *nested;         // nested array spec, NULL otherwise
};

/*
 * #[Sequence(sorted: ...)]: the order the validated values are put in.
 */
typedef enum {
    AS_SEQUENCE_SORT_NONE = 0,
    AS_SEQUENCE_SORT_ASC,
    AS_SEQUENCE_SORT_DESC,
} as_sequence_sort;

struct as_spec {
    as_arm *arms;
    uint32_t arms_count;
    as_arm *key_arms; // Dict key arms, NULL for the list form
    uint32_t key_arms_count;
    bool is_intersection;
    // Sequence only: the list form has no key spec, but its keys must be
    // integers (a string key is a key type error)
    bool is_sequence;
    // Sequence only: keys must be the sequential integers 0, 1, 2, ...
    // (the default; #[Sequence(sequential: false)] opts out)
    bool require_sequential;
    // Sequence only: the order the validated values are put in (asc, desc or
    // none, the default)
    as_sequence_sort sort;
    // Sequence and Dict: elements must not repeat (uniqueValues: true)
    bool require_unique;
    // Whether validating an element can read its name (a key or element
    // error, a class-arm hydration or a nested array validation): pure
    // basic-type specs never build per-element path strings
    bool needs_element_names;
    // Whether keys must be checked per element at all: only Dict key specs
    // and the Sequence list form (integer keys) need it
    bool needs_key_check;
};

/*
 * Build context carried through the recursive spec construction: the
 * property being validated and the attribute the spec is built from
 * (recursion guard for class-name reference arms).
 */
typedef struct {
    as_property_info *prop_info;
    const zend_attribute *root_attribute;
} as_spec_context;

/*
 * Result of validating an element against a spec.
 *  AS_ELEMENT_VALID              element accepted (possibly coerced in place)
 *  AS_ELEMENT_INVALID            element rejected, error not yet reported
 *  AS_ELEMENT_INVALID_REPORTED   element rejected, a nested model or nested
 *                                array validation already reported the error
 */
typedef enum {
    AS_ELEMENT_VALID,
    AS_ELEMENT_INVALID,
    AS_ELEMENT_INVALID_REPORTED
} as_element_result;

/*
 * Type case values ARE the engine MAY_BE_* type masks (plus the private
 * dict bit), so an arm's basic mask needs no translation table: the case
 * value is the mask, with the dict bit folded into MAY_BE_ARRAY. The
 * shared as_type_names.h table names them for error messages.
 */

/*
 * Attributes that may be declared directly on an array property.
 * Union is deliberately absent: a Union on an array property is a usage
 * error (an InvalidBaseModelException at compile time for array-only hints,
 * at runtime otherwise) — element specs go inside Sequence(of: new Union(...)) or
 * Dict(of: ...). Union objects remain valid nested arms via
 * is_array_attribute_ce().
 */
enum {
    AS_ARRAY_ATTR_SEQUENCE = 0,
    AS_ARRAY_ATTR_INTERSECTION,
    AS_ARRAY_ATTR_DICT,
};

static const struct {
    const char *lcname;
    size_t length;
} array_attribute_names[] = {
    [AS_ARRAY_ATTR_SEQUENCE] = {"attributes\\strictify\\fields\\sequence", sizeof("attributes\\strictify\\fields\\sequence") - 1},
    [AS_ARRAY_ATTR_INTERSECTION] = {"attributes\\strictify\\fields\\intersection", sizeof("attributes\\strictify\\fields\\intersection") - 1},
    [AS_ARRAY_ATTR_DICT] = {"attributes\\strictify\\fields\\dict", sizeof("attributes\\strictify\\fields\\dict") - 1},
};

#define ARRAY_ATTRIBUTE_NAMES_SIZE (sizeof(array_attribute_names) / sizeof(array_attribute_names[0]))

/* =========================================================================
 * Attribute lookup
 * ========================================================================= */

static bool is_array_attribute_name(const zend_string *lcname);
static bool lcname_equals(const zend_string *lcname, const char *name, size_t length);
static const zend_attribute *find_array_attribute(HashTable *attributes);
static bool is_array_attribute_ce(const zend_class_entry *ce);
static zval *read_object_property(zval *object, const char *name, size_t length);
static zend_string *qualify_name_with_namespace(zend_string *name, zend_class_entry *self_ce);
static zend_class_entry *resolve_arm_class_name(zend_string *name, zend_class_entry *self_ce);
static void throw_arm_class_not_found(zend_string *name, as_property_info *prop_info);
static void free_spec(as_spec *spec);
static void free_arms(as_arm *arms, uint32_t arms_count);
static bool build_basic_arm(zend_long type_value, bool is_key, as_arm *arm);
static bool evaluate_attribute_argument(zval *value, const zend_attribute *attribute, uint32_t index, zend_class_entry *scope);
static bool build_nested_arm(zval *object, as_spec_context *ctx, as_arm *arm);
static bool build_reference_arm(zend_string *name, bool is_key, as_spec_context *ctx, as_arm *arm);
static bool build_arm(zval *arm_value, bool is_key, as_spec_context *ctx, as_arm *arm);
static bool build_arms_from_zval(zval *arms_value, bool is_key, as_spec_context *ctx, as_arm **arms_out, uint32_t *arms_count_out);
static bool build_key_arms(zval *key_value, as_spec_context *ctx, as_spec *spec);
static bool validate_intersection_arms(const as_spec *spec, as_property_info *prop_info);
static bool build_value_arms(zval *of_value, as_spec_context *ctx, as_spec *spec);
static as_spec *build_spec_from_object(zval *object, as_spec_context *ctx);
static bool find_dict_arguments(const zend_attribute *attribute, as_property_info *prop_info, uint32_t *key_index, uint32_t *of_index);
static as_spec *build_spec_from_attribute(const zend_attribute *attribute, as_spec_context *ctx);
static zend_string *arm_to_expected_string(const as_arm *arm);
static zend_string *arms_to_expected_string(const as_arm *arms, uint32_t arms_count, bool is_intersection);
static zend_string *spec_to_nested_string(const as_spec *spec);
static void coerce_scalar_element(uint32_t mask, zval *value);
static bool key_matches_arms(const zend_string *str_key, const as_spec *spec);
static as_element_result validate_value_against_arms(as_field *element_field, as_property_info *prop_info, const as_spec *spec, as_model_configs_properties *properties, zval *errors);
static zend_string *ensure_base_path(as_field *field, zend_string *base_path);
static void compute_needs_element_names(as_spec *spec);
static bool validate_array_elements(as_field *field, as_property_info *prop_info, const as_spec *spec, as_model_configs_properties *properties, zval *errors);
static void as_spec_cache_entry_dtor(zval *entry);

/* Matches an attribute lowercase name against one of the array attribute names */
static bool is_array_attribute_name(const zend_string *lcname)
{
    for (size_t i = 0; i < ARRAY_ATTRIBUTE_NAMES_SIZE; i++) {
        if (ZSTR_LEN(lcname) == array_attribute_names[i].length && memcmp(ZSTR_VAL(lcname), array_attribute_names[i].lcname, ZSTR_LEN(lcname)) == 0) {
            return true;
        }
    }

    return false;
}

/* Exact, length-aware comparison of a lowercase attribute name */
static bool lcname_equals(const zend_string *lcname, const char *name, size_t length)
{
    return ZSTR_LEN(lcname) == length && memcmp(ZSTR_VAL(lcname), name, length) == 0;
}

/*
 * Returns the first Sequence, Intersection or Dict attribute declared on
 * the property, in declaration order, or NULL when the property declares
 * none of them.
 *
 * Property attributes live in a packed HashTable keyed by insertion order
 * (declaration order); the attribute names are carried by each entry.
 */
static const zend_attribute *find_array_attribute(HashTable *attributes)
{
    zend_attribute *attribute;

    ZEND_HASH_PACKED_FOREACH_PTR(attributes, attribute)
    {
        if (attribute->offset == 0 && is_array_attribute_name(attribute->lcname)) {
            return attribute;
        }
    }
    ZEND_HASH_FOREACH_END();

    return NULL;
}

static bool is_array_attribute_ce(const zend_class_entry *ce)
{
    return ce == AS_Fields_Sequence_ce || ce == AS_Fields_Union_ce || ce == AS_Fields_Intersection_ce || ce == AS_Fields_Dict_ce;
}

static zval *read_object_property(zval *object, const char *name, size_t length)
{
    zval rv;
    zval *value = zend_read_property(Z_OBJCE_P(object), Z_OBJ_P(object), name, length, 1, &rv);
    ZVAL_DEREF(value);
    return value;
}

/* =========================================================================
 * Class name resolution (attribute arms)
 * ========================================================================= */

/*
 * Builds the declaring-class-namespace-qualified form of an unqualified
 * class name ("Address" in a class "Ns\User" -> "Ns\Address").
 *
 * Returns a newly allocated zend_string the caller must release, or NULL
 * for names that cannot be qualified: "self"/"parent", leading-backslash
 * names and names declared in a global class.
 */
static zend_string *qualify_name_with_namespace(zend_string *name, zend_class_entry *self_ce)
{
    const char *val = ZSTR_VAL(name);
    size_t len = ZSTR_LEN(name);

    if (len == 0 || self_ce == NULL || val[0] == '\\' || zend_string_equals_literal_ci(name, "self") || zend_string_equals_literal_ci(name, "parent")) {
        return NULL;
    }

    const char *class_name = ZSTR_VAL(self_ce->name);
    size_t class_name_len = ZSTR_LEN(self_ce->name);
    size_t namespace_len = 0;
    for (size_t i = class_name_len; i > 0; i--) {
        if (class_name[i - 1] == '\\') {
            namespace_len = i - 1;
            break;
        }
    }

    if (namespace_len == 0) {
        return NULL;
    }

    size_t qualified_len = namespace_len + 1 + len;
    zend_string *qualified = zend_string_alloc(qualified_len, 0);

    memcpy(ZSTR_VAL(qualified), class_name, namespace_len);
    ZSTR_VAL(qualified)[namespace_len] = '\\';
    memcpy(ZSTR_VAL(qualified) + namespace_len + 1, val, len);
    ZSTR_VAL(qualified)[qualified_len] = '\0';

    return qualified;
}

/*
 * Resolves a class name arm the way PHP resolves unqualified type hint
 * names: relative to the declaring class namespace first, then in the
 * global namespace. "self" and "parent" resolve against the declaring
 * class. Unlike compiled type hints, arm names are resolved at validation
 * time, so the lookups allow autoloading.
 *
 * Returns the class entry or NULL when the name cannot be resolved.
 */
static zend_class_entry *resolve_arm_class_name(zend_string *name, zend_class_entry *self_ce)
{
    const char *val = ZSTR_VAL(name);
    size_t len = ZSTR_LEN(name);

    if (len == 0 || self_ce == NULL) {
        return NULL;
    }

    if (zend_string_equals_literal_ci(name, "self")) {
        return self_ce;
    }

    if (zend_string_equals_literal_ci(name, "parent")) {
        return self_ce->parent;
    }

    if (val[0] == '\\') {
        // Fully qualified: strip the leading backslash
        zend_string *qualified = zend_string_init(val + 1, len - 1, 0);
        zend_class_entry *ce = zend_lookup_class_ex(qualified, NULL, ZEND_FETCH_CLASS_DEFAULT);
        zend_string_release(qualified);
        return ce;
    }

    // Unqualified: try the declaring class namespace first
    zend_string *qualified = qualify_name_with_namespace(name, self_ce);
    if (qualified != NULL) {
        zend_class_entry *ce = zend_lookup_class_ex(qualified, NULL, ZEND_FETCH_CLASS_DEFAULT);
        zend_string_release(qualified);
        if (ce != NULL) {
            return ce;
        }
    }

    return zend_lookup_class_ex(name, NULL, ZEND_FETCH_CLASS_DEFAULT);
}

/*
 * Throws a ValueError from a prebuilt message. The engine's throwing
 * helpers format with %s, which stops at a NUL byte: the name of an
 * anonymous class carries one, so a message naming it must be concatenated
 * and handed over as a zend_string instead.
 */
static void throw_value_error_message(zend_string *message)
{
    zval exception;

    object_init_ex(&exception, zend_ce_value_error);
    zend_update_property_stringl(zend_ce_value_error, Z_OBJ(exception), "message", sizeof("message") - 1, ZSTR_VAL(message), ZSTR_LEN(message));
    zend_throw_exception_object(&exception);
    zend_string_release(message);
}

/*
 * Throws the hard error for a class arm that cannot be resolved. The
 * message carries the property, the declaring class and every fully
 * qualified name the resolution attempted.
 */
static void throw_arm_class_not_found(zend_string *name, as_property_info *prop_info)
{
    zend_class_entry *declaring_ce = prop_info->property->ce;
    zend_string *qualified = qualify_name_with_namespace(name, declaring_ce);

    smart_str message = {0};

    smart_str_appends(&message, "Type \"");
    smart_str_append(&message, name);
    smart_str_appends(&message, "\" for property \"");
    smart_str_append(&message, prop_info->property->name);
    smart_str_appends(&message, "\" of class \"");
    smart_str_append(&message, declaring_ce->name);
    smart_str_appends(&message, "\" could not be found: looked for \"");

    if (qualified != NULL) {
        smart_str_append(&message, qualified);
        smart_str_appends(&message, "\" and \"");
        zend_string_release(qualified);
    }

    smart_str_append(&message, name);
    smart_str_appends(&message, "\".");
    throw_value_error_message(smart_str_extract(&message));
}

/* =========================================================================
 * Spec construction
 * ========================================================================= */

static void free_spec(as_spec *spec)
{
    if (spec == NULL) {
        return;
    }

    for (uint32_t i = 0; i < spec->arms_count; i++) {
        if (spec->arms[i].class_name != NULL) {
            zend_string_release(spec->arms[i].class_name);
        }
        free_spec(spec->arms[i].nested);
    }
    for (uint32_t i = 0; i < spec->key_arms_count; i++) {
        if (spec->key_arms[i].class_name != NULL) {
            zend_string_release(spec->key_arms[i].class_name);
        }
    }

    if (spec->arms != NULL) {
        efree(spec->arms);
    }
    if (spec->key_arms != NULL) {
        efree(spec->key_arms);
    }
    efree(spec);
}
static void free_arms(as_arm *arms, uint32_t arms_count)
{
    for (uint32_t i = 0; i < arms_count; i++) {
        if (arms[i].class_name != NULL) {
            zend_string_release(arms[i].class_name);
        }
        free_spec(arms[i].nested);
    }
    efree(arms);
}

/*
 * Builds a single basic arm from a Type case value, which may combine
 * several engine masks with the bitwise OR operator. The value is the
 * mask; the private dict bit folds into MAY_BE_ARRAY. Key-position masks
 * are restricted to the PHP-castable key types (integer, string, float,
 * boolean, null): the engine casts float and bool keys to int and null to
 * "", so those bits fold into the post-cast key kind.
 */
static bool build_basic_arm(zend_long type_value, bool is_key, as_arm *arm)
{
    if (type_value <= 0 || ((uint32_t)type_value & ~AS_TYPE_ALL_BITS) != 0) {
        zend_throw_exception_ex(zend_ce_value_error, 0, "Unsupported type value " ZEND_LONG_FMT " in an Attributes\\Strictify array type attribute.", type_value);
        return false;
    }

    uint32_t mask = (uint32_t)type_value;
    if ((mask & (uint32_t)AS_TYPE_DICT) != 0) {
        mask = (mask & ~(uint32_t)AS_TYPE_DICT) | MAY_BE_ARRAY;
    }

    if (is_key) {
        if ((mask & ~(MAY_BE_LONG | MAY_BE_STRING | MAY_BE_DOUBLE | MAY_BE_BOOL | MAY_BE_NULL)) != 0) {
            zend_throw_exception_ex(zend_ce_value_error, 0, "Dict key types must be integer, string, float, boolean or null, " ZEND_LONG_FMT " given.", type_value);
            return false;
        }
        /* PHP casts float and bool array keys to int: fold those bits into
         * MAY_BE_LONG so the arm matches the post-cast key */
        if ((mask & (MAY_BE_DOUBLE | MAY_BE_BOOL)) != 0) {
            mask = (mask | MAY_BE_LONG) & ~(MAY_BE_DOUBLE | MAY_BE_BOOL);
        }
    }

    arm->basic_mask = mask;
    return true;
}

/*
 * Evaluates one attribute argument into a freshly owned zval. The caller
 * releases the zval with zval_ptr_dtor().
 */
static bool evaluate_attribute_argument(zval *value, const zend_attribute *attribute, uint32_t index, zend_class_entry *scope)
{
    if (zend_get_attribute_value(value, (zend_attribute *)attribute, index, scope) != SUCCESS) {
        return false;
    }

    if (UNEXPECTED(EG(exception) != NULL)) {
        zval_ptr_dtor(value);
        ZVAL_UNDEF(value);
        return false;
    }

    return true;
}

/*
 * Builds a nested spec from an attribute object arm (arm position): the
 * element itself must be an array matching the nested spec. Attribute
 * objects reach arm position as evaluated attribute arguments (nested new
 * expressions), which the caller keeps alive until the spec is built.
 */
static bool build_nested_arm(zval *object, as_spec_context *ctx, as_arm *arm)
{
    if (!is_array_attribute_ce(Z_OBJCE_P(object))) {
        zend_throw_exception_ex(zend_ce_value_error, 0, "Unsupported type \"%s\" in an Attributes\\Strictify array type attribute.", ZSTR_VAL(Z_OBJCE_P(object)->name));
        return false;
    }

    arm->nested = build_spec_from_object(object, ctx);
    return arm->nested != NULL;
}

/*
 * Builds a nested spec from a class-name reference arm (Dict::class): the
 * name must match one of the array type attributes and the property must
 * declare it. Self-references are rejected.
 *
 * Returns false without an exception when the name is not one of the
 * array type attribute names (falling back to class resolution).
 */
static bool build_reference_arm(zend_string *name, bool is_key, as_spec_context *ctx, as_arm *arm)
{
    if (is_key) {
        return false;
    }

    for (size_t i = 0; i < ARRAY_ATTRIBUTE_NAMES_SIZE; i++) {
        if (ZSTR_LEN(name) != array_attribute_names[i].length || zend_binary_strcasecmp(ZSTR_VAL(name), ZSTR_LEN(name), array_attribute_names[i].lcname, array_attribute_names[i].length) != 0) {
            continue;
        }

        const zend_attribute *reference = zend_get_attribute_str(ctx->prop_info->property->attributes, array_attribute_names[i].lcname, array_attribute_names[i].length);
        if (reference == NULL) {
            zend_throw_exception_ex(
                zend_ce_value_error, 0, "Type \"%s\" for property \"%s\" of class \"%s\" references an attribute not declared on the property.", ZSTR_VAL(name), ZSTR_VAL(ctx->prop_info->property->name),
                ZSTR_VAL(ctx->prop_info->property->ce->name)
            );
            return false;
        }

        if (reference == ctx->root_attribute) {
            zend_throw_exception_ex(
                zend_ce_value_error, 0, "Type \"%s\" for property \"%s\" of class \"%s\" references itself.", ZSTR_VAL(name), ZSTR_VAL(ctx->prop_info->property->name), ZSTR_VAL(ctx->prop_info->property->ce->name)
            );
            return false;
        }

        arm->nested = build_spec_from_attribute(reference, ctx);
        return arm->nested != NULL;
    }

    return false;
}

/*
 * Builds one arm. In arm position (is_key false) attribute objects and
 * class-name references become nested array specs; in key position only
 * the PHP-castable key types (integer, string, float, boolean, null) are accepted.
 */
static bool build_arm(zval *arm_value, bool is_key, as_spec_context *ctx, as_arm *arm)
{
    memset(arm, 0, sizeof(as_arm));

    switch (Z_TYPE_P(arm_value)) {
        case IS_LONG:
            return build_basic_arm(Z_LVAL_P(arm_value), is_key, arm);

        case IS_OBJECT: {
            zend_class_entry *ce = Z_OBJCE_P(arm_value);

            if (ce == AS_Type_ce) {
                zval *case_value = zend_enum_fetch_case_value(Z_OBJ_P(arm_value));
                if (Z_TYPE_P(case_value) != IS_LONG) {
                    ZEND_ASSERT(false);
                    return false;
                }

                return build_basic_arm(Z_LVAL_P(case_value), is_key, arm);
            }

            if (is_key) {
                // Only the top-level key position flattens a Union
                // (build_key_arms); nested attribute objects cannot
                // describe a key type
                zend_throw_exception_ex(zend_ce_value_error, 0, "Dict key types must be integer, string, float, boolean or null.");
                return false;
            }

            return build_nested_arm(arm_value, ctx, arm);
        }

        case IS_STRING: {
            if (build_reference_arm(Z_STR_P(arm_value), is_key, ctx, arm)) {
                return true;
            }

            if (UNEXPECTED(EG(exception) != NULL)) {
                return false;
            }

            if (is_key) {
                zend_throw_exception_ex(zend_ce_value_error, 0, "Dict key types must be integer, string, float, boolean or null, \"%s\" given.", ZSTR_VAL(Z_STR_P(arm_value)));
                return false;
            }

            arm->class_name = zend_string_copy(Z_STR_P(arm_value));
            arm->ce = resolve_arm_class_name(arm->class_name, ctx->prop_info->property->ce);
            if (arm->ce == NULL) {
                throw_arm_class_not_found(arm->class_name, ctx->prop_info);
                zend_string_release(arm->class_name);
                arm->class_name = NULL;
                return false;
            }

            return true;
        }

        default:
            zend_throw_exception_ex(zend_ce_value_error, 0, "Unsupported type in an Attributes\\Strictify array type attribute.");
            return false;
    }
}

/*
 * Builds an arm list from a zval holding a single arm or an array of arms.
 * Arms in key position are restricted to the PHP-castable key types (integer, string, float, boolean, null) basic
 * types by build_arm().
 */
static bool build_arms_from_zval(zval *arms_value, bool is_key, as_spec_context *ctx, as_arm **arms_out, uint32_t *arms_count_out)
{
    bool is_list = Z_TYPE_P(arms_value) == IS_ARRAY;
    uint32_t count = is_list ? zend_hash_num_elements(Z_ARRVAL_P(arms_value)) : 1;

    as_arm *arms = emalloc((count > 0 ? count : 1) * sizeof(as_arm));
    uint32_t built = 0;
    bool result = true;

    if (is_list) {
        zval *arm_value;
        ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(arms_value), arm_value)
        {
            result = build_arm(arm_value, is_key, ctx, &arms[built]);
            if (!result) {
                break;
            }
            built++;
        }
        ZEND_HASH_FOREACH_END();
    } else {
        result = build_arm(arms_value, is_key, ctx, &arms[0]);
        built = result ? 1 : 0;
    }

    if (!result) {
        free_arms(arms, built);
        return false;
    }

    *arms_out = arms;
    *arms_count_out = built;
    return true;
}

/*
 * Builds the Dict key spec. Key arms come from the key zval (a single basic
 * type) or from a Union attribute object, whose arms are flattened into the
 * key list.
 */
static bool build_key_arms(zval *key_value, as_spec_context *ctx, as_spec *spec)
{
    if (Z_TYPE_P(key_value) == IS_OBJECT && Z_OBJCE_P(key_value) == AS_Fields_Union_ce) {
        key_value = read_object_property(key_value, "of", sizeof("of") - 1);
    }

    return build_arms_from_zval(key_value, true, ctx, &spec->key_arms, &spec->key_arms_count);
}

/*
 * Validates an intersection spec: only class arms, and at least two of them.
 * An intersection combines its members with "and", so a single member
 * constrains nothing its own type does not. The spec is built once per
 * property and cached, so this costs nothing per element.
 */
static bool validate_intersection_arms(const as_spec *spec, as_property_info *prop_info)
{
    for (uint32_t i = 0; i < spec->arms_count; i++) {
        if (spec->arms[i].ce == NULL) {
            zend_throw_exception_ex(zend_ce_value_error, 0, "Intersection types must be class names.");
            return false;
        }
    }

    if (spec->arms_count >= 2) {
        return true;
    }

    zend_string *declared = arms_to_expected_string(spec->arms, spec->arms_count, true);
    zend_throw_exception_ex(
        class_AS_Exceptions_InvalidBaseModelException, 0, "Attribute \"Attributes\\Strictify\\Fields\\Intersection\" on %s::$%s: at least two types are required, got (%s).", ZSTR_VAL(prop_info->property->ce->name),
        ZSTR_VAL(prop_info->property->name), ZSTR_VAL(declared)
    );
    zend_string_release(declared);

    return false;
}

/*
 * Builds an element type spec for the value positions of Dict and Sequence:
 * the zval may be a single arm, a Union object (its arms are flattened
 * into the list) or an Intersection object (the value must match every
 * class). Attribute objects stay nested array shapes.
 */
static bool build_value_arms(zval *of_value, as_spec_context *ctx, as_spec *spec)
{
    if (Z_TYPE_P(of_value) == IS_OBJECT) {
        if (Z_OBJCE_P(of_value) == AS_Fields_Union_ce) {
            of_value = read_object_property(of_value, "of", sizeof("of") - 1);
        } else if (Z_OBJCE_P(of_value) == AS_Fields_Intersection_ce) {
            spec->is_intersection = true;
            of_value = read_object_property(of_value, "of", sizeof("of") - 1);
        }
    }

    if (!build_arms_from_zval(of_value, false, ctx, &spec->arms, &spec->arms_count)) {
        return false;
    }

    return !spec->is_intersection || validate_intersection_arms(spec, ctx->prop_info);
}

/*
 * Reads a #[Sequence(sorted: ...)] value: 'asc'/'ASC' ascending,
 * 'desc'/'DESC' descending, null (or anything else) leaves the order alone.
 */
static as_sequence_sort sequence_sort_mode(zval *sorted)
{
    if (sorted == NULL || Z_TYPE_P(sorted) != IS_STRING) {
        return AS_SEQUENCE_SORT_NONE;
    }

    if (zend_string_equals_literal_ci(Z_STR_P(sorted), "asc")) {
        return AS_SEQUENCE_SORT_ASC;
    }

    if (zend_string_equals_literal_ci(Z_STR_P(sorted), "desc")) {
        return AS_SEQUENCE_SORT_DESC;
    }

    return AS_SEQUENCE_SORT_NONE;
}

/*
 * Reads the $uniqueValues flag of a #[Sequence]/#[Dict]: absent or falsy
 * keeps duplicate elements allowed.
 */
static bool unique_values_flag(zval *flag)
{
    return flag != NULL && zend_is_true(flag);
}

/*
 * Reads an optional boolean attribute argument by name, falling back to its
 * positional slot. Returns false when the argument cannot be evaluated (the
 * exception is already thrown).
 */
static bool read_optional_bool_arg(const zend_attribute *attribute, const char *name, uint32_t positional_index, zend_class_entry *scope, bool *target)
{
    const size_t name_length = strlen(name);

    for (uint32_t i = 0; i < attribute->argc; i++) {
        bool matches = attribute->args[i].name != NULL
                           ? (ZSTR_LEN(attribute->args[i].name) == name_length && zend_binary_strcasecmp(ZSTR_VAL(attribute->args[i].name), ZSTR_LEN(attribute->args[i].name), name, name_length) == 0)
                           : i == positional_index;
        if (!matches) {
            continue;
        }

        zval value;
        if (!evaluate_attribute_argument(&value, attribute, i, scope)) {
            return false;
        }
        *target = zend_is_true(&value);
        zval_ptr_dtor(&value);
        return true;
    }

    return true;
}

/*
 * Builds a spec from a materialized attribute object. Attribute objects
 * reach this function as evaluated attribute arguments (new expressions
 * nested inside an attribute).
 *
 *  - Sequence     one arm, from the `of` property
 *  - Union        arm list, from the `of` array
 *  - Intersection class-only arm list, elements must match every class
 *  - Dict         key arms from `key` and value arms from `of`
 */
static as_spec *build_spec_from_object(zval *object, as_spec_context *ctx)
{
    zend_class_entry *ce = Z_OBJCE_P(object);
    as_spec *spec = emalloc(sizeof(as_spec));
    memset(spec, 0, sizeof(as_spec));

    if (ce == AS_Fields_Dict_ce) {
        if (!build_key_arms(read_object_property(object, "key", sizeof("key") - 1), ctx, spec)) {
            efree(spec);
            return NULL;
        }

        if (!build_value_arms(read_object_property(object, "of", sizeof("of") - 1), ctx, spec)) {
            free_spec(spec);
            return NULL;
        }

        spec->require_unique = unique_values_flag(read_object_property(object, "uniqueValues", sizeof("uniqueValues") - 1));

        return spec;
    }

    if (ce == AS_Fields_Sequence_ce) {
        if (!build_value_arms(read_object_property(object, "of", sizeof("of") - 1), ctx, spec)) {
            free_spec(spec);
            return NULL;
        }

        spec->is_sequence = true;

        // sequential defaults to true unless explicitly set to false
        zval *sequential = read_object_property(object, "sequential", sizeof("sequential") - 1);
        spec->require_sequential = sequential == NULL || Z_TYPE_P(sequential) != IS_FALSE;

        spec->require_unique = unique_values_flag(read_object_property(object, "uniqueValues", sizeof("uniqueValues") - 1));
        spec->sort = sequence_sort_mode(read_object_property(object, "sorted", sizeof("sorted") - 1));

        return spec;
    }

    spec->is_intersection = (ce == AS_Fields_Intersection_ce);

    if (!build_arms_from_zval(read_object_property(object, "of", sizeof("of") - 1), false, ctx, &spec->arms, &spec->arms_count)) {
        efree(spec);
        return NULL;
    }

    if (spec->is_intersection && !validate_intersection_arms(spec, ctx->prop_info)) {
        free_spec(spec);
        return NULL;
    }

    return spec;
}

/*
 * Reads the two Dict arguments by name, falling back to positional order
 * (an unnamed first argument is `key`, an unnamed second is `of`).
 */
static bool find_dict_arguments(const zend_attribute *attribute, as_property_info *prop_info, uint32_t *key_index, uint32_t *of_index)
{
    *key_index = attribute->argc;
    *of_index = attribute->argc;

    for (uint32_t i = 0; i < attribute->argc; i++) {
        if (attribute->args[i].name == NULL) {
            if (*key_index == attribute->argc) {
                *key_index = i;
            } else if (*of_index == attribute->argc) {
                *of_index = i;
            }
            continue;
        }

        if (zend_string_equals_literal_ci(attribute->args[i].name, "key") && *key_index == attribute->argc) {
            *key_index = i;
        } else if (zend_string_equals_literal_ci(attribute->args[i].name, "of") && *of_index == attribute->argc) {
            *of_index = i;
        }
    }

    if (*key_index == attribute->argc || *of_index == attribute->argc) {
        zend_throw_exception_ex(
            zend_ce_value_error, 0, "Dict attribute for property \"%s\" of class \"%s\" must declare both key and of types.", ZSTR_VAL(prop_info->property->name), ZSTR_VAL(prop_info->property->ce->name)
        );
        return false;
    }

    return true;
}

/*
 * Builds a spec straight from an attribute declaration on the property.
 * Attribute arguments are evaluated on demand, so class name resolution
 * and unresolvable-name errors surface even for empty arrays.
 *
 *  - Sequence     one arm (the argument list is a one-arm list)
 *  - Union        one arm list, one arm per argument
 *  - Intersection one class-only arm list, one arm per argument
 *  - Dict         key and of arguments, by name or position
 */
static as_spec *build_spec_from_attribute(const zend_attribute *attribute, as_spec_context *ctx)
{
    as_property_info *prop_info = ctx->prop_info;
    zend_class_entry *scope = prop_info->property->ce;
    as_spec *spec = emalloc(sizeof(as_spec));
    memset(spec, 0, sizeof(as_spec));

    if (lcname_equals(attribute->lcname, array_attribute_names[AS_ARRAY_ATTR_DICT].lcname, array_attribute_names[AS_ARRAY_ATTR_DICT].length)) {
        uint32_t key_index, of_index;
        if (!find_dict_arguments(attribute, prop_info, &key_index, &of_index)) {
            efree(spec);
            return NULL;
        }

        zval key_value;
        if (!evaluate_attribute_argument(&key_value, attribute, key_index, scope)) {
            efree(spec);
            return NULL;
        }
        zval of_value;
        if (!evaluate_attribute_argument(&of_value, attribute, of_index, scope)) {
            zval_ptr_dtor(&key_value);
            efree(spec);
            return NULL;
        }

        bool result = build_key_arms(&key_value, ctx, spec);
        if (result) {
            result = build_value_arms(&of_value, ctx, spec);
        }

        zval_ptr_dtor(&key_value);
        zval_ptr_dtor(&of_value);

        if (!result) {
            free_spec(spec);
            return NULL;
        }

        if (!read_optional_bool_arg(attribute, "uniqueValues", 2, scope, &spec->require_unique)) {
            free_spec(spec);
            return NULL;
        }

        return spec;
    }

    spec->is_intersection = lcname_equals(attribute->lcname, array_attribute_names[AS_ARRAY_ATTR_INTERSECTION].lcname, array_attribute_names[AS_ARRAY_ATTR_INTERSECTION].length);

    if (attribute->argc == 0) {
        zend_throw_exception_ex(
            zend_ce_value_error, 0, "Attribute \"%s\" for property \"%s\" of class \"%s\" must declare at least one type.", ZSTR_VAL(attribute->lcname), ZSTR_VAL(prop_info->property->name),
            ZSTR_VAL(prop_info->property->ce->name)
        );
        efree(spec);
        return NULL;
    }

    // Sequence declares one element type: Union and Intersection arguments
    // flatten into the element type list, like the Dict `of` position
    if (lcname_equals(attribute->lcname, array_attribute_names[AS_ARRAY_ATTR_SEQUENCE].lcname, array_attribute_names[AS_ARRAY_ATTR_SEQUENCE].length)) {
        zval of_value;
        if (!evaluate_attribute_argument(&of_value, attribute, 0, scope)) {
            efree(spec);
            return NULL;
        }

        bool result = build_value_arms(&of_value, ctx, spec);
        zval_ptr_dtor(&of_value);

        if (!result) {
            free_spec(spec);
            return NULL;
        }

        spec->is_sequence = true;

        if (!read_optional_bool_arg(attribute, "uniqueValues", 1, scope, &spec->require_unique)) {
            free_spec(spec);
            return NULL;
        }

        // sequential defaults to true; it can be passed as a named argument
        // (sequential: false) or as the third positional argument
        spec->require_sequential = true;
        for (uint32_t i = 1; i < attribute->argc; i++) {
            bool is_sequential = attribute->args[i].name != NULL ? zend_string_equals_literal_ci(attribute->args[i].name, "sequential") : i == 2;
            if (!is_sequential) {
                continue;
            }

            zval sequential_value;
            if (!evaluate_attribute_argument(&sequential_value, attribute, i, scope)) {
                free_spec(spec);
                return NULL;
            }
            spec->require_sequential = zend_is_true(&sequential_value);
            zval_ptr_dtor(&sequential_value);
            break;
        }

        // sorted is optional too: named (sorted: 'asc') or the fourth
        // positional argument
        for (uint32_t i = 1; i < attribute->argc; i++) {
            bool is_sorted = attribute->args[i].name != NULL ? zend_string_equals_literal_ci(attribute->args[i].name, "sorted") : i == 3;
            if (!is_sorted) {
                continue;
            }

            zval sorted_value;
            if (!evaluate_attribute_argument(&sorted_value, attribute, i, scope)) {
                free_spec(spec);
                return NULL;
            }

            /* Attribute arguments bypass the Sequence constructor, so the
             * supported directions are enforced here: an unknown value would
             * otherwise be silently ignored and leave the array unsorted. */
            if (Z_TYPE(sorted_value) != IS_NULL && (Z_TYPE(sorted_value) != IS_STRING || (!zend_string_equals_literal_ci(Z_STR(sorted_value), "asc") && !zend_string_equals_literal_ci(Z_STR(sorted_value), "desc")))) {
                zend_throw_exception_ex(
                    zend_ce_value_error, 0, "Attribute \"%s\" for property \"%s\" of class \"%s\" must declare $sorted as \"asc\", \"ASC\", \"desc\", \"DESC\" or null, %s given.", ZSTR_VAL(attribute->lcname),
                    ZSTR_VAL(prop_info->property->name), ZSTR_VAL(prop_info->property->ce->name), Z_TYPE(sorted_value) == IS_STRING ? Z_STRVAL(sorted_value) : zend_zval_type_name(&sorted_value)
                );
                zval_ptr_dtor(&sorted_value);
                free_spec(spec);
                return NULL;
            }

            spec->sort = sequence_sort_mode(&sorted_value);
            zval_ptr_dtor(&sorted_value);
            break;
        }

        return spec;
    }

    as_arm *arms = emalloc(attribute->argc * sizeof(as_arm));
    uint32_t built = 0;
    bool result = true;

    for (uint32_t i = 0; i < attribute->argc && result; i++) {
        zval arm_value;
        if (!evaluate_attribute_argument(&arm_value, attribute, i, scope)) {
            result = false;
            break;
        }

        result = build_arm(&arm_value, false, ctx, &arms[built]);
        if (result) {
            built++;
        }
        zval_ptr_dtor(&arm_value);
    }

    if (!result) {
        free_arms(arms, built);
        efree(spec);
        return NULL;
    }

    spec->arms = arms;
    spec->arms_count = built;

    if (spec->is_intersection && !validate_intersection_arms(spec, prop_info)) {
        free_spec(spec);
        return NULL;
    }

    return spec;
}

/* =========================================================================
 * Expected type strings for error messages
 * ========================================================================= */

/*
 * Renders a single arm for an error message: basic types by name (a
 * combined bitmask renders as the union of its types), class arms by
 * their written name and nested array specs as "array<...>".
 */
static zend_string *arm_to_expected_string(const as_arm *arm)
{
    if (arm->nested != NULL) {
        return spec_to_nested_string(arm->nested);
    }

    if (arm->class_name != NULL) {
        return zend_string_copy(arm->class_name);
    }

    const as_type_name *basic = as_type_name_for(arm->basic_mask);
    if (basic != NULL) {
        return zend_string_init(basic->name, basic->length, 0);
    }

    // Bitmask arms carry several type bits: render the union of its types
    return as_type_mask_to_string(arm->basic_mask, true);
}

/*
 * Joins arm names with ", " and a trailing " or " (union semantics) or with
 * " and " (intersection semantics).
 */
static zend_string *arms_to_expected_string(const as_arm *arms, uint32_t arms_count, bool is_intersection)
{
    if (arms_count == 0) {
        return zend_string_init("mixed", sizeof("mixed") - 1, 0);
    }

    const char *last_separator = is_intersection ? " and " : " or ";
    size_t last_separator_len = is_intersection ? (sizeof(" and ") - 1) : (sizeof(" or ") - 1);

    zend_string *result = arm_to_expected_string(&arms[0]);
    for (uint32_t i = 1; i < arms_count; i++) {
        const char *separator = (i + 1 == arms_count) ? last_separator : ", ";
        size_t separator_len = (i + 1 == arms_count) ? last_separator_len : (sizeof(", ") - 1);

        zend_string *part = arm_to_expected_string(&arms[i]);
        zend_string *joined = as_string_concat3(ZSTR_VAL(result), ZSTR_LEN(result), separator, separator_len, ZSTR_VAL(part), ZSTR_LEN(part));
        zend_string_release(result);
        zend_string_release(part);
        result = joined;
    }

    return result;
}

/*
 * Renders a spec in nested arm position: the arm accepts arrays, so the
 * accepted shape is "array<values>" or "array<keys, values>".
 */
static zend_string *spec_to_nested_string(const as_spec *spec)
{
    zend_string *value = arms_to_expected_string(spec->arms, spec->arms_count, spec->is_intersection);

    if (spec->key_arms == NULL) {
        zend_string *rendered = as_string_concat3("array<", sizeof("array<") - 1, ZSTR_VAL(value), ZSTR_LEN(value), ">", 1);
        zend_string_release(value);
        return rendered;
    }

    zend_string *key = arms_to_expected_string(spec->key_arms, spec->key_arms_count, false);
    zend_string *rendered = as_string_concat3("array<", sizeof("array<") - 1, ZSTR_VAL(key), ZSTR_LEN(key), ", ", 2);
    zend_string_release(key);
    zend_string *with_value = as_string_concat3(ZSTR_VAL(rendered), ZSTR_LEN(rendered), ZSTR_VAL(value), ZSTR_LEN(value), ">", 1);
    zend_string_release(rendered);
    zend_string_release(value);
    return with_value;
}

/* =========================================================================
 * Element validation
 * ========================================================================= */

/*
 * Converts an array element in place after zend_verify_scalar_type_hint()
 * accepted it in loose mode. Elements are validated before the property
 * write, so unlike whole-property scalar coercion there is no engine type
 * juggling to rely on: the bucket zval must be converted directly.
 */
static void coerce_scalar_element(uint32_t mask, zval *value)
{
    switch (mask) {
        case MAY_BE_LONG:
            convert_to_long(value);
            break;
        case MAY_BE_DOUBLE:
            convert_to_double(value);
            break;
        case MAY_BE_STRING:
            convert_to_string(value);
            break;
        default:
            break;
    }
}

/*
 * Checks the key kind of an element against the Dict key spec. The list
 * form (Sequence) has no key spec, but its keys must still be integers;
 * the intersection form accepts any key.
 */
static bool key_matches_arms(const zend_string *str_key, const as_spec *spec)
{
    if (spec->key_arms == NULL) {
        return !spec->is_sequence || str_key == NULL;
    }

    uint32_t needed = str_key != NULL ? MAY_BE_STRING : MAY_BE_LONG;
    if (str_key != NULL && ZSTR_LEN(str_key) == 0) {
        /* PHP normalizes a null array key to the empty string, so a null
         * key arm matches the "" key */
        needed |= MAY_BE_NULL;
    }
    for (uint32_t i = 0; i < spec->key_arms_count; i++) {
        if (spec->key_arms[i].basic_mask & needed) {
            return true;
        }
    }

    return false;
}

/*
 * Validates a single array element against a spec.
 *
 * This is the attribute twin of the union loop in as_validate_type_hint(),
 * with the same arm ordering semantics as the native fast path: exact
 * matches win over coercions, so a value that already fits an arm is never
 * rewritten through an earlier arm.
 *
 *  - pass 1 accepts values that already match an arm: basic mask bits,
 *    instanceof checks for class arms, and full nested validation for
 *    array shape arms
 *  - pass 2 tries coercions in declaration order: class arms reuse
 *    as_handle_class_by_ce() (nested BaseModel hydration and DateTime
 *    string coercion behave exactly like native class hints), bool arms
 *    use as_coerce_bool(), basic arms use zend_verify_scalar_type_hint()
 *    with a direct in-place conversion
 *
 * Coercions rewrite the element zval in place. The array was separated on
 * entry to validate_array_elements(), so the rewrite lands on the run's
 * own copy and the caller's payload keeps what it passed.
 */
static as_element_result validate_value_against_arms(as_field *element_field, as_property_info *prop_info, const as_spec *spec, as_model_configs_properties *properties, zval *errors)
{
    bool reported = false;
    zend_uchar type = Z_TYPE_P(element_field->value);

    if (spec->is_intersection) {
        if (type != IS_OBJECT) {
            return AS_ELEMENT_INVALID;
        }

        for (uint32_t i = 0; i < spec->arms_count; i++) {
            if (spec->arms[i].ce == NULL || !instanceof_function(Z_OBJCE_P(element_field->value), spec->arms[i].ce)) {
                return AS_ELEMENT_INVALID;
            }
        }

        return AS_ELEMENT_VALID;
    }

    // Pass 1: exact matches only
    for (uint32_t i = 0; i < spec->arms_count; i++) {
        const as_arm *arm = &spec->arms[i];

        if (arm->nested != NULL) {
            if (type == IS_ARRAY && validate_array_elements(element_field, prop_info, arm->nested, properties, errors)) {
                return AS_ELEMENT_VALID;
            }
            continue;
        }

        if (arm->ce != NULL) {
            if (type == IS_OBJECT && instanceof_function(Z_OBJCE_P(element_field->value), arm->ce)) {
                return AS_ELEMENT_VALID;
            }
            continue;
        }

        if (arm->basic_mask & (1u << type)) {
            return AS_ELEMENT_VALID;
        }
    }

    // Pass 2: coercions in declaration order. A mask arm that exactly
    // matches cannot appear here (pass 1 already accepted it).
    for (uint32_t i = 0; i < spec->arms_count; i++) {
        const as_arm *arm = &spec->arms[i];

        if (arm->nested != NULL) {
            if (type == IS_ARRAY) {
                // Already fully validated (and failed) in pass 1: its
                // element errors are already in the errors collection
                reported = true;
            }
            continue;
        }

        if (arm->ce != NULL) {
            // Class arm coercions reuse as_handle_class_by_ce(), which
            // derives nested error paths from the field parent path.
            // Element fields follow the parent-excludes-own-name
            // invariant, so the element key is appended here first.
            as_field hydration_field = {
                .parent = element_field->parent,
                .name = element_field->name,
                .value = element_field->value,
            };

            bool handled = as_handle_class_by_ce(&hydration_field, prop_info, arm->ce, properties, errors, NULL);

            if (handled) {
                return AS_ELEMENT_VALID;
            }

            // A raw array rejected by a BaseModel class arm already
            // reported its field errors through the recursive validation,
            // mirroring is_basemodel_class_type_hint()
            if (type == IS_ARRAY && arm->ce != AS_BaseModel_ce && instanceof_function(arm->ce, AS_BaseModel_ce)) {
                reported = true;
            }
            continue;
        }

        // A string-only arm takes the word for a boolean and the empty string
        // for null — see as_string_arm_rewrite()
        if (!properties->strict && (arm->basic_mask & MAY_BE_STRING) != 0 && (arm->basic_mask & (MAY_BE_LONG | MAY_BE_DOUBLE | MAY_BE_BOOL)) == 0 && as_string_arm_rewrite(element_field->value)) {
            return AS_ELEMENT_VALID;
        }

        // Scalar coercions run per bit, in the loose-mode int, float, string
        // order: bitmask arguments lose the declaration order a plain
        // argument list keeps, so a consistent order replaces it
        static const uint32_t scalar_coercion_masks[] = {MAY_BE_LONG, MAY_BE_DOUBLE, MAY_BE_STRING};

        for (size_t i = 0; i < sizeof(scalar_coercion_masks) / sizeof(scalar_coercion_masks[0]); i++) {
            uint32_t scalar_mask = scalar_coercion_masks[i];
            if ((arm->basic_mask & scalar_mask) == 0) {
                continue;
            }

            if (zend_verify_scalar_type_hint(scalar_mask, element_field->value, properties->strict, 0)) {
                coerce_scalar_element(scalar_mask, element_field->value);
                return AS_ELEMENT_VALID;
            }
        }

        // The boolean arm is last: only the spellings as_coerce_bool() knows
        // coerce, never the engine's truthiness
        if (!properties->strict && (arm->basic_mask & MAY_BE_BOOL) != 0) {
            if (as_coerce_bool(element_field)) {
                return AS_ELEMENT_VALID;
            }
        }
    }

    return reported ? AS_ELEMENT_INVALID_REPORTED : AS_ELEMENT_INVALID;
}

/*
 * Builds the full path of the array property on first use (field->parent
 * excludes the property's own name): "parent.name".
 */
static zend_string *ensure_base_path(as_field *field, zend_string *base_path)
{
    if (base_path == NULL) {
        base_path = as_string_dot_concat(field->parent, field->name);
        if (base_path == NULL) {
            base_path = zend_string_copy(field->name);
        }
    }

    return base_path;
}

/*
 * Computes whether validating an element of the spec can read its name:
 * a key spec, a class arm or a nested array arm. Pure basic-type specs
 * keep the happy path free of per-element string allocations.
 */
static void compute_needs_element_names(as_spec *spec)
{
    spec->needs_element_names = spec->key_arms != NULL;
    spec->needs_key_check = spec->key_arms != NULL || spec->is_sequence;

    for (uint32_t i = 0; i < spec->arms_count; i++) {
        if (spec->arms[i].ce != NULL || spec->arms[i].nested != NULL) {
            spec->needs_element_names = true;
        }
        if (spec->arms[i].nested != NULL) {
            compute_needs_element_names(spec->arms[i].nested);
        }
    }
}

/*
 * Reports duplicate element values (uniqueValues: true) on the array property.
 * Strict comparison, matching how #[Contains] and #[In] compare.
 *
 * ponytail: O(n^2) pairwise scan — values cannot be hashed without
 * serialization; switch to a hash of serialized values if very large arrays
 * with uniqueValues ever matter.
 */
static bool has_duplicate_values(zend_array *ht)
{
    const uint32_t count = zend_hash_num_elements(ht);

    if (count < 2) {
        return false;
    }

    zval *values = safe_emalloc(count, sizeof(zval), 0);
    uint32_t filled = 0;
    zval *value;

    ZEND_HASH_FOREACH_VAL(ht, value)
    {
        ZVAL_COPY_VALUE(&values[filled++], value);
    }
    ZEND_HASH_FOREACH_END();

    bool duplicate = false;
    for (uint32_t i = 0; i < filled && !duplicate; i++) {
        for (uint32_t j = i + 1; j < filled; j++) {
            if (zend_is_identical(&values[i], &values[j])) {
                duplicate = true;
                break;
            }
        }
    }

    efree(values);
    return duplicate;
}

/*
 * Sorts a #[Sequence] array's values in place and renumbers the keys to
 * 0, 1, 2, ..., using the engine's standard comparison (the one sort()
 * applies). Called once the whole array validated, so the model receives
 * the values in the requested order.
 */
static int compare_values_ascending(Bucket *a, Bucket *b)
{
    return zend_compare(&a->val, &b->val);
}

static int compare_values_descending(Bucket *a, Bucket *b)
{
    return zend_compare(&b->val, &a->val);
}

static void sort_sequence_values(zval *value, as_sequence_sort sort)
{
    if (Z_TYPE_P(value) != IS_ARRAY || sort == AS_SEQUENCE_SORT_NONE) {
        return;
    }

    if (zend_hash_num_elements(Z_ARRVAL_P(value)) < 2) {
        return;
    }

    SEPARATE_ARRAY(value);

    zend_hash_sort(Z_ARRVAL_P(value), sort == AS_SEQUENCE_SORT_ASC ? compare_values_ascending : compare_values_descending, true);
}

/*
 * Walks the array and validates/coerces every key and element in place
 * against the spec.
 *
 * Elements are addressed as as_fields so error paths follow the nested
 * model dot notation ("users.0.email"): the element parent path carries
 * the key, the reported error field addresses the key through the array
 * property path.
 *
 * Returns true only when every key and element validated.
 */
static bool validate_array_elements(as_field *field, as_property_info *prop_info, const as_spec *spec, as_model_configs_properties *properties, zval *errors)
{
    bool all_valid = true;
    zend_string *key_expected = NULL;
    zend_string *value_expected = NULL;
    zend_string *base_path = NULL;
    zend_string *str_key;
    zend_ulong num_key;
    zend_ulong sequential_index = 0;
    zval *element;

    /* Fast path: a spec with a single basic-type arm (a Sequence/Dict of
     * plain scalars) accepts an element on the exact type match alone, so
     * the happy path skips the per-element arm walk entirely. Coercions
     * and errors still fall through to the generic path below. */
    const uint32_t fast_mask = (!spec->is_intersection && spec->arms_count == 1 && spec->arms[0].ce == NULL && spec->arms[0].nested == NULL) ? spec->arms[0].basic_mask : 0;

    /* The array may be shared with the caller's payload: separate it before
     * any element coercion rewrites a bucket, so the caller's array keeps
     * what it passed. */
    SEPARATE_ARRAY(field->value);

    /* A packed array has only integer keys, so a list-form key check
     * passes on every element and can be skipped. A packed array without
     * holes has the keys 0, 1, 2, ... in order by construction, so the
     * sequential-keys check can be skipped entirely as well. */
    const zend_array *ht = Z_ARRVAL_P(field->value);
    const bool packed = HT_IS_PACKED(ht);
    const bool check_sequential = spec->require_sequential && !(packed && HT_IS_WITHOUT_HOLES(ht));

    // The full path of the array property and the per-element names are
    // composed lazily, only when something reads them: an error report, a
    // class-arm hydration or a nested array validation. Specs of plain
    // basic types never build either, so the happy path of large valid
    // arrays makes no string allocations.
    ZEND_HASH_FOREACH_KEY_VAL(Z_ARRVAL_P(field->value), num_key, str_key, element)
    {
        if (UNEXPECTED(EG(exception) != NULL)) {
            break;
        }

        zend_string *element_name = NULL;

        // Element fields follow the parent-excludes-own-name invariant:
        // the key is the name, so error paths and the BaseModel recursion
        // both derive "users.0" from it
        as_field element_field = {
            .parent = NULL,
            .name = NULL,
            .value = element,
        };

        if (spec->needs_key_check && !(packed && spec->key_arms == NULL) && !key_matches_arms(str_key, spec)) {
            element_name = str_key != NULL ? zend_string_copy(str_key) : zend_long_to_str(num_key);
            base_path = ensure_base_path(field, base_path);
            element_field.parent = base_path;
            element_field.name = element_name;

            if (key_expected == NULL) {
                // The list form has an implicit integer key spec
                key_expected = spec->key_arms != NULL ? arms_to_expected_string(spec->key_arms, spec->key_arms_count, false) : zend_string_init("integer", sizeof("integer") - 1, 0);
            }
            as_add_field_error_with_expected(AS_ERROR_TYPE, &element_field, prop_info, errors, key_expected);
            zend_string_release(element_name);
            all_valid = false;
            if (properties->stop_first_error) {
                break;
            }
            continue;
        }

        // A Sequence with sequential: true (the default) must be a list:
        // string keys were already rejected above, so only an integer key
        // out of order (a gap or a repeat) lands here
        if (check_sequential) {
            if (str_key == NULL && num_key == sequential_index) {
                sequential_index++;
            } else {
                element_name = str_key != NULL ? zend_string_copy(str_key) : zend_long_to_str(num_key);
                base_path = ensure_base_path(field, base_path);
                element_field.parent = base_path;
                element_field.name = element_name;

                as_add_field_error_with_prefix(AS_ERROR_SEQUENCE_KEYS, &element_field, prop_info, errors);
                zend_string_release(element_name);
                all_valid = false;
                if (properties->stop_first_error) {
                    break;
                }
                continue;
            }
        }

        if (fast_mask != 0 && (fast_mask & (1u << Z_TYPE_P(element))) != 0) {
            continue;
        }

        // An array element under a class or nested arm validates (and
        // possibly reports) through its own name; every other arm kind
        // reads the name only on the error path below
        if (spec->needs_element_names && Z_TYPE_P(element) == IS_ARRAY) {
            element_name = str_key != NULL ? zend_string_copy(str_key) : zend_long_to_str(num_key);
            base_path = ensure_base_path(field, base_path);
            element_field.parent = base_path;
            element_field.name = element_name;
        }

        as_element_result result = validate_value_against_arms(&element_field, prop_info, spec, properties, errors);

        if (result != AS_ELEMENT_VALID && element_name == NULL) {
            element_name = str_key != NULL ? zend_string_copy(str_key) : zend_long_to_str(num_key);
            base_path = ensure_base_path(field, base_path);
            element_field.parent = base_path;
            element_field.name = element_name;
        }

        if (result == AS_ELEMENT_INVALID) {
            if (value_expected == NULL) {
                value_expected = arms_to_expected_string(spec->arms, spec->arms_count, spec->is_intersection);
            }
            as_add_field_error_with_expected(AS_ERROR_TYPE, &element_field, prop_info, errors, value_expected);
        }

        if (element_name != NULL) {
            zend_string_release(element_name);
        }

        if (result != AS_ELEMENT_VALID) {
            all_valid = false;
            if (properties->stop_first_error) {
                break;
            }
        }
    }
    ZEND_HASH_FOREACH_END();

    if (key_expected != NULL) {
        zend_string_release(key_expected);
    }
    if (value_expected != NULL) {
        zend_string_release(value_expected);
    }
    if (base_path != NULL) {
        zend_string_release(base_path);
    }

    if (all_valid && spec->require_unique && has_duplicate_values(Z_ARRVAL_P(field->value))) {
        as_add_field_error_with_prefix(AS_ERROR_UNIQUE_VALUES, field, prop_info, errors);
        all_valid = false;
    }

    if (all_valid && spec->is_sequence) {
        sort_sequence_values(field->value, spec->sort);
    }

    return all_valid;
}

/* =========================================================================
 * Entry point
 * ========================================================================= */

/*
 * Spec cache, keyed by the property info and stored in the module
 * globals (see as_globals.h): attribute arguments never change within a
 * request, so the spec tree is built once per property and freed at
 * request shutdown. Failed builds (spec errors) stay uncached so their
 * errors keep firing.
 */
static void as_spec_cache_entry_dtor(zval *entry)
{
    free_spec(Z_PTR_P(entry));
}

void as_clear_array_spec_cache(void)
{
    if (AS_G(as_spec_cache) != NULL) {
        zend_hash_destroy(AS_G(as_spec_cache));
        efree(AS_G(as_spec_cache));
        AS_G(as_spec_cache) = NULL;
    }
}

static bool validate_array_typehint(as_field *field, as_compiled_field *cf, as_property_info *prop_info, as_model_configs_properties *properties, zval *errors);

bool as_validate_array_typehint_cached(as_field *field, as_compiled_field *cf, as_property_info *prop_info, as_model_configs_properties *properties, zval *errors)
{
    if (validate_array_typehint(field, cf, prop_info, properties, errors)) {
        return true;
    }

    /* The spec belongs to the model declaration: a rejected argument (an
     * unknown Type, a class name that does not resolve, a nested constraint
     * that fails its own constructor) reports a malformed model, not a bad
     * call. A plain validation failure has no pending exception: the
     * conversion is a no-op. */
    as_convert_attribute_exception();

    return false;
}

static bool validate_array_typehint(as_field *field, as_compiled_field *cf, as_property_info *prop_info, as_model_configs_properties *properties, zval *errors)
{
    if (cf->array_state == AS_ARRAY_ABSENT) {
        return true;
    }

    if (cf->array_state == AS_ARRAY_SPEC) {
        return validate_array_elements(field, prop_info, cf->array_spec, properties, errors);
    }

    // First array-valued validation for this slot: probe the attributes
    // and the spec cache once, then borrow the spec for later calls
    if (prop_info->property->attributes == NULL) {
        cf->array_state = AS_ARRAY_ABSENT;
        return true;
    }

    const zend_attribute *attribute = find_array_attribute(prop_info->property->attributes);
    if (attribute == NULL) {
        cf->array_state = AS_ARRAY_ABSENT;
        return true;
    }

    as_spec *spec = NULL;

    if (AS_G(as_spec_cache) != NULL) {
        spec = zend_hash_index_find_ptr(AS_G(as_spec_cache), (zend_ulong)(uintptr_t)prop_info->property);
    }

    if (spec == NULL) {
        as_spec_context ctx = {
            .prop_info = prop_info,
            .root_attribute = attribute,
        };

        spec = build_spec_from_attribute(attribute, &ctx);
        if (spec == NULL) {
            // Failed builds stay unprobed so their errors keep firing
            return false;
        }

        compute_needs_element_names(spec);

        if (AS_G(as_spec_cache) == NULL) {
            AS_G(as_spec_cache) = emalloc(sizeof(HashTable));
            zend_hash_init(AS_G(as_spec_cache), 8, NULL, as_spec_cache_entry_dtor, 0);
        }

        zend_hash_index_add_ptr(AS_G(as_spec_cache), (zend_ulong)(uintptr_t)prop_info->property, spec);
    }

    cf->array_spec = spec;
    cf->array_state = AS_ARRAY_SPEC;

    return validate_array_elements(field, prop_info, spec, properties, errors);
}
