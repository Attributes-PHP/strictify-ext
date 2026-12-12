#include "as_error_messages.h"
#include "as_type_names.h"
#include "as_wrappers.h"
#include "../as_globals.h"
#include "../fields/as_error_message.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include "Zend/zend_compile.h"
#include "Zend/zend_enum.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_hash.h"
#include "Zend/zend_interfaces.h"
#include "Zend/zend_operators.h"
#include "Zend/zend_string.h"
#include "Zend/zend_types.h"
#include <stddef.h>
#include <string.h>

const char *as_default_error_type_messages[] = {
    [AS_ERROR_REQUIRED] = "Field is required",
    [AS_ERROR_TYPE] = "Must be {expected}",
    [AS_ERROR_ALPHA_DASH] = "Must only contain letters, numbers, dashes and underscores",
    [AS_ERROR_ALPHA_DASH_TYPE] = "Must be a string containing only letters, numbers, dashes and underscores",
    [AS_ERROR_ASCII] = "Must only contain ASCII characters",
    [AS_ERROR_ASCII_TYPE] = "Must be a string containing only ASCII characters",
    [AS_ERROR_BETWEEN] = "Must be between {expected}",
    [AS_ERROR_BETWEEN_TYPE] = "Must be a number between {expected}",
    [AS_ERROR_CONTAINS] = "Must contain {expected}",
    [AS_ERROR_DATETIME] = "Must be a datetime in the format {expected}",
    [AS_ERROR_ENDS_WITH] = "Must end with one of: {expected}",
    [AS_ERROR_IN] = "Must be one of: {expected}",
    [AS_ERROR_MAX] = "Must be at most {expected}",
    [AS_ERROR_MIN] = "Must be at least {expected}",
    [AS_ERROR_MULTIPLE_OF] = "Must be a multiple of {expected}",
    [AS_ERROR_REGEX] = "Must match the pattern {expected}",
    [AS_ERROR_SIZE] = "Must have a size {expected}",
    [AS_ERROR_STARTS_WITH] = "Must start with one of: {expected}",
    [AS_ERROR_ULID] = "Must be a valid ULID",
    [AS_ERROR_UUID] = "Must be a valid UUID",
    [AS_ERROR_EMAIL] = "Must be a valid email address",
    [AS_ERROR_EMAIL_DOMAIN] = "Must be an email address on an allowed domain: {expected}",
    [AS_ERROR_URL] = "Must be a valid URL",
    [AS_ERROR_URL_PROTOCOL] = "Must be a URL using an allowed protocol: {expected}",
    [AS_ERROR_URL_DOMAIN] = "Must be a URL on an allowed domain: {expected}",
    [AS_ERROR_DOMAIN] = "Must be a valid domain name",
    [AS_ERROR_IP] = "Must be a valid {expected} address",
    [AS_ERROR_IBAN] = "Must be a valid IBAN",
    [AS_ERROR_ISBN] = "Must be a valid ISBN",
    [AS_ERROR_CREDIT_CARD] = "Must be a valid credit card number",
    [AS_ERROR_VERSION] = "Must be a valid version string",
    [AS_ERROR_MAC_ADDRESS] = "Must be a valid MAC address",
    [AS_ERROR_ALNUM] = "Must contain only letters and numbers",
    [AS_ERROR_ALPHA] = "Must contain only letters",
    [AS_ERROR_DIGIT] = "Must contain only digits",
    [AS_ERROR_XDIGIT] = "Must contain only hexadecimal digits",
    [AS_ERROR_SLUG] = "Must be a valid slug",
    [AS_ERROR_BASE64] = "Must be valid base64",
    [AS_ERROR_JSON] = "Must be valid JSON",
    [AS_ERROR_HEX_RGB_COLOR] = "Must be a valid hex RGB color",
    [AS_ERROR_EVEN] = "Must be an even number",
    [AS_ERROR_ODD] = "Must be an odd number",
    [AS_ERROR_POSITIVE] = "Must be a positive number",
    [AS_ERROR_NEGATIVE] = "Must be a negative number",
    [AS_ERROR_PRIME_NUMBER] = "Must be a prime number",
    [AS_ERROR_CONTAINS_ANY] = "Must contain at least one of: {expected}",
    [AS_ERROR_UNION] = "Must be {expected}",
    [AS_ERROR_SEQUENCE_KEYS] = "Must be a sequential list (keys 0, 1, 2, ...)",
    [AS_ERROR_UNIQUE_VALUES] = "Must contain only unique values",
    [AS_ERROR_EXTRA] = "Extra inputs are not permitted",
};

/*
 * Stable message keys, one per error type, handed to the translator registered
 * via ErrorTranslator::set() as its first argument, and the names the
 * #[ErrorMessage] attribute exposes: both read the same macro, so the
 * translator key and the attribute argument cannot drift. camelCase, like every
 * PHP-facing name in the extension. A custom #[ErrorMessage] value has no key:
 * the translator then receives null as key and the attribute value as the
 * message.
 */
