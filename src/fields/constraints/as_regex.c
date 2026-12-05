#include "as_regex.h"
#include "../as_field.h"
#include "../../helpers/as_error_messages.h"
#include "../../helpers/as_wrappers.h"
#include "Zend/zend_API.h"
#include "Zend/zend_attributes.h"
#include <ext/pcre/php_pcre.h>
#include <string.h>

zend_class_entry *AS_Fields_Constraints_Regex_ce;

/*
 * #[Regex(pattern)]: the string value must match the regular expression
 * (a partial match suffices, mirroring preg_match()). Non-string
 * values fail the constraint; an invalid pattern fails the value and
 * raises the PCRE compilation warning.
 */
bool as_validate_Regex_constraint(zval *constraint, as_field *field, as_property_info *property, zval *errors)
{
    zval *regex = zend_read_property(Z_OBJCE_P(constraint), Z_OBJ_P(constraint), "regex", sizeof("regex") - 1, false, NULL);

    zval *value = field->value;
    if (Z_TYPE_P(value) != IS_STRING) {
        add_invalid_regex_error_message(regex, field, property, errors);
        return false;
    }

    pcre_cache_entry *pce = pcre_get_compiled_regex_cache(Z_STR_P(regex));
    if (pce == NULL) {
        add_invalid_regex_error_message(regex, field, property, errors);
        return false;
    }

    zval match;
    ZVAL_UNDEF(&match);
#if PHP_VERSION_ID >= 80400
    /* PHP 8.4 removed the use_flags argument. */
    php_pcre_match_impl(pce, Z_STR_P(value), &match, NULL, 0, 0, 0);
#else
    php_pcre_match_impl(pce, Z_STR_P(value), &match, NULL, 0, 0, 0, 0);
#endif
    const bool is_valid = (Z_TYPE(match) == IS_LONG && Z_LVAL(match) > 0);
    if (!is_valid)
        add_invalid_regex_error_message(regex, field, property, errors);
    return is_valid;
}

zend_always_inline static void add_invalid_regex_error_message(zval *regex, as_field *field, as_property_info *property, zval *errors);

zend_always_inline static void add_invalid_regex_error_message(zval *regex, as_field *field, as_property_info *property, zval *errors)
{
    zend_string *expected = as_value_to_string(regex);
    as_add_field_error_with_expected(AS_ERROR_REGEX, field, property, errors, expected);
    as_string_release(expected);
}

ZEND_METHOD(AS_Fields_Constraints_Regex, __construct)
{
    zend_string *regex;

    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_STR(regex)
    ZEND_PARSE_PARAMETERS_END();

    /* zend_update_property_str (not _string): a pattern may legitimately
     * carry bytes that strlen would cut at, and truncating it would change
     * the pattern reported by the error message. */
    zend_update_property_str(AS_Fields_Constraints_Regex_ce, Z_OBJ_P(getThis()), "regex", sizeof("regex") - 1, regex);
}

AS_REGISTER_CONSTRAINT_CLASS(
    Regex, ZEND_ACC_FINAL | ZEND_ACC_READONLY_CLASS, as_declare_typed_property(AS_Fields_Constraints_Regex_ce, "regex", ZEND_ACC_PUBLIC | ZEND_ACC_READONLY, (zend_type)ZEND_TYPE_INIT_MASK(MAY_BE_STRING));
)

/* Modifiers PHP accepts after the closing delimiter (the "e" modifier is
 * gone since PHP 7). Anything else is an error at compile time. */
static const char AS_REGEX_MODIFIERS[] = "imsxADSUXJunr";

/*
 * Reports why a preg pattern is unusable, or NULL when it compiles. The
 * check never touches PHP's compiled-regex cache: compiling through it
 * raises an E_WARNING on failure (and, under a warning-to-exception error
 * handler, that warning would escape from validate() on every call).
 * Delimiter parsing mirrors preg's rules and PCRE2 does the syntax check.
 *
 * Each reason is a full sentence, since it is also the public answer of
 * Regex::patternError() and of Regex::argError().
 */
