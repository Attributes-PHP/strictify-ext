#ifndef AS_COMPILED_MODEL_H
#define AS_COMPILED_MODEL_H

#include "php.h"
#include "as_model_configs.h"
#include "helpers/as_structs.h"

/*
 * Compiled form of a BaseModel class, built once per class per alias
 * generator on first validation and reused for every subsequent
 * validate() call of the request.
 *
 * The plan flattens the per-call interpretation the validator used to
 * perform: the properties_info walk over the class hierarchy, the flag
 * checks, the field-name resolution and the zend_type interpretation.
 * At steady state, validating a model means one cache lookup by class
 * entry plus a flat iteration over the field slots.
 */

/* Forward declaration: the array attribute spec, owned by the spec cache */
typedef struct as_spec as_spec;

/*
 * Maximum depth of nested model / nested array-shape validation. Payload
 * depth is attacker-controlled (a JSON body nests as deep as the sender
 * wants), and every level consumes C stack: the engine aborts the process
 * with SIGSEGV long before memory runs out. The limit matches the depth
 * json_decode() accepts by default, so a payload that parses is a payload
 * that validates.
 */
#define AS_MAX_VALIDATION_DEPTH 512

/*
 * A constraint attribute instantiated once per field compile: the
 * instance zval is owned by the plan, the validator runs the
 * constraint's logic against the field value at validation time.
 *
 * accepted_mask holds the value types the constraint checks, resolved
 * from its class once per compile; 0 means the constraint is unchecked,
 * which is the case for userland constraints and #[Union].
 */
typedef bool (*as_constraint_validator_t)(zval *constraint, as_field *field, as_property_info *property, zval *errors);

typedef struct {
    zval instance; // owned constraint object, constructed via its C constructor
    as_constraint_validator_t validate;
    uint32_t accepted_mask;
    bool dependency;
} as_compiled_constraint;

typedef enum {
    AS_ARM_BASIC = 1,    // arm->mask holds the pure type mask
    AS_ARM_CLASS,        // arm->ce / arm->origin hold the class arm
    AS_ARM_INTERSECTION, // arm->origin holds the intersection type
} as_compiled_arm_kind;

typedef struct {
    uint8_t kind;
    uint32_t mask;           // AS_ARM_BASIC
    zend_class_entry *ce;    // AS_ARM_CLASS: resolved CE, NULL while unresolved
    const zend_type *origin; // AS_ARM_CLASS / AS_ARM_INTERSECTION: the original type arm
} as_compiled_arm;

typedef enum {
    AS_ARRAY_UNPROBED, // array attribute checks not performed yet
    AS_ARRAY_ABSENT,   // property declares no array type-hint attributes
    AS_ARRAY_SPEC,     // array_spec borrowed from the spec cache
} as_array_state;

typedef struct {
    zend_property_info *prop;
    zend_class_entry *declaring_ce;

    zend_string *name; // resolved field name, owned; NULL until compiled
    zend_string *preprocess_method;
    uint32_t contains_code; // bit per type code accepted by the native hint
    as_compiled_arm *arms;  // flattened zend_type arms, NULL when untyped
    uint32_t arms_count;
    bool untyped;
    bool is_intersection_group; // pure intersection hint: every class arm must match
    bool has_array_attr;        // declares Sequence/Dict directly: only meaningful when the value can be an array
    bool has_default;
    bool sensitive; // carries #[Sensitive]: omitted from toDict() unless requested, redacted in error messages
    bool no_serialize;

    as_array_state array_state;
    as_spec *array_spec; // borrowed, owned by the array spec cache

    as_compiled_constraint *constraints; // owned, NULL when the field declares none
    uint32_t constraints_count;
} as_compiled_field;

typedef struct {
    as_compiled_field *fields;
    uint32_t count;
    char generator;                      // alias generator the field names are compiled under
    bool is_root;                        // compiled for a top-level validate() call
    as_model_configs_properties configs; // valid when is_root
    bool hooks_overridden;
} as_compiled_model;

/*
 * Plans per class entry, one per alias generator the class has been
 * validated under. Index 0 is the "no generator" slot; a root compile
 * stores its configs and reuses the slot of its own generator.
 */
typedef struct {
    as_compiled_model *by_generator[5];
} as_class_plans;

/*
 * Derives the field name a #[ModelConfigs] aliasGenerator expects from a property or
 * parameter name. Returns a string the caller owns.
 */
zend_string *as_generate_field_name(zend_string *name, char alias_generator);

/*
 * Applies the ModelConfigs string normalizations (stripWhitespace, strToLower,
 * strToUpper) to $str, in that order, so strToUpper wins when both case flags
 * are set. Returns a new string the caller owns.
 */
zend_string *as_apply_string_transforms(zend_string *str, const as_model_configs_properties *properties);

/*
 * Instantiates every constraint attribute of $attributes, the table of a
 * property or of a call() parameter, and fills the validator of each.
 * $scope resolves the attribute arguments, and $target names the
 * declaration in the malformed-argument error ("User::$age", "parameter $age
 * of f()"). The caller owns the returned array and releases it with
 * as_free_constraints(). Returns false with a pending exception, already
 * converted into InvalidBaseModelException, when an argument is rejected.
 */
bool as_compile_constraints(HashTable *attributes, zend_class_entry *scope, zend_string *target, as_compiled_constraint **constraints, uint32_t *count);
void as_free_constraints(as_compiled_constraint *constraints, uint32_t count);

/*
 * Returns the root plan for the model's class, compiling the skeleton
 * and resolving ModelConfigs on first use. Returns NULL with a pending
 * exception when the configs cannot be parsed.
 */
as_compiled_model *as_get_root_compiled_model(zval *model);

/*
 * Validates raw_data against the model's compiled plan. properties are
 * the configs in effect for this model: the root model's own class
 * configs, and each nested model's own class configs (ModelConfigs is
 * inherited via parent classes only, never from an enclosing model).
 */
bool as_compiled_validate_model(zval *raw_data, zval *model, as_model_configs_properties *properties, zval *errors, zend_string *parent_path);
bool as_compiled_model_to_dict(zval *model, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, zval *return_value);

void as_clear_compiled_model_cache(void);
void as_clear_field_name_cache(void);

#endif /* AS_COMPILED_MODEL_H */