const char *as_error_type_names[] = {
    /* extra inputs have no owning property, so no #[ErrorMessage] argument */
    [AS_ERROR_EXTRA] = "extra",
#define AS_ERROR_TYPE_NAME(c_name, error_type, str_name) [error_type] = str_name,
    AS_ERROR_MESSAGE_KEYS(AS_ERROR_TYPE_NAME)
#undef AS_ERROR_TYPE_NAME
};

/*
 * Per-property error rendering cache, keyed by the property info and
 * stored in the module globals (see as_globals.h): the ErrorMessage
 * attribute and the native type hint never change within a request, so
 * the templates and the {expected} string are resolved once per
 * property instead of on every reported error. Failed template
 * resolutions stay uncached so their errors keep firing.
 */
typedef struct {
    zend_string *templates[AS_ERROR_TYPE_COUNT]; // one per as_error_type, owned
    zend_string *expected;                       // {expected} from the native hint, owned
} as_property_error_templates;

static zend_always_inline void add_field_error_to_array(zval *errors_array, const char *error_message, size_t length);
static zend_always_inline void add_field_error(zval *errors, zend_string *field_name, const char *error_message, size_t length);
static zend_string *generate_type_name(const zend_type type);
static zend_class_entry *resolve_enum_ce(const zend_type type);
static zend_string *enum_case_label(zend_class_entry *ce, zend_object *case_obj);
static zend_always_inline zend_string *build_single_type_string(zend_type property_type);
static zend_always_inline void append_union_type_part(zend_string **result, uint32_t index, uint32_t total, const char *name, size_t name_len);
static uint32_t count_enum_type_parts(zend_class_entry *ce);
static uint32_t append_enum_type_parts(zend_string **result, uint32_t index, uint32_t total, zend_class_entry *ce);
static void error_templates_cache_dtor(zval *entry);
static as_property_error_templates *get_property_error_templates(as_property_info *property);
static zend_attribute *get_error_message_attribute(as_property_info *property);
static zend_always_inline bool attribute_argument_name_equals(const zend_string *name, const char *expected, size_t length);
static zend_string *resolve_error_template(as_error_type type, as_property_info *property);
static zend_string *get_custom_error_template(as_error_type type, as_property_info *property);
static zend_string *get_property_full_path(as_field *field);
static zend_string *replace_placeholders(const char *template, size_t length, as_field *field, as_property_info *prop_info, const zend_string *expected_override);

static zend_always_inline void add_field_error_to_array(zval *errors_array, const char *error_message, size_t length)
{
    zval error_msg;
    as_zval_stringl(&error_msg, error_message, length);
    as_hash_next_index_insert(Z_ARRVAL_P(errors_array), &error_msg);
}

static zend_always_inline void add_field_error(zval *errors, zend_string *field_name, const char *error_message, size_t length)
{
    ZEND_ASSERT(Z_TYPE_P(errors) == IS_ARRAY);

    zval *existing = as_hash_find(Z_ARRVAL_P(errors), field_name);
    ZEND_ASSERT(existing == NULL || Z_TYPE_P(existing) == IS_ARRAY);

    if (existing && Z_TYPE_P(existing) == IS_ARRAY) {
        add_field_error_to_array(existing, error_message, length);
    } else {
        zval error_array;
        ZVAL_ARR(&error_array, as_new_array(0));
        add_field_error_to_array(&error_array, error_message, length);
        as_hash_add(Z_ARRVAL_P(errors), field_name, &error_array);
    }
}

/*
 * Renders an intersection hint the way PHP writes it: every member fully
 * qualified and joined with "&", in declaration order. An intersection has
 * no "or" of its own: each member must match, so or-joining them would
 * describe a different type.
 */
/* ZEND_TYPE_LIST_FOREACH reads the list through a non-const pointer, so the
 * parameter cannot be const-qualified. */
static zend_string *build_intersection_string(zend_type_list *members)
{
    zend_string *result = NULL;
    zend_type *member;

    ZEND_TYPE_LIST_FOREACH(members, member)
    {
        if (ZEND_TYPE_IS_INTERSECTION(*member) || !ZEND_TYPE_HAS_NAME(*member)) {
            continue;
        }

        zend_string *name = generate_type_name(*member);

        if (result == NULL) {
            result = name;
            continue;
        }

        zend_string *joined = as_string_concat3(ZSTR_VAL(result), ZSTR_LEN(result), "&", 1, ZSTR_VAL(name), ZSTR_LEN(name));
        as_string_release(result);
        as_string_release(name);
        result = joined;
    }
    ZEND_TYPE_LIST_FOREACH_END();

    return result != NULL ? result : as_string_init("mixed", sizeof("mixed") - 1, 0);
}

