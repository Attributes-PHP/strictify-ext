#include "as_compiled_model.h"
#include "as_container.h"
#include "as_globals.h"
#include "as_base_model.h"
#include "as_exception.h"
#include "as_validate_function.h"
#include "fields/as_constraint.h"
#include "fields/as_dependency.h"
#include "fields/constraints/as_alpha_dash.h"
#include "fields/constraints/as_ascii.h"
#include "fields/constraints/as_between.h"
#include "fields/constraints/as_contains.h"
#include "fields/constraints/as_datetime.h"
#include "fields/constraints/as_ends_with.h"
#include "fields/constraints/as_in.h"
#include "fields/constraints/as_max.h"
#include "fields/constraints/as_min.h"
#include "fields/constraints/as_multiple_of.h"
#include "fields/constraints/as_regex.h"
#include "fields/constraints/as_size.h"
#include "fields/constraints/as_starts_with.h"
#include "fields/constraints/as_ulid.h"
#include "fields/constraints/as_uuid.h"
#include "fields/constraints/as_email.h"
#include "fields/constraints/as_url.h"
#include "fields/constraints/as_domain.h"
#include "fields/constraints/as_ip.h"
#include "fields/constraints/as_iban.h"
#include "fields/constraints/as_isbn.h"
#include "fields/constraints/as_credit_card.h"
#include "fields/constraints/as_version.h"
#include "fields/constraints/as_mac_address.h"
#include "fields/constraints/as_alnum.h"
#include "fields/constraints/as_alpha.h"
#include "fields/constraints/as_digit.h"
#include "fields/constraints/as_xdigit.h"
#include "fields/constraints/as_slug.h"
#include "fields/constraints/as_base64.h"
#include "fields/constraints/as_json.h"
#include "fields/constraints/as_hex_rgb_color.h"
#include "fields/constraints/as_even.h"
#include "fields/constraints/as_odd.h"
#include "fields/constraints/as_positive.h"
#include "fields/constraints/as_negative.h"
#include "fields/constraints/as_prime_number.h"
#include "fields/constraints/as_contains_any.h"
#include "fields/as_union.h"
#include "helpers/as_error_messages.h"
#include "helpers/as_string.h"
#include "helpers/as_type_names.h"
#include "validators/as_array_typehint_validator.h"
#include "validators/as_typehint_validator.h"

/* Defined in as_typehint_validator.c, resolved at RINIT */
extern zend_class_entry *datetime_interface_ce;
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_closures.h"
#include "Zend/zend_compile.h"
#include "Zend/zend_enum.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_hash.h"
#include "Zend/zend_interfaces.h"
#include <ext/date/php_date.h>
#include <ext/json/php_json.h>
#include <stddef.h>
#include <string.h>

/* =========================================================================
 * Constraint attributes
 * ========================================================================= */

/*
 * The value types a constraint can check, as declared in the dispatch table
 * below: the property's hint decides which type the value has by the time the
 * constraint runs, so a constraint whose types cannot overlap with the hint is
 * a malformed model (see as_check_constraint_type_hints()).
 *
 * AS_ACCEPTS_ANY leaves the constraint unchecked: a userland class, whose
 * validate() decides for itself, and #[Union], which declares its own arms.
 * AS_ACCEPTS_INTEGER narrows AS_ACCEPTS_NUMERIC because #[PrimeNumber] casts a
 * float to an integer before the check. AS_ACCEPTS_MEMBERSHIP takes the types
 * of the values #[In] declares. AS_ACCEPTS_DATETIME also covers array and
 * object hints: it is the format toDict() applies to the dates of a list, and a
 * DateTimeInterface instance passes validation as-is.
 */
typedef enum {
    AS_ACCEPTS_ANY = 0,
    AS_ACCEPTS_STRING,
    AS_ACCEPTS_NUMERIC,
    AS_ACCEPTS_INTEGER,
    AS_ACCEPTS_TEXT_OR_ARRAY,
    AS_ACCEPTS_MEMBERSHIP,
    AS_ACCEPTS_DATETIME,
} as_constraint_accepts;

/*
 * Constraint attribute dispatch: attribute lowercase name -> class entry,
 * validation function and accepted value types. The validation logic itself
 * lives in each constraint's own file; this table only wires attributes to it.
 */
typedef struct {
    const char *lcname;
    size_t lcname_len;
    zend_class_entry **ce;
    as_constraint_validator_t validate;
    as_constraint_accepts accepts;
} as_constraint_dispatch_entry;

