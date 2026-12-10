#ifndef AS_ERROR_MESSAGES_H
#define AS_ERROR_MESSAGES_H

#include "as_structs.h"
#include "php.h"
#include "zend_compile.h"
#include "zend_types.h"

typedef enum {
    AS_ERROR_REQUIRED,
    AS_ERROR_TYPE,
    /* Constraint error types: one per constraint, each with its own
     * default template. #[ErrorMessage] declares one argument per catalog
     * key (see AS_ERROR_MESSAGE_KEYS in fields/as_error_message.h). */
    AS_ERROR_ALPHA_DASH,
    /* Non-string value under #[AlphaDash]: reported with its own template
     * because it is a type failure, not a character-content failure */
    AS_ERROR_ALPHA_DASH_TYPE,
    AS_ERROR_ASCII,
    /* Non-string value under #[Ascii]: reported with its own template
     * because it is a type failure, not a character-content failure */
    AS_ERROR_ASCII_TYPE,
    AS_ERROR_BETWEEN,
    /* Non-numeric value under #[Between]: reported with its own template
     * because it is a type failure, not a range failure */
    AS_ERROR_BETWEEN_TYPE,
    AS_ERROR_CONTAINS,
    AS_ERROR_DATETIME,
    AS_ERROR_ENDS_WITH,
    AS_ERROR_IN,
    AS_ERROR_MAX,
    AS_ERROR_MIN,
    AS_ERROR_MULTIPLE_OF,
    AS_ERROR_REGEX,
    AS_ERROR_SIZE,
    AS_ERROR_STARTS_WITH,
    AS_ERROR_ULID,
    AS_ERROR_UUID,
    AS_ERROR_EMAIL,
    /* Address on a domain outside #[Email(domain: ...)]: reported with its own
     * template because the address itself is well formed */
    AS_ERROR_EMAIL_DOMAIN,
    AS_ERROR_URL,
    /* Scheme outside #[Url(protocol: ...)]: reported with its own template
     * because the URL itself is well formed */
    AS_ERROR_URL_PROTOCOL,
    /* Host outside #[Url(domain: ...)] */
    AS_ERROR_URL_DOMAIN,
    AS_ERROR_DOMAIN,
    AS_ERROR_IP,
    AS_ERROR_IBAN,
    AS_ERROR_ISBN,
    AS_ERROR_CREDIT_CARD,
    AS_ERROR_VERSION,
    AS_ERROR_MAC_ADDRESS,
    AS_ERROR_ALNUM,
    AS_ERROR_ALPHA,
    AS_ERROR_DIGIT,
    AS_ERROR_XDIGIT,
    AS_ERROR_SLUG,
    AS_ERROR_BASE64,
    AS_ERROR_JSON,
    AS_ERROR_HEX_RGB_COLOR,
    AS_ERROR_EVEN,
    AS_ERROR_ODD,
    AS_ERROR_POSITIVE,
    AS_ERROR_NEGATIVE,
    AS_ERROR_PRIME_NUMBER,
    AS_ERROR_CONTAINS_ANY,
    AS_ERROR_UNION,
    /* Non-sequential key in a #[Sequence] array (sequential defaults to
     * true): the key must be the next integer 0, 1, 2, ... in order */
    AS_ERROR_SEQUENCE_KEYS,
    /* Duplicate elements in a #[Sequence]/#[Dict] declaring uniqueValues: true */
    AS_ERROR_UNIQUE_VALUES,
    /* Unknown input key under ModelConfigs(extra: 'forbid'); reported
     * without a property context, so it bypasses the per-property cache
     * and is discarded from the #[ErrorMessage] keys */
    AS_ERROR_EXTRA,
    AS_ERROR_TYPE_COUNT
} as_error_type;

// Default error message templates, one per error type (defined in as_error_messages.c).
// Supported placeholders: {field}, {value} and {expected}
extern const char *as_default_error_type_messages[];

// Stable message keys, one per error type, passed to the translator registered
// via ErrorTranslator::set().
extern const char *as_error_type_names[];

// Placeholder substitution
zend_string *as_replace_placeholders(const char *template, size_t length, as_field *field, as_property_info *prop_info);

// Error message generation
zend_string *build_union_type_string(zend_type property_type);

// Value conversion
zend_string *as_value_to_string(zval *value);

// The type of a value as argument messages name it: booleans render as
// true/false, unlike zend_zval_type_name()'s "bool".
const char *as_value_type_name(zval *value);

// Renders a list of scalar values as "a, b, c" (each through
// as_value_to_string), for constraint messages listing allowed or
// searched values. The result is a freshly allocated zend_string the
// caller must release.
zend_string *as_values_to_list_string(zval *values);

// Updates errors
void as_add_field_error_with_prefix(as_error_type type, as_field *field, as_property_info *property, zval *errors);

// Frees the per-property error template cache (request shutdown)
void as_clear_error_templates_cache(void);

// Error message generation with an explicit {expected} substitution, for
// errors whose expected type cannot be derived from the native type hint
void as_add_field_error_with_expected(as_error_type type, as_field *field, as_property_info *property, zval *errors, const zend_string *expected);

// Appends an already-rendered message under the field's dot path
void as_add_field_message(zend_string *message, as_field *field, zval *errors);

// Reports an unknown input key under ModelConfigs(extra: 'forbid'). The
// template comes from the translator ("extra" key) or the default; there is
// no owning property, so {expected} is substituted with an empty string.
void as_add_extra_field_error(zend_string *name, zval *value, zend_string *parent_path, zval *errors);

// Reports a declared parameter of a call() target that was given no value. The
// template comes from the translator ("required" key) or the default; there is
// no owning property, so {expected} is substituted with an empty string.
void as_add_required_field_error(zend_string *name, zval *errors);

#endif /* AS_ERROR_MESSAGES_H */