static zend_string *generate_type_name(const zend_type type)
{
    if (ZEND_TYPE_IS_INTERSECTION(type)) {
        return build_intersection_string(ZEND_TYPE_LIST(type));
    }

    if (ZEND_TYPE_HAS_NAME(type)) {
        return as_string_copy(ZEND_TYPE_NAME(type));
    }

    uint32_t type_mask = ZEND_TYPE_PURE_MASK(type);
    const as_type_name *basic = as_type_name_for(type_mask);

    if (basic != NULL) {
        return as_string_init(basic->name, basic->length, 0);
    }

    return as_string_init("mixed", 5, 0);
}

/*
 * Resolves the class entry of a named type when it declares an enum; returns
 * NULL for anything else (plain classes, interfaces, unknown names).
 */
static zend_class_entry *resolve_enum_ce(const zend_type type)
{
    ZEND_ASSERT(ZEND_TYPE_HAS_NAME(type));

    zend_class_entry *ce = as_lookup_class_ex(ZEND_TYPE_NAME(type), NULL, ZEND_FETCH_CLASS_DEFAULT);
    if (ce == NULL || !(ce->ce_flags & ZEND_ACC_ENUM)) {
        return NULL;
    }

    return ce;
}

static zend_string *enum_case_label(zend_class_entry *ce, zend_object *case_obj)
{
    if (ce->enum_backing_type != IS_UNDEF) {
        return as_value_to_string(zend_enum_fetch_case_value(case_obj));
    }

    return as_value_to_string(zend_enum_fetch_case_name(case_obj));
}

static zend_always_inline zend_string *build_single_type_string(zend_type property_type)
{
    const zend_type *type;
    ZEND_TYPE_FOREACH(property_type, type)
    {
        return generate_type_name(*type);
    }
    ZEND_TYPE_FOREACH_END();

    return NULL;
}

static zend_always_inline void append_union_type_part(zend_string **result, uint32_t index, uint32_t total, const char *name, size_t name_len)
{
    // index is the number of parts appended so far: the last part sits at index total - 1
    ZEND_ASSERT(index < total);

    if (*result == NULL) {
        *result = as_string_init(name, name_len, 0);
        return;
    }

    const char *separator = (index + 1 == total) ? " or " : ", ";
    size_t separator_len = (index + 1 == total) ? (sizeof(" or ") - 1) : (sizeof(", ") - 1);
    zend_string *temp = as_string_concat3(ZSTR_VAL(*result), ZSTR_LEN(*result), separator, separator_len, name, name_len);
    as_string_release(*result);
    *result = temp;
}

// Number of parts an enum type contributes to a union list: one per case.
static uint32_t count_enum_type_parts(zend_class_entry *ce)
{
    ZEND_ASSERT(ce != NULL);

    if (ce->type == ZEND_USER_CLASS && !(ce->ce_flags & ZEND_ACC_CONSTANTS_UPDATED)) {
        as_update_class_constants(ce);
    }

    uint32_t total = 0;
    zend_class_constant *c;

    ZEND_HASH_MAP_FOREACH_PTR(&ce->constants_table, c)
    {
        if ((ZEND_CLASS_CONST_FLAGS(c) & ZEND_CLASS_CONST_IS_CASE) == 0) {
            continue;
        }
        total += 1;
    }
    ZEND_HASH_FOREACH_END();

    return total > 0 ? total : 1;
}

/*
 * Appends the cases of an enum type to a union list, one part per case,
 * using the comma/"or" grammar based on index/total.
 * Returns the number of parts appended (0 when no case could be evaluated).
 */
static uint32_t append_enum_type_parts(zend_string **result, uint32_t index, uint32_t total, zend_class_entry *ce)
{
    ZEND_ASSERT(ce != NULL);

    if (ce->type == ZEND_USER_CLASS && !(ce->ce_flags & ZEND_ACC_CONSTANTS_UPDATED)) {
        as_update_class_constants(ce);
    }

    uint32_t appended = 0;
    zend_class_constant *c;

    ZEND_HASH_MAP_FOREACH_PTR(&ce->constants_table, c)
    {
        if ((ZEND_CLASS_CONST_FLAGS(c) & ZEND_CLASS_CONST_IS_CASE) == 0) {
            continue;
        }

        zval *case_zv = &c->value;
        if (Z_TYPE_P(case_zv) == IS_CONSTANT_AST) {
            if (as_zval_update_constant_ex(case_zv, c->ce) == FAILURE) {
                break;
            }
        }

        zend_string *label = enum_case_label(ce, Z_OBJ_P(case_zv));
        append_union_type_part(result, index + appended, total, ZSTR_VAL(label), ZSTR_LEN(label));
        as_string_release(label);
        appended += 1;
    }
    ZEND_HASH_FOREACH_END();

    return appended;
}