#define AS_CONSTRAINT_ENTRY(lower, upper, accepts) \
    {"attributes\\strictify\\fields\\constraints\\" lower, sizeof("attributes\\strictify\\fields\\constraints\\" lower) - 1, &AS_Fields_Constraints_##upper##_ce, as_validate_##upper##_constraint, accepts}

static const as_constraint_dispatch_entry constraint_dispatch_table[] = {
    AS_CONSTRAINT_ENTRY("alphadash", AlphaDash, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("ascii", Ascii, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("between", Between, AS_ACCEPTS_NUMERIC),
    AS_CONSTRAINT_ENTRY("contains", Contains, AS_ACCEPTS_TEXT_OR_ARRAY),
    AS_CONSTRAINT_ENTRY("datetime", DateTime, AS_ACCEPTS_DATETIME),
    AS_CONSTRAINT_ENTRY("endswith", EndsWith, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("in", In, AS_ACCEPTS_MEMBERSHIP),
    AS_CONSTRAINT_ENTRY("max", Max, AS_ACCEPTS_NUMERIC),
    AS_CONSTRAINT_ENTRY("min", Min, AS_ACCEPTS_NUMERIC),
    AS_CONSTRAINT_ENTRY("multipleof", MultipleOf, AS_ACCEPTS_NUMERIC),
    AS_CONSTRAINT_ENTRY("regex", Regex, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("size", Size, AS_ACCEPTS_TEXT_OR_ARRAY),
    AS_CONSTRAINT_ENTRY("startswith", StartsWith, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("ulid", Ulid, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("uuid", Uuid, AS_ACCEPTS_STRING),
    /* The single Union class doubles as the scalar whole-value constraint:
     * declared directly on a non-array property it checks the value
     * against its arms; on arrays it must be nested in Sequence/Dict */
    AS_CONSTRAINT_ENTRY("email", Email, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("url", Url, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("domain", Domain, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("ip", Ip, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("iban", Iban, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("isbn", Isbn, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("creditcard", CreditCard, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("version", Version, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("macaddress", MacAddress, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("alnum", Alnum, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("alpha", Alpha, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("digit", Digit, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("xdigit", Xdigit, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("slug", Slug, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("base64", Base64, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("json", Json, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("hexrgbcolor", HexRgbColor, AS_ACCEPTS_STRING),
    AS_CONSTRAINT_ENTRY("even", Even, AS_ACCEPTS_NUMERIC),
    AS_CONSTRAINT_ENTRY("odd", Odd, AS_ACCEPTS_NUMERIC),
    AS_CONSTRAINT_ENTRY("positive", Positive, AS_ACCEPTS_NUMERIC),
    AS_CONSTRAINT_ENTRY("negative", Negative, AS_ACCEPTS_NUMERIC),
    AS_CONSTRAINT_ENTRY("primenumber", PrimeNumber, AS_ACCEPTS_INTEGER),
    AS_CONSTRAINT_ENTRY("containsany", ContainsAny, AS_ACCEPTS_TEXT_OR_ARRAY),
    {"attributes\\strictify\\fields\\union", sizeof("attributes\\strictify\\fields\\union") - 1, &AS_Fields_Union_ce, as_validate_Union_scalar, AS_ACCEPTS_ANY},
};

#define CONSTRAINT_DISPATCH_TABLE_SIZE (sizeof(constraint_dispatch_table) / sizeof(constraint_dispatch_table[0]))

/*
 * The value-type mask a compiled constraint can check, resolved once per
 * field compile. #[In] takes the types of its own declared values, since the
 * comparison is strict: the integer 1 never equals the float 1.0, nor the
 * string '1'. A 0 mask means "unchecked".
 */
static uint32_t as_accepted_value_mask(as_constraint_accepts accepts, zval *instance)
{
    if (accepts == AS_ACCEPTS_MEMBERSHIP) {
        zval *values = zend_read_property(AS_Fields_Constraints_In_ce, Z_OBJ_P(instance), "values", sizeof("values") - 1, false, NULL);
        uint32_t mask = 0;
        zval *entry;

        ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(values), entry)
        {
            switch (Z_TYPE_P(entry)) {
                case IS_STRING:
                    mask |= (uint32_t)MAY_BE_STRING;
                    break;
                case IS_LONG:
                    mask |= (uint32_t)MAY_BE_LONG;
                    break;
                case IS_DOUBLE:
                    mask |= (uint32_t)MAY_BE_DOUBLE;
                    break;
                // true and false: the constructor accepts nothing else
                default:
                    mask |= (uint32_t)MAY_BE_BOOL;
                    break;
            }
        }
        ZEND_HASH_FOREACH_END();

        return mask;
    }

    switch (accepts) {
        case AS_ACCEPTS_STRING:
            return (uint32_t)MAY_BE_STRING;
        case AS_ACCEPTS_NUMERIC:
            return (uint32_t)(MAY_BE_LONG | MAY_BE_DOUBLE);
        case AS_ACCEPTS_INTEGER:
            return (uint32_t)MAY_BE_LONG;
        case AS_ACCEPTS_TEXT_OR_ARRAY:
            return (uint32_t)(MAY_BE_STRING | MAY_BE_ARRAY);
        case AS_ACCEPTS_DATETIME:
            // Array and object hints are legitimate here: the constraint is
            // also the format toDict() applies to the dates of a list, and a
            // DateTimeInterface instance passes validation as-is
            return (uint32_t)(MAY_BE_STRING | MAY_BE_ARRAY | MAY_BE_OBJECT);
        default:
            return 0;
    }
}

/* =========================================================================
 * Field name resolution (moved from as_validate_function.c, compile-time only)
 * ========================================================================= */

static zend_string *resolve_field_name(as_property_info *property_info, zend_string *property_name, char alias_generator);
static void as_field_name_cache_dtor(zval *entry);
static zend_string *get_property_name(as_property_info *property_info, zend_string *property_name, char alias_generator);
static zend_always_inline bool has_property_default_value(as_property_info *property_info);
static const as_constraint_dispatch_entry *find_constraint_dispatch(const zend_string *lcname);
static bool instantiate_constraint_attribute(zval *instance, zend_class_entry *ce, zend_attribute *attribute, zend_class_entry *scope);
static bool compile_field_constraints(as_compiled_field *cf, as_property_info *property_info);
static uint32_t generator_index(char alias_generator);
static void free_compiled_field(as_compiled_field *cf);
static void free_compiled_model(as_compiled_model *plan);
static void class_plans_dtor(zval *entry);
static as_class_plans *get_class_plans(zend_class_entry *ce);
static as_compiled_model *compile_plan_skeleton(zend_class_entry *model_ce, char generator);
static bool compile_field(as_compiled_field *cf, as_compiled_model *plan);

/**
 * Transforms a property or parameter name based on the alias generator type.
 * Returns a string the caller owns: the transformed name, or a copy of $name
 * when no generator is set.
 */
zend_string *as_generate_field_name(zend_string *name, char alias_generator)
{
    switch (alias_generator) {
        case AS_PASCAL_CASE:
            return as_to_pascal_case(name);
        case AS_CAMEL_CASE:
            return as_to_camel_case(name);
        case AS_SNAKE_CASE:
            return as_to_snake_case(name);
        case AS_KEBAB_CASE:
            return as_to_kebab_case(name);
        default:
            return zend_string_copy(name);
    }
}

/**
 * Resolves the field name of a property:
 *  1) If the Alias attribute is set uses that value
 *  2) If aliasGenerator is configured, transforms the property name
 *  3) Otherwise uses the property name as-is
 */
static zend_string *resolve_field_name(as_property_info *property_info, zend_string *property_name, char alias_generator)
{
    zend_string *field_name = NULL;

    // Check for #[Alias] attribute on the property
    if (property_info->property->attributes != NULL) {
        zend_attribute *alias_attr = zend_get_attribute_str(property_info->property->attributes, "attributes\\strictify\\fields\\alias", sizeof("attributes\\strictify\\fields\\alias") - 1);
        if (alias_attr != NULL && alias_attr->argc > 0) {
            zval attr_value;
            if (zend_get_attribute_value(&attr_value, alias_attr, 0, property_info->model_ce) == SUCCESS) {
                if (UNEXPECTED(Z_TYPE(attr_value) != IS_STRING)) {
                    zend_throw_exception_ex(
                        class_AS_Exceptions_InvalidBaseModelException, 0, "The #[Alias] name of %s::$%s must be a string, %s given.", ZSTR_VAL(property_info->model_ce->name), ZSTR_VAL(property_info->property->name),
                        zend_zval_type_name(&attr_value)
                    );
                    zval_ptr_dtor(&attr_value);
                    return NULL;
                }
                field_name = zend_string_copy(Z_STR(attr_value));
                zval_ptr_dtor(&attr_value);
                return field_name;
            }
        }
    }

    // If no Alias attribute, check for aliasGenerator in ModelConfigs
    if (alias_generator != false) {
        return as_generate_field_name(property_name, alias_generator);
    }

    return property_name;
}

/*
 * Field name cache, keyed by the property info and stored in the module
 * globals (see as_globals.h): the Alias attribute and the alias
 * generator never change within a request, so resolutions run once per
 * property. The cache owns one reference; hits hand out an additional
 * one. Erroring resolutions stay uncached so their errors keep firing.
 */
static void as_field_name_cache_dtor(zval *entry)
{
    zend_string_release(Z_PTR_P(entry));
}

void as_clear_field_name_cache(void)
{
    if (AS_G(as_field_name_cache) != NULL) {
        zend_hash_destroy(AS_G(as_field_name_cache));
        efree(AS_G(as_field_name_cache));
        AS_G(as_field_name_cache) = NULL;
    }
}

static zend_string *get_property_name(as_property_info *property_info, zend_string *property_name, char alias_generator)
{
    // Properties without attributes and without a generator resolve to
    // the property name directly: nothing to cache
    if (property_info->property->attributes == NULL && alias_generator == false) {
        return property_name;
    }

    if (AS_G(as_field_name_cache) != NULL) {
        zend_string *cached = zend_hash_index_find_ptr(AS_G(as_field_name_cache), (zend_ulong)(uintptr_t)property_info->property);
        if (cached != NULL) {
            return zend_string_copy(cached);
        }
    }

    zend_string *field_name = resolve_field_name(property_info, property_name, alias_generator);

    // The error path (pending exception) must keep firing
    if (field_name == NULL || UNEXPECTED(EG(exception) != NULL)) {
        return field_name;
    }

    // A property with attributes but no Alias and no generator resolves
    // to the property name: cache the miss too, so its attribute lookup
    // is not repeated on every validation
    if (field_name == property_name) {
        field_name = zend_string_copy(property_name);
    }

    if (AS_G(as_field_name_cache) == NULL) {
        AS_G(as_field_name_cache) = emalloc(sizeof(HashTable));
        zend_hash_init(AS_G(as_field_name_cache), 8, NULL, as_field_name_cache_dtor, 0);
    }

    zend_hash_index_add_ptr(AS_G(as_field_name_cache), (zend_ulong)(uintptr_t)property_info->property, field_name);

    return zend_string_copy(field_name);
}

static zend_always_inline bool has_property_default_value(as_property_info *property_info)
{
    // OBJ_PROP_TO_NUM() is only meaningful for declared (non-static) properties
    ZEND_ASSERT(!(property_info->property->flags & ZEND_ACC_STATIC));

    if (!property_info->model_ce->default_properties_table)
        return false;

    const uint32_t index = OBJ_PROP_TO_NUM(property_info->property->offset);
    if (index >= property_info->model_ce->default_properties_count)
        return false;

    const zval *default_value = &property_info->model_ce->default_properties_table[index];
    return Z_TYPE_P(default_value) != IS_UNDEF;
}

/* Exact, length-aware comparison of a lowercase attribute name */
static bool lcname_equals_str(const zend_string *lcname, const char *name, size_t length)
{
    return lcname != NULL && ZSTR_LEN(lcname) == length && memcmp(ZSTR_VAL(lcname), name, length) == 0;
}

static const as_constraint_dispatch_entry *find_constraint_dispatch(const zend_string *lcname)
{
    if (lcname == NULL) {
        return NULL;
    }

    for (size_t i = 0; i < CONSTRAINT_DISPATCH_TABLE_SIZE; i++) {
        const as_constraint_dispatch_entry *entry = &constraint_dispatch_table[i];
        if (ZSTR_LEN(lcname) == entry->lcname_len && memcmp(ZSTR_VAL(lcname), entry->lcname, entry->lcname_len) == 0) {
            return entry;
        }
    }

    return NULL;
}

/*
 * Instantiates a constraint attribute: evaluates its arguments and
 * runs the constraint class's internal constructor, the same way a
 * userland new expression does (the constructor enforces the stub
 * signature). Positional arguments stay positional; named arguments
 * (for example #[Size(min: 3)]) go through the engine's
 * named-parameter machinery.
 *
 * The instance zval is owned by the caller. Returns false with a
 * pending exception when an argument cannot be evaluated or the
 * constructor rejects it.
 */
static bool instantiate_constraint_attribute(zval *instance, zend_class_entry *ce, zend_attribute *attribute, zend_class_entry *scope)
{
    object_init_ex(instance, ce);

    zend_function *constructor = ce->constructor;
    if (constructor == NULL) {
        /* The class has no constructor: as with userland classes, the
         * arguments are ignored. */
        return true;
    }

    uint32_t argc = attribute->argc;
    if (argc == 0) {
        /* The constructor still runs: it initializes the properties
         * (for example In's empty $values array), like a userland
         * new In() expression. */
        zend_call_known_function(constructor, Z_OBJ_P(instance), ce, NULL, 0, NULL, NULL);
        if (EG(exception) != NULL) {
            zval_ptr_dtor(instance);
            return false;
        }
        return true;
    }

    /* The UNDEF pre-initialization is load-bearing: an evaluation
     * failure leaves the failing slot untouched, and named arguments
     * are moved into named_params below with the source slot reset to
     * UNDEF — both keep the cleanup loop exact. */
    zval *params = safe_emalloc(argc, sizeof(zval), 0);
    for (uint32_t i = 0; i < argc; i++) {
        ZVAL_UNDEF(&params[i]);
    }

    HashTable *named_params = NULL;
    uint32_t positional_count = 0;
    bool failed = false;

    /* Positional arguments always precede named ones (the compiler
     * rejects the opposite), so the first positional_count slots of
     * params form a gap-free prefix passed to the constructor. */
    for (uint32_t i = 0; i < argc; i++) {
        zval *param = &params[i];
        if (zend_get_attribute_value(param, attribute, i, scope) != SUCCESS) {
            failed = true;
            break;
        }

        if (attribute->args[i].name == NULL) {
            ZEND_ASSERT(i == positional_count);
            positional_count++;
            continue;
        }

        if (named_params == NULL) {
            named_params = emalloc(sizeof(HashTable));
            zend_hash_init(named_params, argc, NULL, ZVAL_PTR_DTOR, 0);
        }
        zend_hash_add(named_params, attribute->args[i].name, param);
        ZVAL_UNDEF(param);
    }

    if (!failed) {
        /* Constructors cannot return anything meaningful: discard. */
        zend_call_known_function(constructor, Z_OBJ_P(instance), ce, NULL, positional_count, params, named_params);
    }

    for (uint32_t i = 0; i < argc; i++) {
        if (Z_TYPE(params[i]) != IS_UNDEF) {
            zval_ptr_dtor(&params[i]);
        }
    }
    efree(params);
    if (named_params != NULL) {
        zend_hash_destroy(named_params);
        efree(named_params);
    }

    if (failed || EG(exception) != NULL) {
        zval_ptr_dtor(instance);
        return false;
    }

    return true;
}

/*
 * Collects the constraint attributes of a declaration, instantiating each
 * once (the caller owns the instances). Non-constraint attributes (Alias,
 * ErrorMessage, the array type-hint attributes) are skipped. $target names
 * the declaration for the argument rules, e.g. "User::$age".
 * A failure (pending exception from a bad constructor argument)
 * returns false with the partial array freed.
 */
bool as_compile_constraints(HashTable *attributes, zend_class_entry *scope, zend_string *target, as_compiled_constraint **out_constraints, uint32_t *out_count)
{
    *out_constraints = NULL;
    *out_count = 0;

    if (attributes == NULL) {
        return true;
    }

    as_compiled_constraint *constraints = NULL;
    uint32_t count = 0;
    uint32_t capacity = 0;

    zend_attribute *attribute;
    ZEND_HASH_FOREACH_PTR(attributes, attribute)
    {
        const as_constraint_dispatch_entry *entry = find_constraint_dispatch(attribute->lcname);
        as_constraint_validator_t validate;
        as_constraint_accepts accepts = AS_ACCEPTS_ANY;
        zend_class_entry *ce;
        bool dependency = false;

        if (entry != NULL) {
            ce = *entry->ce;
            validate = entry->validate;
            accepts = entry->accepts;
        } else {
            zend_class_entry *userland_ce = zend_lookup_class(attribute->name);
            if (userland_ce == NULL) {
                continue;
            }

            const bool constraint = instanceof_function(userland_ce, AS_Fields_Constraint_ce);
            dependency = instanceof_function(userland_ce, AS_Fields_Dependency_ce);
            if (!constraint && !dependency) {
                continue;
            }

            ce = userland_ce;
            validate = constraint ? as_validate_userland_constraint : NULL;
        }

        if (count == capacity) {
            capacity = capacity == 0 ? 4 : capacity * 2;
            constraints = erealloc(constraints, capacity * sizeof(as_compiled_constraint));
        }

        if (!instantiate_constraint_attribute(&constraints[count].instance, ce, attribute, scope)) {
            for (uint32_t i = 0; i < count; i++) {
                zval_ptr_dtor(&constraints[i].instance);
            }
            efree(constraints);
            as_convert_attribute_exception();
            return false;
        }

        /*
         * The constructor only enforces the stub signature: the arguments
         * that would make the constraint unsatisfiable (inverted bounds,
         * NAN bounds, empty value lists, a pattern that does not compile,
         * an empty domain list) are rejected here, once per compile, so the
         * declaration cannot silently carry a useless constraint.
         */
        if (!as_validate_constraint_attribute_args(&constraints[count].instance, target)) {
            zval_ptr_dtor(&constraints[count].instance);
            for (uint32_t i = 0; i < count; i++) {
                zval_ptr_dtor(&constraints[i].instance);
            }
            efree(constraints);
            as_convert_attribute_exception();
            return false;
        }

        constraints[count].validate = validate;
        constraints[count].accepted_mask = as_accepted_value_mask(accepts, &constraints[count].instance);
        constraints[count].dependency = dependency;
        count++;
    }
    ZEND_HASH_FOREACH_END();

    *out_constraints = constraints;
    *out_count = count;
    return true;
}

/* The constraint instances of a compiled field, or of a compiled call()
 * parameter, released in one place. */
void as_free_constraints(as_compiled_constraint *constraints, uint32_t count)
{
    if (constraints == NULL) {
        return;
    }

    for (uint32_t i = 0; i < count; i++) {
        zval_ptr_dtor(&constraints[i].instance);
    }
    efree(constraints);
}

/*
 * Compiles the constraints of a model field. A failure (pending exception
 * from a bad constructor argument) leaves the field slot uncompiled so the
 * error keeps firing on every validation.
 */
static bool compile_field_constraints(as_compiled_field *cf, as_property_info *property_info)
{
    if (cf->prop->attributes == NULL) {
        return true;
    }

    zend_string *target = zend_strpprintf(0, "%s::$%s", ZSTR_VAL(property_info->model_ce->name), ZSTR_VAL(cf->prop->name));
    const bool compiled = as_compile_constraints(cf->prop->attributes, cf->declaring_ce, target, &cf->constraints, &cf->constraints_count);
    zend_string_release(target);

    return compiled;
}

/* =========================================================================
 * Plan cache and compilation
 * ========================================================================= */

/* Class entry -> as_class_plans*, stored in the module globals (see as_globals.h) */

static uint32_t generator_index(char alias_generator)
{
    switch (alias_generator) {
        case AS_PASCAL_CASE:
            return 1;
        case AS_CAMEL_CASE:
            return 2;
        case AS_SNAKE_CASE:
            return 3;
        case AS_KEBAB_CASE:
            return 4;
        default:
            return 0;
    }
}

static void free_compiled_field(as_compiled_field *cf)
{
    if (cf->name != NULL) {
        zend_string_release(cf->name);
    }
    if (cf->preprocess_method != NULL) {
        zend_string_release(cf->preprocess_method);
    }
    if (cf->arms != NULL) {
        efree(cf->arms);
    }
    as_free_constraints(cf->constraints, cf->constraints_count);
}

static void free_compiled_model(as_compiled_model *plan)
{
    for (uint32_t i = 0; i < plan->count; i++) {
        free_compiled_field(&plan->fields[i]);
    }
    if (plan->fields != NULL) {
        efree(plan->fields);
    }
    efree(plan);
}

static void class_plans_dtor(zval *entry)
{
    as_class_plans *plans = Z_PTR_P(entry);

    for (uint32_t i = 0; i < 5; i++) {
        if (plans->by_generator[i] != NULL) {
            free_compiled_model(plans->by_generator[i]);
        }
    }
    efree(plans);
}

void as_clear_compiled_model_cache(void)
{
    if (AS_G(as_plans_cache) != NULL) {
        zend_hash_destroy(AS_G(as_plans_cache));
        efree(AS_G(as_plans_cache));
        AS_G(as_plans_cache) = NULL;
    }
}

static as_class_plans *get_class_plans(zend_class_entry *ce)
{
    as_class_plans *plans = NULL;

    if (AS_G(as_plans_cache) != NULL) {
        plans = zend_hash_index_find_ptr(AS_G(as_plans_cache), (zend_ulong)(uintptr_t)ce);
        if (plans != NULL) {
            return plans;
        }
    }

    plans = emalloc(sizeof(as_class_plans));
    memset(plans, 0, sizeof(as_class_plans));

    if (AS_G(as_plans_cache) == NULL) {
        AS_G(as_plans_cache) = emalloc(sizeof(HashTable));
        zend_hash_init(AS_G(as_plans_cache), 8, NULL, class_plans_dtor, 0);
    }

    return zend_hash_index_add_ptr(AS_G(as_plans_cache), (zend_ulong)(uintptr_t)ce, plans);
}

/*
 * Builds the plan skeleton: one slot per public non-static property.
 * A child class's properties_info already contains the inherited
 * properties, so a single pass over model_ce covers the whole hierarchy
 * without counting any property twice. Slot contents are compiled lazily
 * on first use.
 */
static as_compiled_model *compile_plan_skeleton(zend_class_entry *model_ce, char generator)
{
    uint32_t count = 0;

    zend_property_info *property;
    ZEND_HASH_FOREACH_PTR(&model_ce->properties_info, property)
    {
        if (property->flags & ZEND_ACC_STATIC)
            continue;
        if (property->flags & (ZEND_ACC_PROTECTED | ZEND_ACC_PRIVATE))
            continue;
        count++;
    }
    ZEND_HASH_FOREACH_END();

    as_compiled_model *plan = emalloc(sizeof(as_compiled_model));
    memset(plan, 0, sizeof(as_compiled_model));
    plan->generator = generator;
    plan->count = 0;

    if (count == 0) {
        return plan;
    }

    plan->fields = safe_emalloc(count, sizeof(as_compiled_field), 0);
    memset(plan->fields, 0, count * sizeof(as_compiled_field));

    ZEND_HASH_FOREACH_PTR(&model_ce->properties_info, property)
    {
        if (property->flags & ZEND_ACC_STATIC)
            continue;
        if (property->flags & (ZEND_ACC_PROTECTED | ZEND_ACC_PRIVATE))
            continue;

        ZEND_ASSERT(plan->count < count);
        as_compiled_field *cf = &plan->fields[plan->count++];
        cf->prop = property;
        cf->declaring_ce = model_ce;
    }
    ZEND_HASH_FOREACH_END();

    return plan;
}

/*
 * A "union" native hint: a type list (class unions, DNF) or a pure mask
 * with more than one non-null bit (int|float). Nullable single types
 * (?int) and mixed are not unions.
 */
static bool hint_is_union_type(zend_type type)
{
    if (ZEND_TYPE_IS_INTERSECTION(type)) {
        return false;
    }
    if (ZEND_TYPE_HAS_LIST(type)) {
        return true;
    }
    if (ZEND_TYPE_PURE_MASK(type) == MAY_BE_ANY) {
        return false;
    }
    uint32_t mask = ZEND_TYPE_PURE_MASK(type) & ~(uint32_t)MAY_BE_NULL;
    return mask != 0 && (mask & (mask - 1)) != 0;
}

/*
 * Hints the Union-consistency rule applies to: union hints and nullable
 * hints (a ?string property with #[Union(...)] must list T_NULL among the
 * arms). mixed and untyped properties are excluded.
 */
static bool hint_requires_union_match(zend_type type)
{
    uint32_t pure = ZEND_TYPE_PURE_MASK(type);
    if (pure == MAY_BE_ANY) {
        return false;
    }
    return hint_is_union_type(type) || (pure & (uint32_t)MAY_BE_NULL) != 0;
}

/*
 * The value types the native hint can deliver, one mask for the whole hint:
 * every class, intersection and DNF arm reads as "object". null is dropped,
 * because a constraint never runs on it (a nullable property accepts it
 * without checking, exactly like a missing key).
 */
static uint32_t hint_value_mask(const as_compiled_field *cf)
{
    uint32_t mask = 0;

    for (uint32_t i = 0; i < cf->arms_count; i++) {
        const as_compiled_arm *arm = &cf->arms[i];
        mask |= arm->kind == AS_ARM_BASIC ? arm->mask : (uint32_t)MAY_BE_OBJECT;
    }

    return mask & ~(uint32_t)MAY_BE_NULL;
}

/*
 * A constraint sees the value its property's hint produced, so a constraint
 * whose accepted types cannot overlap with the hint can never pass: the model
 * carries a rule that fails every input. That pair is a malformed declaration,
 * exactly like the arguments that make a constraint unsatisfiable, so it throws
 * InvalidBaseModelException once per field compile.
 *
 * Untyped and mixed hints are never rejected: the first carries no type to
 * check against, and mixed accepts every value. Userland constraints and
 * #[Union] declare no accepted types and stay unchecked.
 */
static bool as_check_constraint_type_hints(as_compiled_field *cf)
{
    const uint32_t hint_mask = hint_value_mask(cf);
    if (hint_mask == 0) {
        return true;
    }

    for (uint32_t i = 0; i < cf->constraints_count; i++) {
        as_compiled_constraint *compiled = &cf->constraints[i];

        if (compiled->accepted_mask == 0 || (compiled->accepted_mask & hint_mask) != 0) {
            continue;
        }

        zend_string *accepted = as_type_mask_to_string(compiled->accepted_mask, true);
        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "Attribute \"%s\" on %s::$%s can only be declared on %s properties: the property's type hint can never produce such a value.",
            ZSTR_VAL(Z_OBJCE_P(&compiled->instance)->name), ZSTR_VAL(cf->declaring_ce->name), ZSTR_VAL(cf->prop->name), ZSTR_VAL(accepted)
        );
        zend_string_release(accepted);

        return false;
    }

    return true;
}

/*
 * Compiles one field slot on first use: resolves the field name,
 * flattens the native type hint and precomputes the default-value
 * presence. A failure (pending exception from a bad Alias attribute)
 * leaves the slot uncompiled so the error keeps firing.
 */
static bool compile_field(as_compiled_field *cf, as_compiled_model *plan)
{
    as_property_info property_info = {
        .model = NULL,
        .model_ce = cf->declaring_ce,
        .property = cf->prop,
    };

    zend_string *resolved = get_property_name(&property_info, cf->prop->name, plan->generator);
    if (UNEXPECTED(EG(exception) != NULL)) {
        if (resolved != NULL && resolved != cf->prop->name) {
            zend_string_release(resolved);
        }
        return false;
    }
    if (resolved == NULL) {
        return false;
    }

    /*
     * An empty #[Alias] is a malformed model: it would expect the empty
     * input key and report its errors under an empty path.
     */
    if (UNEXPECTED(ZSTR_LEN(resolved) == 0)) {
        zend_throw_exception_ex(class_AS_Exceptions_InvalidBaseModelException, 0, "The #[Alias] name of %s::$%s must not be empty.", ZSTR_VAL(cf->declaring_ce->name), ZSTR_VAL(cf->prop->name));
        if (resolved != cf->prop->name) {
            zend_string_release(resolved);
        }
        return false;
    }

    /*
     * Two properties resolving to the same input key would both be hydrated
     * from that one key (and one of them would keep its default), which is
     * never what the model means: an #[Alias] naming another property, or
     * an alias generator mapping $aB and $a_b to the same key.
     */
    for (uint32_t i = 0; i < plan->count; i++) {
        as_compiled_field *sibling = &plan->fields[i];
        if (sibling == cf || sibling->name == NULL || !zend_string_equals(sibling->name, resolved)) {
            continue;
        }

        zend_throw_exception_ex(
            class_AS_Exceptions_InvalidBaseModelException, 0, "Properties %s::$%s and %s::$%s both resolve to the input key \"%s\".", ZSTR_VAL(sibling->declaring_ce->name), ZSTR_VAL(sibling->prop->name),
            ZSTR_VAL(cf->declaring_ce->name), ZSTR_VAL(cf->prop->name), ZSTR_VAL(resolved)
        );
        if (resolved != cf->prop->name) {
            zend_string_release(resolved);
        }
        return false;
    }

    zend_type type = cf->prop->type;
    if (!ZEND_TYPE_IS_SET(type)) {
        cf->untyped = true;
    } else {
        // The native-hint containment bitmap: evaluating the engine's
        // own macro once per property replaces re-interpreting the
        // zend_type on every validation
        for (uint32_t code = 0; code < 16; code++) {
            if (ZEND_TYPE_CONTAINS_CODE(type, code)) {
                cf->contains_code |= (1u << code);
            }
        }

        // The arms reference the property's own type storage (the
        // zend_type for single types, its heap-allocated list for
        // unions/intersections): both live as long as the property_info
        cf->is_intersection_group = ZEND_TYPE_IS_INTERSECTION(type);
        const zend_type *arms_src;
        uint32_t arms_count;
        if (ZEND_TYPE_HAS_LIST(type)) {
            arms_src = ZEND_TYPE_LIST(type)->types;
            arms_count = ZEND_TYPE_LIST(type)->num_types;
        } else {
            arms_src = &cf->prop->type;
            arms_count = 1;
        }

        if (arms_count > 0) {
            cf->arms = safe_emalloc(arms_count, sizeof(as_compiled_arm), 0);
            memset(cf->arms, 0, arms_count * sizeof(as_compiled_arm));
            cf->arms_count = arms_count;

            for (uint32_t i = 0; i < arms_count; i++) {
                const zend_type *arm_type = &arms_src[i];
                as_compiled_arm *arm = &cf->arms[i];

                if (ZEND_TYPE_IS_INTERSECTION(*arm_type)) {
                    arm->kind = AS_ARM_INTERSECTION;
                    arm->origin = arm_type;
                } else if (ZEND_TYPE_HAS_NAME(*arm_type)) {
                    arm->kind = AS_ARM_CLASS;
                    arm->origin = arm_type;
                    arm->ce = as_get_ce_from_type(cf->prop, arm_type);
                } else {
                    arm->kind = AS_ARM_BASIC;
                    arm->mask = ZEND_TYPE_PURE_MASK(*arm_type);
                }
            }
        }
    }

    /*
     * Placement rules for the array type-hint attributes, checked once
     * per field compile (a failure keeps firing on every validation):
     * - Sequence/Dict may only be declared on array-like properties (the
     *   native hint accepts array, or the property is untyped)
     * - Union is never declared directly on an array-only hint: element
     *   specs go inside Sequence(of: new Union(...)) or Dict(of: ...)
     */
    if (cf->prop->attributes != NULL) {
        zend_attribute *attribute;
        ZEND_HASH_PACKED_FOREACH_PTR(cf->prop->attributes, attribute)
        {
            if (lcname_equals_str(attribute->lcname, "attributes\\strictify\\fields\\sequence", sizeof("attributes\\strictify\\fields\\sequence") - 1) ||
                lcname_equals_str(attribute->lcname, "attributes\\strictify\\fields\\dict", sizeof("attributes\\strictify\\fields\\dict") - 1) ||
                lcname_equals_str(attribute->lcname, "attributes\\strictify\\fields\\intersection", sizeof("attributes\\strictify\\fields\\intersection") - 1)) {
                if (!cf->untyped && (cf->contains_code & MAY_BE_ARRAY) == 0) {
                    zend_throw_exception_ex(
                        class_AS_Exceptions_InvalidBaseModelException, 0,
                        "Sequence/Dict/Intersection can only be declared on array-like properties (array, a union containing array, mixed or untyped); property %s::$%s is not array-like.",
                        ZSTR_VAL(cf->declaring_ce->name), ZSTR_VAL(cf->prop->name)
                    );
                    if (resolved != cf->prop->name) {
                        zend_string_release(resolved);
                    }
                    return false;
                }

                cf->has_array_attr = true;
            } else if (lcname_equals_str(attribute->lcname, "attributes\\strictify\\fields\\union", sizeof("attributes\\strictify\\fields\\union") - 1)) {
                const uint32_t non_null = cf->contains_code & ~(uint32_t)MAY_BE_NULL;
                if (!cf->untyped && non_null == MAY_BE_ARRAY) {
                    zend_throw_exception_ex(
                        class_AS_Exceptions_InvalidBaseModelException, 0, "Union cannot be declared directly on an array property %s::$%s; use Sequence(of: new Union(...)) or Dict(of: ...) instead.",
                        ZSTR_VAL(cf->declaring_ce->name), ZSTR_VAL(cf->prop->name)
                    );
                    if (resolved != cf->prop->name) {
                        zend_string_release(resolved);
                    }
                    return false;
                }
            }
        }
        ZEND_HASH_FOREACH_END();
    }

    /*
     * Constraint attributes instantiate their objects once per field
     * compile. A failure leaves the slot uncompiled (the name is only
     * assigned below) so the constructor error keeps firing on every
     * validation.
     */
    if (!compile_field_constraints(cf, &property_info)) {
        if (resolved != cf->prop->name) {
            zend_string_release(resolved);
        }
        return false;
    }

    /*
     * Consistency rule: a Union attribute declared directly on a property
     * whose native hint is a union must repeat the hint's type-hints exactly;
     * a mismatch is a malformed model and throws InvalidBaseModelException
     * once per field compile.
     */
    if (!cf->untyped && hint_requires_union_match(type) && cf->constraints != NULL) {
        for (uint32_t i = 0; i < cf->constraints_count; i++) {
            if (cf->constraints[i].validate == as_validate_Union_scalar && !as_check_union_matches_hint(&cf->constraints[i].instance, type, cf->declaring_ce, cf->prop->name)) {
                if (resolved != cf->prop->name) {
                    zend_string_release(resolved);
                }
                return false;
            }
        }
    }

    /*
     * Type-hint compatibility of the constraints: a constraint declared on a
     * property whose hint can never hold a value it checks is a malformed
     * model, exactly like a constraint with unsatisfiable arguments.
     */
    if (!cf->untyped && !as_check_constraint_type_hints(cf)) {
        if (resolved != cf->prop->name) {
            zend_string_release(resolved);
        }
        return false;
    }

    /*
     * #[Sensitive] marks the field: toDict() omits it unless includeSensitive
     * is passed, and the {value} error placeholder renders
     * AS_SENSITIVE_VALUE_MASK instead of the raw value. #[NoSerialize] marks a
     * field for omission unless includeNoSerialize is enabled. Presence-only
     * checks, resolved once per field compile.
     */
    if (cf->prop->attributes != NULL) {
        cf->sensitive = zend_get_attribute_str(cf->prop->attributes, "attributes\\strictify\\fields\\sensitive", sizeof("attributes\\strictify\\fields\\sensitive") - 1) != NULL;
        cf->no_serialize = zend_get_attribute_str(cf->prop->attributes, "attributes\\strictify\\fields\\noserialize", sizeof("attributes\\strictify\\fields\\noserialize") - 1) != NULL;
    }

    // The plan owns one reference to a stable string
    cf->name = (resolved == cf->prop->name) ? zend_string_copy(cf->prop->name) : resolved;

    cf->has_default = has_property_default_value(&property_info);

    zend_string *property_name = as_to_pascal_case(cf->prop->name);
    zend_string *method_name = zend_strpprintf(0, "preprocess%s", ZSTR_VAL(property_name));
    cf->preprocess_method = zend_string_tolower(method_name);
    zend_string_release(method_name);
    zend_string_release(property_name);

    zend_function *preprocess = zend_hash_find_ptr(&cf->declaring_ce->function_table, cf->preprocess_method);
    if (preprocess == NULL || (preprocess->common.fn_flags & (ZEND_ACC_PRIVATE | ZEND_ACC_STATIC)) != 0) {
        zend_string_release(cf->preprocess_method);
        cf->preprocess_method = NULL;
    }

    return true;
}

as_compiled_model *as_get_root_compiled_model(zval *model)
{
    zend_class_entry *ce = Z_OBJCE_P(model);
    as_class_plans *plans = get_class_plans(ce);

    // An existing root compile is reused as-is
    for (uint32_t i = 0; i < 5; i++) {
        as_compiled_model *plan = plans->by_generator[i];
        if (plan != NULL && plan->is_root) {
            return plan;
        }
    }

    zval configs_obj;
    as_model_configs_properties properties;
    as_get_model_configs(&configs_obj, model, &properties, false);
    if (UNEXPECTED(EG(exception) != NULL)) {
        return NULL;
    }

    const uint32_t index = generator_index(properties.alias_generator);

    as_compiled_model *plan = plans->by_generator[index];
    if (plan == NULL) {
        plan = compile_plan_skeleton(ce, properties.alias_generator);
        plans->by_generator[index] = plan;
    }

    plan->is_root = true;
    plan->configs = properties;
    plan->hooks_overridden = as_model_overrides_hooks(ce);

    return plan;
}

/* =========================================================================
 * Runtime
 * ========================================================================= */

static zend_always_inline bool as_is_trim_char(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\0' || c == '\x0B';
}

/*
 * Applies the ModelConfigs string normalizations (stripWhitespace,
 * strToLower, strToUpper) to a string value, in that order, so strToUpper
 * wins when both case flags are set. Returns a freshly allocated
 * zend_string the caller owns.
 */
zend_string *as_apply_string_transforms(zend_string *str, const as_model_configs_properties *properties)
{
    zend_string *out = zend_string_copy(str);

    if (properties->strip_whitespace) {
        const char *val = ZSTR_VAL(out);
        const size_t len = ZSTR_LEN(out);
        size_t start = 0;
        size_t end = len;

        while (start < end && as_is_trim_char(val[start])) {
            start++;
        }
        while (end > start && as_is_trim_char(val[end - 1])) {
            end--;
        }

        if (start > 0 || end < len) {
            zend_string *trimmed = zend_string_init(val + start, end - start, 0);
            zend_string_release(out);
            out = trimmed;
        }
    }

    if (properties->str_to_lower) {
        zend_string *lowered = zend_string_tolower(out);
        zend_string_release(out);
        out = lowered;
    }

    if (properties->str_to_upper) {
        zend_string *uppered = zend_string_toupper(out);
        zend_string_release(out);
        out = uppered;
    }

    return out;
}

/*
 * Normalizes a raw string value in place (the same ownership the loose-mode
 * coercions use) when the property's native hint accepts strings. Values of
 * any other type, and strings bound for non-string hints (e.g. DateTime
 * coercion), are left untouched.
 */
static void as_transform_field_value(as_compiled_field *cf, as_field *field, const as_model_configs_properties *properties)
{
    if (!(properties->strip_whitespace || properties->str_to_lower || properties->str_to_upper)) {
        return;
    }

    if (Z_TYPE_P(field->value) != IS_STRING) {
        return;
    }

    if (!cf->untyped && !(cf->contains_code & (1u << IS_STRING))) {
        return;
    }

    zend_string *transformed = as_apply_string_transforms(Z_STR_P(field->value), properties);
    zval_ptr_dtor(field->value);
    ZVAL_STR(field->value, transformed);
}

static bool as_preprocess_field_value(zval *model, as_compiled_field *cf, as_field *field)
{
    if (cf->preprocess_method == NULL) {
        return true;
    }

    zval result;
    ZVAL_UNDEF(&result);
    zend_call_method_with_1_params(Z_OBJ_P(model), Z_OBJCE_P(model), NULL, ZSTR_VAL(cf->preprocess_method), &result, field->value);

    if (UNEXPECTED(EG(exception) != NULL)) {
        if (Z_TYPE(result) != IS_UNDEF) {
            zval_ptr_dtor(&result);
        }
        return false;
    }

    zval_ptr_dtor(field->value);
    ZVAL_COPY_VALUE(field->value, &result);

    return true;
}

/*
 * ModelConfigs extra: 'forbid' reports every input key that resolves to no
 * property of the model. 'allow' stores unknown keys as dynamic properties
 * on the model instance; the auto-resolved 'allow' only happens for classes
 * marked #[AllowDynamicProperties], so the write does not hit the PHP 8.2+
 * dynamic-property deprecation. 'ignore' drops unknown keys.
 *
 * A null extra is resolved here, per model class: 'allow' when the class is
 * marked #[AllowDynamicProperties] (the flag is inherited by child classes),
 * 'ignore' otherwise. Each model validates with its own class's configs, so
 * a non-null extra of the enclosing model never applies to nested models.
 */
static void as_check_extra_fields(zval *raw_data, zval *model, as_compiled_model *plan, const as_model_configs_properties *properties, zend_string *parent_path, zval *errors)
{
    zend_class_entry *ce = Z_OBJCE_P(model);

    char extra = properties->extra;
    if (extra == '\0') {
        extra = (ce->ce_flags & ZEND_ACC_ALLOW_DYNAMIC_PROPERTIES) ? AS_ALLOW : AS_IGNORE;
    }

    if (extra != AS_FORBID && extra != AS_ALLOW) {
        return;
    }

    zend_string *key;
    zend_ulong idx;
    zval *entry;

    ZEND_HASH_FOREACH_KEY_VAL(Z_ARRVAL_P(raw_data), idx, key, entry)
    {
        bool known = false;

        if (key != NULL) {
            for (uint32_t i = 0; i < plan->count; i++) {
                if (plan->fields[i].name != NULL && zend_string_equals(plan->fields[i].name, key)) {
                    known = true;
                    break;
                }
            }
        }

        if (known) {
            continue;
        }

        if (extra == AS_ALLOW) {
            // Integer keys have no property name, and a key naming a declared
            // property (reachable when an alias generator renamed the expected
            // key) is not a dynamic property: skip both
            if (key == NULL || zend_hash_exists(&ce->properties_info, key)) {
                continue;
            }

            zend_update_property(ce, Z_OBJ_P(model), ZSTR_VAL(key), ZSTR_LEN(key), entry);
            if (UNEXPECTED(EG(exception) != NULL)) {
                return;
            }
            continue;
        }

        if (key == NULL) {
            // Integer keys can never be field names: report under their
            // numeric path segment
            zend_string *num_key = zend_long_to_str((zend_long)idx);
            as_add_extra_field_error(num_key, entry, parent_path, errors);
            zend_string_release(num_key);
        } else {
            as_add_extra_field_error(key, entry, parent_path, errors);
        }

        if (properties->stop_first_error) {
            return;
        }
    }
    ZEND_HASH_FOREACH_END();
}

/*
 * Compiles every slot of a plan up front. Field names, constraint instances
 * and the cross-field rules (two properties resolving to the same input key)
 * must be resolved the same way for every run, whatever the payload makes
 * the validation loop reach first.
 */
static bool compile_plan_fields(as_compiled_model *plan)
{
    for (uint32_t i = 0; i < plan->count; i++) {
        if (plan->fields[i].name == NULL && !compile_field(&plan->fields[i], plan)) {
            return false;
        }
    }

    return true;
}

/* Releases the per-field value copy (payload or container) once the field
 * has been written or skipped. */
static zend_always_inline void release_owned_value(zval *value)
{
    zval_ptr_dtor(value);
    ZVAL_UNDEF(value);
}

static bool as_validate_model_body(zval *raw_data, zval *model, as_model_configs_properties *properties, zval *errors, zend_string *parent_path)
{
    ZEND_ASSERT(Z_TYPE_P(raw_data) == IS_ARRAY);
    ZEND_ASSERT(Z_TYPE_P(errors) == IS_ARRAY);

    zend_class_entry *ce = Z_OBJCE_P(model);
    as_class_plans *plans = get_class_plans(ce);

    // The nested lookup reuses the root's slot when the generator
    // matches: the baked field names are identical
    const uint32_t index = generator_index(properties->alias_generator);
    as_compiled_model *plan = plans->by_generator[index];
    if (plan == NULL) {
        plan = compile_plan_skeleton(ce, properties->alias_generator);
        plans->by_generator[index] = plan;
    }

    if (!compile_plan_fields(plan)) {
        return false;
    }

    for (uint32_t i = 0; i < plan->count; i++) {
        as_compiled_field *cf = &plan->fields[i];

        if (cf->name == NULL) {
            if (!compile_field(cf, plan)) {
                return false;
            }
        }

        // field->parent keeps the parent-excludes-own-name invariant:
        // error paths and the nested recursion compose the full dot
        // path only where it is needed
        as_field field = {
            .parent = parent_path,
            .name = cf->name,
        };

        /* A value the run's container supplies for this property, owned
         * here until the field is written: the raw payload always wins, so a
         * service is only asked for when the payload has no entry. */
        zval resolved;
        ZVAL_UNDEF(&resolved);
        bool from_container = false;

        /* The payload belongs to the caller: a loose coercion or a string
         * normalization rewrites the value in place, and the array it was
         * read from may be an immutable literal shared with every other
         * execution of the same expression. Validate on a copy. */
        zval *found = zend_hash_find(Z_ARRVAL_P(raw_data), cf->name);
        if (found != NULL && Z_TYPE_P(found) != IS_UNDEF) {
            ZVAL_COPY(&resolved, found);
            field.value = &resolved;
        } else {
            const as_container_result fetched = as_container_fetch_property(cf, &resolved);
            if (UNEXPECTED(fetched == AS_CONTAINER_FAILED)) {
                return false;
            }

            if (fetched == AS_CONTAINER_FOUND) {
                field.value = &resolved;
                from_container = true;
            }
        }

        as_property_info property_info = {
            .model = model,
            .model_ce = cf->declaring_ce,
            .property = cf->prop,
        };

        /* The payload always wins: a dependency attribute provides the value
         * only when the payload omits the key, exactly like a definition. */
        for (uint32_t c = 0; c < cf->constraints_count; c++) {
            as_compiled_constraint *compiled = &cf->constraints[c];
            if (!compiled->dependency || (found != NULL && Z_TYPE_P(found) != IS_UNDEF)) {
                continue;
            }

            const as_dependency_result resolution = as_resolve_dependency_constraint(&compiled->instance, &field, &property_info, &resolved);
            if (resolution == AS_DEPENDENCY_FAILED) {
                release_owned_value(&resolved);
                return false;
            }
            if (resolution == AS_DEPENDENCY_FOUND) {
                from_container = true;
            }
        }

        if (field.value == NULL || Z_TYPE_P(field.value) == IS_UNDEF) {
            if (cf->has_default) {
                continue;
            }

            as_add_field_error_with_prefix(AS_ERROR_REQUIRED, &field, &property_info, errors);
            if (properties->stop_first_error) {
                return false;
            }
            continue;
        }

        // String normalization and field preprocessing run before the type
        // check. A value the container resolved is already the value it means
        // to hand over, so it is left untouched.
        if (!from_container) {
            as_transform_field_value(cf, &field, properties);
            if (!as_preprocess_field_value(model, cf, &field)) {
                release_owned_value(&resolved);
                return false;
            }
        }

        const bool is_valid = as_validate_compiled_type_hint(&field, cf, &property_info, properties, errors);

        if (!is_valid) {
            release_owned_value(&resolved);
            if (properties->stop_first_error) {
                return false;
            }
            continue;
        }

        /* Constraints run on the (possibly coerced) value; a failing
         * constraint keeps the value out of the model. Every declared
         * constraint reports its own error unless stopFirstError
         * aborts the run.
         *
         * null is not a constrained value: a nullable property accepts it
         * (the type check above already passed it), exactly like a missing
         * key backed by a null default. Running the constraints on null
         * would make ?T properties impossible to leave empty. */
        if (cf->constraints_count > 0 && Z_TYPE_P(field.value) != IS_NULL) {
            bool constraints_valid = true;

            for (uint32_t c = 0; c < cf->constraints_count; c++) {
                as_compiled_constraint *compiled = &cf->constraints[c];
                if (compiled->validate == NULL) {
                    continue;
                }
                if (!compiled->validate(&compiled->instance, &field, &property_info, errors)) {
                    constraints_valid = false;
                    if (properties->stop_first_error) {
                        release_owned_value(&resolved);
                        return false;
                    }
                }

                /* A constraint may throw instead of reporting an error
                 * (for example a throwing userland constraint): let the
                 * exception propagate. */
                if (UNEXPECTED(EG(exception) != NULL)) {
                    release_owned_value(&resolved);
                    return false;
                }
            }

            if (!constraints_valid) {
                release_owned_value(&resolved);
                continue;
            }
        }

#if PHP_VERSION_ID >= 80400
        /* PHP 8.4 property hooks must not be bypassed: hooked properties go
         * through the standard write path so the set hook runs. Virtual
         * (get-only) hooks have no backing store and cannot be written. */
        if (cf->prop->hooks != NULL) {
            if (cf->prop->offset != ZEND_VIRTUAL_PROPERTY_OFFSET) {
                zend_update_property(ce, Z_OBJ_P(model), ZSTR_VAL(cf->prop->name), ZSTR_LEN(cf->prop->name), field.value);
                if (cf->has_default) {
                    as_base_model_mark_property_set(model, cf->prop);
                }
                release_owned_value(&resolved);
                if (UNEXPECTED(EG(exception) != NULL)) {
                    return false;
                }
            } else {
                release_owned_value(&resolved);
            }
            continue;
        }
#endif

        /* Readonly properties go through the standard write path so
         * PHP's readonly checks run: the direct offset write below
         * would bypass them and silently overwrite readonly state. */
        if (cf->prop->flags & ZEND_ACC_READONLY) {
            zend_update_property(ce, Z_OBJ_P(model), ZSTR_VAL(cf->prop->name), ZSTR_LEN(cf->prop->name), field.value);
            if (cf->has_default) {
                as_base_model_mark_property_set(model, cf->prop);
            }
            release_owned_value(&resolved);
            if (UNEXPECTED(EG(exception) != NULL)) {
                return false;
            }
            continue;
        }

        // Direct offset write: the value is already of the declared
        // type, so the property name lookup and the type
        // re-verification of zend_update_property() are redundant
        zval *property_slot = OBJ_PROP(Z_OBJ_P(model), cf->prop->offset);
        zval_ptr_dtor(property_slot);
        ZVAL_COPY(property_slot, field.value);
        if (cf->has_default) {
            as_base_model_mark_property_set(model, cf->prop);
        }
        release_owned_value(&resolved);
    }

    as_check_extra_fields(raw_data, model, plan, properties, parent_path, errors);

    return zend_hash_num_elements(Z_ARRVAL_P(errors)) == 0;
}

/*
 * Entry point with the nesting guard: nested models and nested array shapes
 * re-enter here, and each level consumes C stack. Past the limit the run
 * stops with a catchable exception instead of overflowing the stack, which
 * would take the whole process down. The limit is the default one unless the
 * validate()/call() call that started the run passed its own $maxDepth.
 */
bool as_compiled_validate_model(zval *raw_data, zval *model, as_model_configs_properties *properties, zval *errors, zend_string *parent_path)
{
    const uint32_t limit = AS_G(validation_depth_limit);

    if (UNEXPECTED(AS_G(validation_depth) >= limit)) {
        zend_throw_exception_ex(class_AS_Exceptions_MaxDepthException, 0, "Maximum validation nesting depth of %u exceeded: the payload nests models or arrays too deeply.", limit);
        return false;
    }

    AS_G(validation_depth)++;
    bool result = as_validate_model_body(raw_data, model, properties, errors, parent_path);
    AS_G(validation_depth)--;

    return result;
}

/*
 * Serializes a single value for toDict(): in json mode DateTimeInterface ->
 * string and enums -> backing value (case name for pure enums), in php
 * mode both are copied as-is; BaseModel -> recursive dict, array -> recurse
 * into elements, else copy in php mode and convert to its json form
 * otherwise. include_sensitive, include_nulls, include_no_serialize,
 * include_unset, use_alias and mode propagate into nested models and arrays.
 * depth counts the recursion, so a cyclic graph stops with MaxDepthException
 * instead of exhausting the stack.
 */
static bool
as_model_to_dict_with_generator(zval *model, char generator, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, uint32_t depth, zval *return_value);
static void
as_serialize_dynamic_properties(zval *model, char generator, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, uint32_t depth, zval *result);
static bool as_serialize_value(
    zval *value, char generator, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, as_compiled_field *cf, uint32_t depth, zval *out
);

/*
 * Guards one level of the serialization walk. The limit is the one
 * validate() uses: a graph too deep to serialize is as fatal as a payload
 * too deep to validate.
 */
static bool as_serialization_too_deep(uint32_t depth)
{
    const uint32_t limit = AS_G(validation_depth_limit);

    if (depth < limit) {
        return false;
    }

    zend_throw_exception_ex(class_AS_Exceptions_MaxDepthException, 0, "Maximum serialization nesting depth of %u exceeded: the payload nests models or arrays too deeply.", limit);
    return true;
}

/*
 * Rejects a value json_encode() cannot represent. In php mode the same value
 * is copied untouched, so the message names the escape hatch.
 */
static bool as_add_to_dict_value_error(const char *what)
{
    zend_throw_exception_ex(zend_ce_value_error, 0, "BaseModel::toDict(): %s is not representable in \"json\" mode, use mode: \"php\" to keep it.", what);
    return false;
}

/*
 * Copies the public properties of a plain object into $out, recursed for
 * json mode. A mangled key (leading NUL byte) belongs to a private or
 * protected property, which get_object_vars() from an unrelated scope does
 * not see either. Null properties follow include_nulls, like a model's.
 */
static bool
as_serialize_public_properties(zval *object, char generator, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, uint32_t depth, zval *out)
{
    HashTable *properties = zend_std_get_properties(Z_OBJ_P(object));

    array_init(out);

    if (properties == NULL) {
        return true;
    }

    zend_string *key;
    zval *element;
    ZEND_HASH_FOREACH_STR_KEY_VAL(properties, key, element)
    {
        if (key == NULL || ZSTR_VAL(key)[0] == '\0' || Z_TYPE_P(element) == IS_UNDEF) {
            continue;
        }

        if (!include_nulls && Z_TYPE_P(element) == IS_NULL) {
            continue;
        }

        zval serialized;
        if (!as_serialize_value(element, generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, NULL, depth + 1, &serialized)) {
            zval_ptr_dtor(out);
            return false;
        }
        zend_hash_update(Z_ARRVAL_P(out), key, &serialized);
    }
    ZEND_HASH_FOREACH_END();

    return true;
}

/*
 * Formats a DateTimeInterface for json mode with the #[DateTime] constraint
 * of the owning property when it declares one. The declared timezone is
 * applied to the object the engine's setTimezone() returns, and a mutable
 * DateTime (same object back) has its own timezone restored afterwards, so
 * the model's value is never left mutated.
 */
static bool as_serialize_datetime(zval *value, as_compiled_field *cf, zval *out)
{
    zend_string *fmt_str = NULL;
    zval tz_copy;
    ZVAL_UNDEF(&tz_copy);

    if (cf != NULL) {
        for (uint32_t c = 0; c < cf->constraints_count; c++) {
            zval *inst = &cf->constraints[c].instance;
            if (Z_TYPE_P(inst) == IS_OBJECT && instanceof_function(Z_OBJCE_P(inst), AS_Fields_Constraints_DateTime_ce)) {
                zval rv;
                zval *fmt = zend_read_property(Z_OBJCE_P(inst), Z_OBJ_P(inst), "format", sizeof("format") - 1, false, &rv);
                if (Z_TYPE_P(fmt) == IS_STRING) {
                    fmt_str = Z_STR_P(fmt);
                }
                zend_property_info *tz_prop = zend_hash_str_find_ptr(&AS_Fields_Constraints_DateTime_ce->properties_info, "timezone_obj", sizeof("timezone_obj") - 1);
                if (tz_prop != NULL) {
                    zval *tz = OBJ_PROP(Z_OBJ_P(inst), tz_prop->offset);
                    if (Z_TYPE_P(tz) == IS_OBJECT) {
                        ZVAL_COPY(&tz_copy, tz);
                    }
                }
                break;
            }
        }
    }

    // The constraint's default format is a parse format; use ISO 8601 for output then
    zend_string *out_format;
    if (fmt_str != NULL && !(ZSTR_LEN(fmt_str) == 13 && memcmp(ZSTR_VAL(fmt_str), "X-m-d\\TH:i:sP", 13) == 0)) {
        out_format = zend_string_copy(fmt_str);
    } else {
        out_format = zend_string_init("Y-m-d\\TH:i:sP", sizeof("Y-m-d\\TH:i:sP") - 1, 0);
    }

    zval *formatted_from = value;
    zval adjusted, orig_tz;
    ZVAL_UNDEF(&adjusted);
    ZVAL_UNDEF(&orig_tz);
    bool restore = false;

    if (Z_TYPE(tz_copy) == IS_OBJECT) {
        zval get_ret;
        ZVAL_UNDEF(&get_ret);
        zend_call_method_with_0_params(Z_OBJ_P(value), Z_OBJCE_P(value), NULL, "gettimezone", &get_ret);
        if (UNEXPECTED(EG(exception) != NULL)) {
            zval_ptr_dtor(&get_ret);
            zval_ptr_dtor(&tz_copy);
            zend_string_release(out_format);
            return false;
        }
        if (Z_TYPE(get_ret) == IS_OBJECT) {
            ZVAL_COPY_VALUE(&orig_tz, &get_ret);
        } else {
            zval_ptr_dtor(&get_ret);
        }

        zval set_ret;
        ZVAL_UNDEF(&set_ret);
        zend_call_method_with_1_params(Z_OBJ_P(value), Z_OBJCE_P(value), NULL, "settimezone", &set_ret, &tz_copy);
        zval_ptr_dtor(&tz_copy);
        if (UNEXPECTED(EG(exception) != NULL)) {
            zval_ptr_dtor(&set_ret);
            zval_ptr_dtor(&orig_tz);
            zend_string_release(out_format);
            return false;
        }

        if (Z_TYPE(set_ret) == IS_OBJECT) {
            /* A mutable DateTime returns itself and is restored below; an
             * immutable one returns the converted copy to format instead. */
            restore = Z_OBJ(set_ret) == Z_OBJ_P(value);
            ZVAL_COPY_VALUE(&adjusted, &set_ret);
            formatted_from = &adjusted;
        } else {
            zval_ptr_dtor(&set_ret);
            zval_ptr_dtor(&orig_tz);
            ZVAL_UNDEF(&orig_tz);
        }
    }

    zval format_arg, formatted;
    ZVAL_UNDEF(&formatted);
    /* The zval owns the format string from here on: its dtor releases it. */
    ZVAL_STR(&format_arg, out_format);
    zend_call_method_with_1_params(Z_OBJ_P(formatted_from), Z_OBJCE_P(formatted_from), NULL, "format", &formatted, &format_arg);
    zval_ptr_dtor(&format_arg);
    if (Z_TYPE(adjusted) == IS_OBJECT) {
        zval_ptr_dtor(&adjusted);
    }

    if (restore && Z_TYPE(orig_tz) == IS_OBJECT) {
        zval restore_ret;
        ZVAL_UNDEF(&restore_ret);
        zend_call_method_with_1_params(Z_OBJ_P(value), Z_OBJCE_P(value), NULL, "settimezone", &restore_ret, &orig_tz);
        zval_ptr_dtor(&restore_ret);
    }
    zval_ptr_dtor(&orig_tz);

    if (UNEXPECTED(EG(exception) != NULL)) {
        zval_ptr_dtor(&formatted);
        return false;
    }

    ZVAL_COPY_VALUE(out, &formatted);
    return true;
}

static bool
as_serialize_value(zval *value, char generator, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, as_compiled_field *cf, uint32_t depth, zval *out)
{
    if (UNEXPECTED(as_serialization_too_deep(depth))) {
        return false;
    }

    if (mode_json && Z_TYPE_P(value) == IS_OBJECT && instanceof_function(Z_OBJCE_P(value), datetime_interface_ce)) {
        return as_serialize_datetime(value, cf, out);
    }

    if (mode_json && Z_TYPE_P(value) == IS_OBJECT && (Z_OBJCE_P(value)->ce_flags & ZEND_ACC_ENUM) != 0) {
        zend_class_entry *enum_ce = Z_OBJCE_P(value);
        zval rv;
        zval *backing;
        if (enum_ce->enum_backing_type != IS_UNDEF) {
            backing = zend_read_property(enum_ce, Z_OBJ_P(value), "value", sizeof("value") - 1, false, &rv);
        } else {
            backing = zend_read_property(enum_ce, Z_OBJ_P(value), "name", sizeof("name") - 1, false, &rv);
        }
        ZVAL_COPY(out, backing);
        return true;
    }

    if (Z_TYPE_P(value) == IS_OBJECT && instanceof_function(Z_OBJCE_P(value), AS_BaseModel_ce)) {
        // Match validate(): a nested model serializes with its own
        // aliasGenerator only (inherited at most from a parent class), never
        // the enclosing model's; with use_alias off no generator applies
        as_model_configs_properties nested_props;
        zval nested_configs_obj;
        as_get_model_configs(&nested_configs_obj, value, &nested_props, false);
        if (UNEXPECTED(EG(exception) != NULL)) {
            return false;
        }
        char nested_generator = use_alias ? nested_props.alias_generator : false;
        return as_model_to_dict_with_generator(value, nested_generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, depth + 1, out);
    }

    if (Z_TYPE_P(value) == IS_ARRAY) {
        array_init(out);
        zend_string *key;
        zend_ulong idx;
        zval *el;
        ZEND_HASH_FOREACH_KEY_VAL(Z_ARRVAL_P(value), idx, key, el)
        {
            zval serialized;
            // The owning property travels along, so its #[DateTime] format
            // and timezone reach the dates of a list
            if (!as_serialize_value(el, generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, cf, depth + 1, &serialized)) {
                zval_ptr_dtor(out);
                return false;
            }
            if (key != NULL) {
                zend_hash_update(Z_ARRVAL_P(out), key, &serialized);
            } else {
                zend_hash_index_update(Z_ARRVAL_P(out), idx, &serialized);
            }
        }
        ZEND_HASH_FOREACH_END();
        return true;
    }

    if (!mode_json) {
        ZVAL_COPY(out, value);
        return true;
    }

    /* json mode: a value json_encode() cannot represent is rejected rather
     * than returned in a dict the caller cannot encode */
    if (Z_TYPE_P(value) == IS_DOUBLE && !zend_finite(Z_DVAL_P(value))) {
        const double number = Z_DVAL_P(value);
        return as_add_to_dict_value_error(zend_isnan(number) ? "NAN" : (number > 0 ? "INF" : "-INF"));
    }

    if (Z_TYPE_P(value) == IS_RESOURCE) {
        return as_add_to_dict_value_error("a resource");
    }

    if (Z_TYPE_P(value) == IS_OBJECT) {
        zend_object *object = Z_OBJ_P(value);
        zend_class_entry *object_ce = object->ce;

        if (object_ce == zend_ce_closure) {
            return as_add_to_dict_value_error("a closure");
        }

        if (instanceof_function(object_ce, php_json_serializable_ce)) {
            zval serialized;
            ZVAL_UNDEF(&serialized);
            zend_call_method_with_0_params(object, object_ce, NULL, "jsonserialize", &serialized);
            if (UNEXPECTED(EG(exception) != NULL)) {
                zval_ptr_dtor(&serialized);
                return false;
            }
            const bool result = as_serialize_value(&serialized, generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, NULL, depth + 1, out);
            zval_ptr_dtor(&serialized);
            return result;
        }

        if (instanceof_function(object_ce, zend_ce_stringable)) {
            zval as_string;
            ZVAL_UNDEF(&as_string);
            zend_call_method_with_0_params(object, object_ce, NULL, "__tostring", &as_string);
            if (UNEXPECTED(EG(exception) != NULL)) {
                zval_ptr_dtor(&as_string);
                return false;
            }
            if (Z_TYPE(as_string) != IS_STRING) {
                zval_ptr_dtor(&as_string);
                ZVAL_EMPTY_STRING(out);
                return true;
            }
            ZVAL_COPY_VALUE(out, &as_string);
            return true;
        }

        // Any other object has no dict contract of its own: its public
        // properties are recursed so the result stays json-ready
        return as_serialize_public_properties(value, generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, depth, out);
    }

    ZVAL_COPY(out, value);
    return true;
}

/*
 * Serializes the model's public properties into an array. Keys are the
 * resolved field names (Alias / aliasGenerator) when use_alias is set,
 * matching what validate() expects as input, and the raw property names
 * otherwise. Uninitialized typed properties are skipped, and so are
 * #[Sensitive] properties unless include_sensitive is set (then their
 * real values are serialized), null values unless include_nulls is set,
 * and properties the payload omitted (still holding their class default)
 * unless include_unset is set. In json mode DateTimeInterface values are
 * formatted as strings and enums become their backing value; in php mode
 * both are kept as-is. Nested BaseModel values recurse under the
 * appropriate generator. Dynamic properties (ModelConfigs extra: 'allow')
 * follow the declared ones under their own name: they carry no #[Alias]
 * and can never be #[Sensitive]. Arrays keep their null elements, so a
 * list keeps its shape.
 */
static bool
as_model_to_dict_with_generator(zval *model, char generator, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, uint32_t depth, zval *return_value)
{
    zend_class_entry *ce = Z_OBJCE_P(model);
    as_class_plans *plans = get_class_plans(ce);

    if (UNEXPECTED(as_serialization_too_deep(depth))) {
        return false;
    }

    const uint32_t index = generator_index(generator);
    as_compiled_model *plan = plans->by_generator[index];
    if (plan == NULL) {
        plan = compile_plan_skeleton(ce, generator);
        plans->by_generator[index] = plan;
    }

    if (!compile_plan_fields(plan)) {
        return false;
    }

    array_init(return_value);

    for (uint32_t i = 0; i < plan->count; i++) {
        as_compiled_field *cf = &plan->fields[i];

        if (cf->name == NULL) {
            if (!compile_field(cf, plan)) {
                return false;
            }
        }

        // #[Sensitive] fields are omitted unless explicitly requested
        if (cf->sensitive && !include_sensitive) {
            continue;
        }

        if (cf->no_serialize && !include_no_serialize) {
            continue;
        }

        // Properties with a class default that the payload omitted (still
        // holding that default) are dropped unless include_unset is set.
        // Required properties need no check: validation fails when the payload
        // omits them, so a hydrated model always has them set, and an
        // unhydrated one is caught by the IS_UNDEF check below.
        if (!include_unset && cf->has_default && !as_base_model_is_property_set(model, cf->prop)) {
            continue;
        }

#if PHP_VERSION_ID >= 80400
        zval *slot;
        if (cf->prop->hooks != NULL) {
            // Hooked (incl. virtual) properties must be read through the
            // engine so the get hook runs; virtual slots have no backing
            // store, so the raw offset must not be dereferenced
            zval rv;
            slot = zend_read_property(ce, Z_OBJ_P(model), ZSTR_VAL(cf->prop->name), ZSTR_LEN(cf->prop->name), 1, &rv);
        } else {
            slot = OBJ_PROP(Z_OBJ_P(model), cf->prop->offset);
        }
#else
        zval *slot = OBJ_PROP(Z_OBJ_P(model), cf->prop->offset);
#endif
        if (Z_TYPE_P(slot) == IS_UNDEF) {
            continue;
        }

        // Null values are dropped unless requested, like a #[Sensitive] field
        if (!include_nulls && Z_TYPE_P(slot) == IS_NULL) {
            continue;
        }

        zval serialized;
        if (!as_serialize_value(slot, generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, cf, depth + 1, &serialized)) {
            return false;
        }
        zend_hash_update(Z_ARRVAL_P(return_value), use_alias ? cf->name : cf->prop->name, &serialized);
    }

    as_serialize_dynamic_properties(model, generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, depth, return_value);

    return true;
}

/*
 * Appends the initialized dynamic properties the compiled plan cannot see
 * (ModelConfigs extra: 'allow'). A declared property is skipped by name, so
 * an aliased or sensitive one keeps the key it was emitted under or stays
 * omitted; a mangled key belongs to a private or protected property.
 */
static void
as_serialize_dynamic_properties(zval *model, char generator, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, uint32_t depth, zval *result)
{
    HashTable *properties = zend_std_get_properties(Z_OBJ_P(model));

    if (properties == NULL) {
        return;
    }

    zend_string *key;
    zval *value;
    ZEND_HASH_FOREACH_STR_KEY_VAL(properties, key, value)
    {
        if (key == NULL || ZSTR_VAL(key)[0] == '\0' || Z_TYPE_P(value) == IS_UNDEF) {
            continue;
        }

        if (!include_nulls && Z_TYPE_P(value) == IS_NULL) {
            continue;
        }

        if (zend_hash_exists(&Z_OBJCE_P(model)->properties_info, key) || zend_hash_exists(Z_ARRVAL_P(result), key)) {
            continue;
        }

        zval serialized;
        if (!as_serialize_value(value, generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, NULL, depth + 1, &serialized)) {
            return;
        }
        zend_hash_update(Z_ARRVAL_P(result), key, &serialized);
    }
    ZEND_HASH_FOREACH_END();
}

bool as_compiled_model_to_dict(zval *model, bool include_sensitive, bool include_nulls, bool include_no_serialize, bool include_unset, bool use_alias, bool mode_json, zval *return_value)
{
    as_compiled_model *plan = as_get_root_compiled_model(model);
    if (UNEXPECTED(plan == NULL)) {
        return false;
    }

    char generator = use_alias ? plan->generator : false;
    return as_model_to_dict_with_generator(model, generator, include_sensitive, include_nulls, include_no_serialize, include_unset, use_alias, mode_json, 0, return_value);
}