zend_string *as_regex_pattern_error(zend_string *pattern)
{
    const char *value = ZSTR_VAL(pattern);
    const size_t length = ZSTR_LEN(pattern);

    if (length == 0) {
        return zend_string_init("the pattern is empty.", sizeof("the pattern is empty.") - 1, 0);
    }

    const char delimiter = value[0];
    if ((delimiter >= 'a' && delimiter <= 'z') || (delimiter >= 'A' && delimiter <= 'Z') || (delimiter >= '0' && delimiter <= '9') || delimiter == '\\' || delimiter == ' ' || delimiter == '\t' || delimiter == '\n' ||
        delimiter == '\r' || delimiter == '\v' || delimiter == '\f') {
        return zend_string_init("the delimiter must not be alphanumeric, a backslash or whitespace.", sizeof("the delimiter must not be alphanumeric, a backslash or whitespace.") - 1, 0);
    }

    char closing = delimiter;
    switch (delimiter) {
        case '(':
            closing = ')';
            break;
        case '[':
            closing = ']';
            break;
        case '{':
            closing = '}';
            break;
        case '<':
            closing = '>';
            break;
        default:
            break;
    }

    /* The closing delimiter is the first unescaped occurrence, as in preg;
     * bracket-style delimiters nest and must be balanced. */
    size_t body_end = 0;
    bool found = false;
    uint32_t depth = 1;
    for (size_t i = 1; i < length; i++) {
        if (value[i] == '\\') {
            i++;
            continue;
        }

        if (closing != delimiter && value[i] == delimiter) {
            depth++;
            continue;
        }

        if (value[i] != closing) {
            continue;
        }

        if (closing != delimiter && --depth > 0) {
            continue;
        }

        body_end = i;
        found = true;
        break;
    }

    if (!found) {
        return zend_string_init("no ending delimiter was found.", sizeof("no ending delimiter was found.") - 1, 0);
    }

    uint32_t flags = 0;
    bool seen[sizeof(AS_REGEX_MODIFIERS)] = {false};
    for (size_t i = body_end + 1; i < length; i++) {
        const char *modifier = memchr(AS_REGEX_MODIFIERS, value[i], sizeof(AS_REGEX_MODIFIERS) - 1);
        if (modifier == NULL) {
            return zend_strpprintf(0, "unknown modifier '%c'.", value[i]);
        }

        const size_t index = (size_t)(modifier - AS_REGEX_MODIFIERS);
        if (seen[index]) {
            return zend_strpprintf(0, "duplicate modifier '%c'.", value[i]);
        }
        seen[index] = true;

        switch (value[i]) {
            case 'i':
                flags |= PCRE2_CASELESS;
                break;
            case 'm':
                flags |= PCRE2_MULTILINE;
                break;
            case 's':
                flags |= PCRE2_DOTALL;
                break;
            case 'x':
                flags |= PCRE2_EXTENDED;
                break;
            case 'A':
                flags |= PCRE2_ANCHORED;
                break;
            case 'D':
                flags |= PCRE2_DOLLAR_ENDONLY;
                break;
            case 'U':
                flags |= PCRE2_UNGREEDY;
                break;
            case 'J':
                flags |= PCRE2_DUPNAMES;
                break;
            case 'n':
                flags |= PCRE2_NO_AUTO_CAPTURE;
                break;
            case 'u':
                flags |= PCRE2_UTF | PCRE2_UCP;
                break;
#ifdef PCRE2_EXTRA_CASELESS_RESTRICT
            case 'r':
                /* Set through the compile context below: PCRE2 has no
                 * plain option bit for it on older releases. */
                break;
#endif
            default:
                /* S and X are accepted no-ops (study / extra) */
                break;
        }
    }

    const char *body = value + 1;
    const size_t body_length = body_end - 1;
    if (memchr(body, '\0', body_length) != NULL) {
        return zend_string_init("the pattern contains a NUL byte.", sizeof("the pattern contains a NUL byte.") - 1, 0);
    }

    int error_code = 0;
    PCRE2_SIZE error_offset = 0;
    pcre2_code *compiled = pcre2_compile((PCRE2_SPTR)body, body_length, flags, &error_code, &error_offset, php_pcre_cctx());

    if (compiled == NULL) {
        PCRE2_UCHAR error_message[256];
        pcre2_get_error_message(error_code, error_message, sizeof(error_message));
        return zend_strpprintf(0, "the pattern does not compile: %s at offset " ZEND_LONG_FMT ".", (const char *)error_message, (zend_long)error_offset);
    }

    pcre2_code_free(compiled);

    return NULL;
}

zend_string *as_Regex_arg_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *pattern = zend_read_property(ce, Z_OBJ_P(instance), "regex", sizeof("regex") - 1, false, NULL);

    return as_regex_pattern_error(Z_STR_P(pattern));
}

/* Regex::patternError(): the compile-time pattern rule, callable on its own */
ZEND_METHOD(AS_Constraint, patternError)
{
    zend_string *pattern;

    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_STR(pattern)
    ZEND_PARSE_PARAMETERS_END();

    zend_string *reason = as_regex_pattern_error(pattern);

    if (reason == NULL) {
        RETURN_NULL();
    }

    RETVAL_STR(reason);
}