zend_string *build_union_type_string(zend_type property_type)
{
    uint32_t pure_mask = ZEND_TYPE_PURE_MASK(property_type);
    uint32_t basic_total = as_type_mask_count(pure_mask);

    // A pure intersection hint (A&B) has no union part to enumerate
    if (ZEND_TYPE_IS_INTERSECTION(property_type)) {
        return build_intersection_string(ZEND_TYPE_LIST(property_type));
    }

    // Single classification pass over the named types: detects enums and
    // classes and counts the parts each named type contributes to a union
    // list (classes one part, enums one per case, an intersection one part).
    bool has_class = false;
    bool has_enum = false;
    uint32_t named_total = 0;
    const zend_type *type;
    ZEND_TYPE_FOREACH(property_type, type)
    {
        if (!ZEND_TYPE_HAS_NAME(*type) && !ZEND_TYPE_IS_INTERSECTION(*type))
            continue;

        if (ZEND_TYPE_IS_INTERSECTION(*type)) {
            has_class = true;
            named_total += 1;
            continue;
        }

        zend_class_entry *ce = resolve_enum_ce(*type);
        if (ce != NULL) {
            has_enum = true;
            named_total += count_enum_type_parts(ce);
        } else {
            has_class = true;
            named_total += 1;
        }
    }
    ZEND_TYPE_FOREACH_END();

    // Basic types only
    if (!has_class && !has_enum) {
        if (basic_total <= 1)
            return build_single_type_string(property_type);

        return as_type_mask_to_string(pure_mask, true);
    }

    // Class types only: class names or-joined
    if (basic_total == 0 && !has_enum) {
        zend_string *result = NULL;

        ZEND_TYPE_FOREACH(property_type, type)
        {
            if (!ZEND_TYPE_HAS_NAME(*type) && !ZEND_TYPE_IS_INTERSECTION(*type))
                continue;

            zend_string *type_part = generate_type_name(*type);

            if (!result) {
                result = type_part;
            } else {
                zend_string *prefix = as_string_init(" or ", sizeof(" or ") - 1, 0);
                zend_string *temp = as_string_concat3(ZSTR_VAL(result), ZSTR_LEN(result), ZSTR_VAL(prefix), ZSTR_LEN(prefix), ZSTR_VAL(type_part), ZSTR_LEN(type_part));
                as_string_release(result);
                as_string_release(prefix);
                as_string_release(type_part);
                result = temp;
            }
        }
        ZEND_TYPE_FOREACH_END();

        return result;
    }

    // Mixed basic, class and enum types (also enum-only unions): basic names
    // first, then named types in declaration order, joined like a union list
    // (commas, final " or "). Basic types and classes contribute one part
    // each, enums one part per case.
    uint32_t total = basic_total + named_total;
    zend_string *result = NULL;
    uint32_t index = 0;

    for (size_t i = 0; i < AS_TYPE_NAMES_COUNT; i++) {
        if (!(pure_mask & as_type_names[i].mask))
            continue;

        append_union_type_part(&result, index, total, as_type_names[i].name, as_type_names[i].length);
        index += 1;
    }

    ZEND_TYPE_FOREACH(property_type, type)
    {
        if (!ZEND_TYPE_HAS_NAME(*type) && !ZEND_TYPE_IS_INTERSECTION(*type))
            continue;

        if (ZEND_TYPE_IS_INTERSECTION(*type)) {
            // The members must all match, so the group is one part
            zend_string *group = build_intersection_string(ZEND_TYPE_LIST(*type));
            append_union_type_part(&result, index, total, ZSTR_VAL(group), ZSTR_LEN(group));
            zend_string_release(group);
            index += 1;
            continue;
        }

        zend_class_entry *ce = resolve_enum_ce(*type);
        if (ce != NULL) {
            uint32_t appended = append_enum_type_parts(&result, index, total, ce);
            if (appended == 0) {
                zend_string *class_name = ZEND_TYPE_NAME(*type);
                append_union_type_part(&result, index, total, ZSTR_VAL(class_name), ZSTR_LEN(class_name));
                appended = 1;
            }
            index += appended;
            continue;
        }

        zend_string *class_name = ZEND_TYPE_NAME(*type);
        append_union_type_part(&result, index, total, ZSTR_VAL(class_name), ZSTR_LEN(class_name));
        index += 1;
    }
    ZEND_TYPE_FOREACH_END();

    return result;
}

static void error_templates_cache_dtor(zval *entry)
{
    as_property_error_templates *cached = Z_PTR_P(entry);

    for (uint32_t i = 0; i < AS_ERROR_TYPE_COUNT; i++) {
        if (cached->templates[i] != NULL) {
            as_string_release(cached->templates[i]);
        }
    }
    if (cached->expected != NULL) {
        as_string_release(cached->expected);
    }
    as_efree(cached);
}

void as_clear_error_templates_cache(void)
{
    if (AS_G(as_error_templates_cache) != NULL) {
        as_hash_destroy(AS_G(as_error_templates_cache));
        as_efree(AS_G(as_error_templates_cache));
        AS_G(as_error_templates_cache) = NULL;
    }
}

static as_property_error_templates *get_property_error_templates(as_property_info *property)
{
    if (AS_G(as_error_templates_cache) != NULL) {
        as_property_error_templates *cached = as_hash_index_find_ptr(AS_G(as_error_templates_cache), (zend_ulong)(uintptr_t)property->property);
        if (cached != NULL) {
            return cached;
        }
    }

    as_property_error_templates *cached = as_emalloc(sizeof(as_property_error_templates));
    memset(cached, 0, sizeof(as_property_error_templates));

    if (AS_G(as_error_templates_cache) == NULL) {
        AS_G(as_error_templates_cache) = as_emalloc(sizeof(HashTable));
        as_hash_init(AS_G(as_error_templates_cache), 8, error_templates_cache_dtor, 0);
    }

    as_hash_index_add_ptr(AS_G(as_error_templates_cache), (zend_ulong)(uintptr_t)property->property, cached);

    return cached;
}

/*
 * Retrieves the ErrorMessage attribute associated with the given property.
 *
 * Attribute usage example: #[ErrorMessage(required: "{field} is missing", type: "Ups wrong type {expected}")]
 */
static zend_attribute *get_error_message_attribute(as_property_info *property)
{
    if (property == NULL || property->property == NULL || property->property->attributes == NULL) {
        return NULL;
    }

    return as_get_attribute_str(property->property->attributes, "attributes\\strictify\\fields\\errormessage", sizeof("attributes\\strictify\\fields\\errormessage") - 1);
}

/*
 * Whether the value carries the #[Sensitive] attribute, or the
 * #[\SensitiveParameter] marker of a call() parameter: it must be redacted
 * wherever it is rendered (the {value} placeholder here; toDict() in
 * as_compiled_model.c), like #[\SensitiveParameter] redacts parameter values
 * in stack traces.
 */
static bool property_is_sensitive(as_property_info *property)
{
    if (property == NULL) {
        return false;
    }

    if (property->sensitive) {
        return true;
    }

    if (property->property == NULL || property->property->attributes == NULL) {
        return false;
    }

    return as_get_attribute_str(property->property->attributes, "attributes\\strictify\\fields\\sensitive", sizeof("attributes\\strictify\\fields\\sensitive") - 1) != NULL;
}

static zend_always_inline bool attribute_argument_name_equals(const zend_string *name, const char *expected, size_t length)
{
    return as_binary_strcasecmp(ZSTR_VAL(name), ZSTR_LEN(name), expected, length) == 0;
}

/*
 * Resolves the raw error message template for the given error type from
 * the #[ErrorMessage] attribute, or NULL when the property declares no
 * template for it (the caller falls back to the default). The attribute
 * declares one argument per catalog key, named after the key (both tables are
 * camelCase) and positionally in enum order. The extra key is discarded: extra
 * inputs have no owning property, so the extra error never uses a per-property
 * override. Throws when an argument value cannot be evaluated or is not a
 * string.
 */
static zend_string *resolve_error_template(as_error_type type, as_property_info *property)
{
    if (type == AS_ERROR_EXTRA) {
        return NULL;
    }

    zend_attribute *attribute = get_error_message_attribute(property);
    if (attribute == NULL) {
        return NULL;
    }

    const char *argument_name = as_error_type_names[type];
    size_t argument_length = strlen(argument_name);
    uint32_t argument_position = (uint32_t)type;

    uint32_t position = 0;

    for (uint32_t i = 0; i < attribute->argc; i++) {
        zend_attribute_arg *argument = &attribute->args[i];

        if (argument->name == NULL) {
            if (position != argument_position) {
                position += 1;
                continue;
            }
        } else if (!attribute_argument_name_equals(argument->name, argument_name, argument_length)) {
            continue;
        }

        zval value;
        if (as_get_attribute_value(&value, attribute, i, property->model_ce) != SUCCESS) {
            return NULL;
        }

        if (Z_TYPE_P(&value) == IS_STRING) {
            zend_string *template = as_string_copy(Z_STR_P(&value));
            as_zval_ptr_dtor(&value);
            return template;
        }

        if (Z_TYPE_P(&value) != IS_UNDEF) {
            as_throw_type_error("Only string arguments are valid for Attributes\\Strictify\\Fields\\ErrorMessage::construct(...)");
            return NULL;
        }

        as_zval_ptr_dtor(&value);
        break;
    }

    return NULL;
}

/*
 * Returns the error message template for the given error type, resolved in
 * order of specificity: the template the registered translator returns for
 * the #[ErrorMessage] attribute value (used as a translation key) when the
 * property carries one, the template the translator returns for the error
 * type key otherwise, and the built-in default template as the final
 * fallback. Resolved once per property, then handed out as a copy.
 *
 * The result is a freshly allocated zend_string the caller must release.
 * Returns NULL when the error type is unsupported or the attribute value
 * cannot be evaluated; an exception is thrown in both cases.
 */
static zend_string *get_custom_error_template(as_error_type type, as_property_info *property)
{
    ZEND_ASSERT(type < AS_ERROR_TYPE_COUNT);

    as_property_error_templates *cached = get_property_error_templates(property);

    if (cached->templates[type] != NULL) {
        return zend_string_copy(cached->templates[type]);
    }

    zend_string *template = resolve_error_template(type, property);
    if (UNEXPECTED(as_has_exception())) {
        return NULL;
    }

    if (template != NULL) {
        /* An #[ErrorMessage] value has no stable key: the translator receives
         * null as key and the attribute string as the message; when it
         * returns null, the literal attribute string is used as-is. */
        zend_string *translated = as_translate_error(NULL, 0, ZSTR_VAL(template), ZSTR_LEN(template));
        if (UNEXPECTED(as_has_exception())) {
            zend_string_release(template);
            return NULL;
        }
        if (translated != NULL) {
            zend_string_release(template);
            template = translated;
        }
    } else {
        /* Built-in error type: the key is the stable type name and the message
         * is the default English template; untranslated keys fall back to it. */
        zend_string *translated = as_translate_error(as_error_type_names[type], strlen(as_error_type_names[type]), as_default_error_type_messages[type], strlen(as_default_error_type_messages[type]));
        if (UNEXPECTED(as_has_exception())) {
            return NULL;
        }
        if (translated != NULL) {
            template = translated;
        } else {
            const char *default_template = as_default_error_type_messages[type];
            template = as_string_init(default_template, strlen(default_template), 0);
        }
    }

    cached->templates[type] = template;

    return zend_string_copy(template);
}

/**
 * Returns a dot concatenation string like: firstParentProperty.secondProperty.lastProperty
 */
static zend_string *get_property_full_path(as_field *field)
{
    if (!field->parent || ZSTR_LEN(field->parent) == 0) {
        return as_string_copy(field->name);
    }

    return as_string_concat3(ZSTR_VAL(field->parent), ZSTR_LEN(field->parent), ".", 1, ZSTR_VAL(field->name), ZSTR_LEN(field->name));
}

void as_add_field_error_with_prefix(as_error_type type, as_field *field, as_property_info *property, zval *errors)
{
    zend_string *template = get_custom_error_template(type, property);
    if (template == NULL) {
        return;
    }

    zend_string *replaced_message = as_replace_placeholders(ZSTR_VAL(template), ZSTR_LEN(template), field, property);
    as_string_release(template);
    if (replaced_message == NULL) {
        return;
    }

    as_add_field_message(replaced_message, field, errors);
    as_string_release(replaced_message);
}

void as_add_field_message(zend_string *message, as_field *field, zval *errors)
{
    ZEND_ASSERT(Z_TYPE_P(errors) == IS_ARRAY);

    zend_string *full_path = get_property_full_path(field);
    add_field_error(errors, full_path, ZSTR_VAL(message), ZSTR_LEN(message));
    as_string_release(full_path);
}

/*
 * Reports an error under a field that has no owning property: unlike property
 * errors the template is not read from the per-property cache, so the
 * translator is asked with the catalog key and the built-in default as
 * message. {expected} is substituted with an empty string because such a
 * field has no native type hint.
 */
static void add_catalog_field_error(as_error_type type, as_field *field, zval *errors)
{
    ZEND_ASSERT(Z_TYPE_P(errors) == IS_ARRAY);

    zend_string *template = as_translate_error(as_error_type_names[type], strlen(as_error_type_names[type]), as_default_error_type_messages[type], strlen(as_default_error_type_messages[type]));
    if (UNEXPECTED(as_has_exception())) {
        if (template != NULL) {
            zend_string_release(template);
        }
        return;
    }

    if (template == NULL) {
        const char *default_template = as_default_error_type_messages[type];
        template = as_string_init(default_template, strlen(default_template), 0);
    }

    zend_string *empty = as_string_init("", 0, 0);
    zend_string *message = replace_placeholders(ZSTR_VAL(template), ZSTR_LEN(template), field, NULL, empty);
    as_string_release(empty);
    as_string_release(template);

    if (message == NULL) {
        return;
    }

    as_add_field_message(message, field, errors);
    as_string_release(message);
}

/*
 * Reports an unknown input key (ModelConfigs extra: 'forbid').
 */
void as_add_extra_field_error(zend_string *name, zval *value, zend_string *parent_path, zval *errors)
{
    as_field field = {.parent = parent_path, .name = name, .value = value};
    add_catalog_field_error(AS_ERROR_EXTRA, &field, errors);
}

/*
 * Reports a declared parameter that no value was provided for (call()).
 */
void as_add_required_field_error(zend_string *name, zval *errors)
{
    ZEND_ASSERT(name != NULL);

    as_field field = {.parent = NULL, .name = name, .value = NULL};
    add_catalog_field_error(AS_ERROR_REQUIRED, &field, errors);
}

/*
 * Like as_add_field_error_with_prefix(), but substitutes {expected} with
 * the given string instead of the property's native type hint. Used for
 * array element errors described by the array type-hint attributes, where
 * the native type hint would only say "array".
 *
 * The expected string is neither modified nor released.
 */
void as_add_field_error_with_expected(as_error_type type, as_field *field, as_property_info *property, zval *errors, const zend_string *expected)
{
    ZEND_ASSERT(expected != NULL);

    zend_string *template = get_custom_error_template(type, property);
    if (template == NULL) {
        return;
    }

    zend_string *replaced_message = replace_placeholders(ZSTR_VAL(template), ZSTR_LEN(template), field, property, expected);
    as_string_release(template);
    if (replaced_message == NULL) {
        return;
    }

    as_add_field_message(replaced_message, field, errors);
    as_string_release(replaced_message);
}

/*
 * Converts any PHP zval into a zend_string suitable for inclusion in an
 * error message template (the {value} placeholder).
 *
 * The conversion is fully type-aware so error messages stay readable:
 *   null     -> "null"
 *   bool     -> "true" / "false"
 *   int      -> numeric string
 *   double   -> numeric string
 *   string   -> single-quoted value
 *   array    -> "array"
 *   object   -> __toString() result when Stringable, else the class name
 *   resource -> resource type name, or "resource"
 *
 * All Zend internals are reached through the mockable as_wrappers so the
 * function can be unit tested in isolation.
 */
zend_string *as_value_to_string(zval *value)
{
    if (value == NULL) {
        return as_string_init("null", sizeof("null") - 1, 0);
    }

    ZVAL_DEREF(value);

    switch (Z_TYPE_P(value)) {
        case IS_NULL:
            return as_string_init("null", sizeof("null") - 1, 0);
        case IS_TRUE:
            return as_string_init("true", sizeof("true") - 1, 0);
        case IS_FALSE:
            return as_string_init("false", sizeof("false") - 1, 0);
        case IS_LONG:
            return as_long_to_str(Z_LVAL_P(value));
        case IS_DOUBLE:
            return as_double_to_str(Z_DVAL_P(value));
        case IS_STRING:
            return as_string_concat3("'", 1, Z_STRVAL_P(value), Z_STRLEN_P(value), "'", 1);
        case IS_ARRAY:
            return as_string_init("array", sizeof("array") - 1, 0);
        case IS_OBJECT:
            if (as_is_stringable(Z_OBJCE_P(value))) {
                zval result;
                if (as_call_tostring(Z_OBJ_P(value), &result) == SUCCESS) {
                    zend_string *str = as_string_concat3("'", 1, Z_STRVAL(result), Z_STRLEN(result), "'", 1);
                    as_zval_ptr_dtor(&result);
                    return str;
                }
            }
            return as_string_copy(Z_OBJCE_P(value)->name);
        case IS_RESOURCE: {
            const char *type_name = as_rsrc_list_get_rsrc_type(Z_RES_P(value));
            const char *fallback = "resource";
            return as_string_init(type_name ? type_name : fallback, strlen(type_name ? type_name : fallback), 0);
        }
        default:
            return as_string_init("(unknown)", sizeof("(unknown)") - 1, 0);
    }
}

/*
 * Renders the type of a value the way the pure-PHP implementation names it
 * in argument messages: booleans as true/false, scalars by their keyword,
 * objects by class name. zend_zval_type_name() renders booleans as "bool",
 * which no shared message expects.
 */
const char *as_value_type_name(zval *value)
{
    ZVAL_DEREF(value);

    switch (Z_TYPE_P(value)) {
        case IS_NULL:
            return "null";
        case IS_TRUE:
            return "true";
        case IS_FALSE:
            return "false";
        case IS_LONG:
            return "int";
        case IS_DOUBLE:
            return "float";
        case IS_STRING:
            return "string";
        case IS_ARRAY:
            return "array";
        case IS_OBJECT:
            return ZSTR_VAL(Z_OBJCE_P(value)->name);
        default:
            return zend_zval_type_name(value);
    }
}

/*
 * Renders a list of values as "a, b, c" for constraint messages that
 * enumerate allowed or searched values (In, Contains, StartsWith,
 * EndsWith). Each value goes through as_value_to_string. The result is
 * a freshly allocated zend_string the caller must release; an empty
 * array renders as the empty string.
 */
zend_string *as_values_to_list_string(zval *values)
{
    ZEND_ASSERT(Z_TYPE_P(values) == IS_ARRAY);

    zend_string *result = NULL;
    zval *entry;

    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(values), entry)
    {
        zend_string *rendered = as_value_to_string(entry);

        if (result == NULL) {
            result = rendered;
            continue;
        }

        zend_string *joined = as_string_concat3(ZSTR_VAL(result), ZSTR_LEN(result), ", ", sizeof(", ") - 1, ZSTR_VAL(rendered), ZSTR_LEN(rendered));
        as_string_release(result);
        as_string_release(rendered);
        result = joined;
    }
    ZEND_HASH_FOREACH_END();

    return result == NULL ? as_string_init("", 0, 0) : result;
}

/*
 * Substitutes the {field}, {value} and {expected} placeholders of an error
 * message template:
 *
 *   {field}    -> field->name
 *   {value}    -> as_value_to_string(field->value)
 *   {expected} -> build_union_type_string(prop_info->property->type)
 *
 * Each placeholder may occur multiple times. The result is a freshly
 * allocated zend_string that the caller must release with as_string_release.
 *
 * All Zend internals are reached through the mockable as_wrappers so the
 * function can be unit tested in isolation.
 *
 * {expected} substitutes the given expected_override when not NULL (used
 * for array element errors described by the array type-hint attributes),
 * and the property's native type hint otherwise.
 */
static zend_string *replace_placeholders(const char *template, size_t length, as_field *field, as_property_info *prop_info, const zend_string *expected_override)
{
    struct {
        const char *search;
        size_t len;
        size_t counts;
        zend_string *replace;
    } table[] = {{"{field}", sizeof("{field}") - 1, 0, field->name}, {"{value}", sizeof("{value}") - 1, 0, NULL}, {"{expected}", sizeof("{expected}") - 1, 0, NULL}};
    size_t table_size = sizeof(table) / sizeof(table[0]);

    size_t max_template_size = length;
    size_t total_placeholders = 0;
    for (size_t i = 0; i < table_size; i++) {
        const char *search_pos = template;
        while ((search_pos = as_memnstr(search_pos, table[i].search, table[i].len, template + length))) {
            table[i].counts += 1;
            search_pos += table[i].len;
        }

        if (table[i].counts == 0)
            continue;

        total_placeholders += table[i].counts;

        if (table[i].replace == NULL) {
            if (i == 1) { // {value}: redacted for #[Sensitive] properties
                table[i].replace = property_is_sensitive(prop_info) ? as_string_init(AS_SENSITIVE_VALUE_MASK, sizeof(AS_SENSITIVE_VALUE_MASK) - 1, 0) : as_value_to_string(field->value);
            } else if (i == 2) { // {expected}
                if (expected_override != NULL) {
                    table[i].replace = as_string_copy((zend_string *)expected_override);
                } else if (prop_info != NULL && prop_info->property == NULL) {
                    // A call() parameter: its hint is not cached, as there is
                    // no property to key the cache on
                    const zend_type *type = prop_info->type;
                    table[i].replace = type != NULL && ZEND_TYPE_IS_SET(*type) ? build_union_type_string(*type) : as_string_init("mixed", sizeof("mixed") - 1, 0);
                } else {
                    ZEND_ASSERT(prop_info != NULL && prop_info->property != NULL);
                    // The native hint never changes within a request:
                    // resolve the expected string once per property
                    as_property_error_templates *cached = get_property_error_templates(prop_info);
                    if (cached->expected == NULL) {
                        cached->expected = build_union_type_string(prop_info->property->type);
                    }
                    table[i].replace = as_string_copy(cached->expected);
                }
            }
        }
        ZEND_ASSERT(table[i].replace != NULL);
        max_template_size += table[i].counts * (ZSTR_LEN(table[i].replace) - table[i].len);
    }

    if (total_placeholders == 0) {
        return as_string_init(template, length, 0);
    }

    // Allocate and process in a single pass
    zend_string *result = as_string_alloc(max_template_size, 0);
    char *output = ZSTR_VAL(result);
    size_t output_pos = 0;

    const char *input = template;
    const char *input_end = template + length;

    while (input < input_end) {
        if (total_placeholders == 0) {
            output[output_pos++] = *input++;
            continue;
        }

        bool replaced = false;
        for (size_t i = 0; i < table_size; i++) {
            if (table[i].counts == 0)
                continue;
            if (input + table[i].len > input_end)
                continue;
            if (memcmp(input, table[i].search, table[i].len) != 0)
                continue;

            table[i].counts -= 1;
            total_placeholders -= 1;

            memcpy(output + output_pos, ZSTR_VAL(table[i].replace), ZSTR_LEN(table[i].replace));
            output_pos += ZSTR_LEN(table[i].replace);
            input += table[i].len;
            replaced = true;
            break;
        }

        if (!replaced) {
            output[output_pos++] = *input++;
        }
    }

    ZEND_ASSERT(output_pos == max_template_size);

    // Null-terminate and truncate to actual size
    output[output_pos] = '\0';
    result = as_string_truncate(result, output_pos, 0);

    for (size_t i = 1; i < table_size; i++) {
        if (table[i].replace != NULL) {
            as_string_release(table[i].replace);
        }
    }

    return result;
}

/*
 * Substitutes the {field}, {value} and {expected} placeholders of an error
 * message template, deriving {expected} from the property's native type
 * hint. See replace_placeholders() for the detailed semantics.
 */
zend_string *as_replace_placeholders(const char *template, size_t length, as_field *field, as_property_info *prop_info)
{
    return replace_placeholders(template, length, field, prop_info, NULL);
}
