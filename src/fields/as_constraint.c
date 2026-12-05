#include "as_constraint.h"
#include "as_base_constraint.h"
#include "as_config_aware_constraint.h"
#include "as_field.h"
#include "constraints/as_between.h"
#include "constraints/as_email.h"
#include "constraints/as_ends_with.h"
#include "constraints/as_in.h"
#include "constraints/as_max.h"
#include "constraints/as_min.h"
#include "constraints/as_multiple_of.h"
#include "constraints/as_regex.h"
#include "constraints/as_size.h"
#include "constraints/as_starts_with.h"
#include "constraints/as_url.h"
#include "../as_model_configs.h"
#include "../helpers/as_error_messages.h"
#include "../helpers/as_wrappers.h"
#include "Zend/zend_API.h"
#include "Zend/zend_exceptions.h"
#include <ext/pcre/php_pcre.h>
#include <math.h>
#include <string.h>

zend_class_entry *AS_Fields_Constraint_ce;

void as_register_Constraint_interface(void)
{
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Fields", "Constraint", class_AS_Fields_Constraint_methods);
    AS_Fields_Constraint_ce = zend_register_internal_interface(&ce);
    ZEND_ASSERT(AS_Fields_Constraint_ce != NULL);

    ZEND_ASSERT(AS_Fields_BaseConstraint_ce != NULL);
    zend_class_implements(AS_Fields_Constraint_ce, 1, AS_Fields_BaseConstraint_ce);
}

static void as_set_model_configs_if_aware(zval *constraint, as_property_info *property);
static void add_invalid_custom_error_message(zval *constraint, as_field *field, as_property_info *property, zval *errors);

/*
 * ConfigAwareConstraint constraints receive the owning model's resolved configs
 * before validate() runs (and thus before message()). Exceptions thrown
 * by setModelConfigs() propagate to the caller of validate() like model
 * hook errors.
 */
static void as_set_model_configs_if_aware(zval *constraint, as_property_info *property)
{
    zend_class_entry *ce = Z_OBJCE_P(constraint);
    if (!instanceof_function(ce, AS_Fields_ConfigAwareConstraint_ce)) {
        return;
    }

    zval configs;
    as_model_configs_properties properties;
    as_get_model_configs(&configs, property->model, &properties, true);
    if (UNEXPECTED(EG(exception) != NULL)) {
        return;
    }

    zend_function *set_model_configs = zend_hash_str_find_ptr(&ce->function_table, "setmodelconfigs", sizeof("setmodelconfigs") - 1);
    ZEND_ASSERT(set_model_configs != NULL);

    zend_call_known_instance_method_with_1_params(set_model_configs, Z_OBJ_P(constraint), NULL, &configs);
    zval_ptr_dtor(&configs);
}

static void add_invalid_custom_error_message(zval *constraint, as_field *field, as_property_info *property, zval *errors)
{
    zend_class_entry *ce = Z_OBJCE_P(constraint);
    zend_function *message = zend_hash_str_find_ptr(&ce->function_table, "message", sizeof("message") - 1);
    ZEND_ASSERT(message != NULL);

    zval message_value;
    ZVAL_UNDEF(&message_value);
    zend_call_known_instance_method_with_0_params(message, Z_OBJ_P(constraint), &message_value);
    if (EG(exception) != NULL) {
        if (Z_TYPE(message_value) != IS_UNDEF) {
            zval_ptr_dtor(&message_value);
        }
        return;
    }

    ZEND_ASSERT(Z_TYPE(message_value) == IS_STRING);
    zend_string *rendered = as_replace_placeholders(Z_STRVAL(message_value), Z_STRLEN(message_value), field, property);
    zval_ptr_dtor(&message_value);

    as_add_field_message(rendered, field, errors);
    zend_string_release(rendered);
}

/*
 * Userland constraint validation: the interface contract guarantees the
 * validate() and message() methods, with the engine enforcing their
 * signatures since PHP classes cannot implement an interface without
 * them. Exceptions thrown by either method propagate to the caller of
 * validate() like model hook errors.
 */
bool as_validate_userland_constraint(zval *constraint, as_field *field, as_property_info *property, zval *errors)
{
    zend_class_entry *ce = Z_OBJCE_P(constraint);

    as_set_model_configs_if_aware(constraint, property);
    if (UNEXPECTED(EG(exception) != NULL)) {
        return false;
    }

    zend_function *validate = zend_hash_str_find_ptr(&ce->function_table, "validate", sizeof("validate") - 1);
    ZEND_ASSERT(validate != NULL);

    zval result;
    ZVAL_UNDEF(&result);
    zend_call_known_instance_method_with_1_params(validate, Z_OBJ_P(constraint), &result, field->value);

    const bool valid = Z_TYPE(result) == IS_TRUE;
    if (Z_TYPE(result) != IS_UNDEF) {
        zval_ptr_dtor(&result);
    }

    if (EG(exception) != NULL) {
        return false;
    }

    if (!valid) {
        add_invalid_custom_error_message(constraint, field, property, errors);
        return false;
    }

    return true;
}

/* =========================================================================
 * Constraint attribute argument validation
 *
 * Attribute arguments reach the constraint constructors when the field is
 * first compiled, so a rejected argument throws once per compilation and
 * keeps throwing on every validate() call (see docs/constraints.md). The
 * constructors only enforce their stub signatures; the value rules below
 * make sure a model cannot carry a constraint that can never be satisfied
 * (or can never fail), which would otherwise stay silent forever.
 *
 * Each rule returns the reason its arguments are unusable, or NULL when they
 * are fine, so the same code answers the public argError() of a constraint
 * and the compile-time check that turns the reason into an exception.
 * ========================================================================= */

static zend_always_inline double as_number_of(zval *value)
{
    return Z_TYPE_P(value) == IS_LONG ? (double)Z_LVAL_P(value) : Z_DVAL_P(value);
}

static zend_always_inline bool as_is_nan(zval *value)
{
    return Z_TYPE_P(value) == IS_DOUBLE && isnan(Z_DVAL_P(value));
}

/* Rejects NAN bounds: every comparison against NAN is false, so a NAN bound
 * silently turns the constraint into an always-fail (or, for Max/Min, an
 * always-pass) rule. */
static zend_string *as_numeric_bound_error(zval *bound, const char *argument)
{
    if (!as_is_nan(bound)) {
        return NULL;
    }

    return zend_strpprintf(0, "$%s must be a number, NAN given.", argument);
}

static zend_string *as_between_arg_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *min = zend_read_property(ce, Z_OBJ_P(instance), "min", sizeof("min") - 1, false, NULL);
    zval *max = zend_read_property(ce, Z_OBJ_P(instance), "max", sizeof("max") - 1, false, NULL);

    zend_string *reason = as_numeric_bound_error(min, "min");
    if (reason != NULL) {
        return reason;
    }

    reason = as_numeric_bound_error(max, "max");
    if (reason != NULL) {
        return reason;
    }

    if (as_number_of(min) <= as_number_of(max)) {
        return NULL;
    }

    zend_string *min_str = as_value_to_string(min);
    zend_string *max_str = as_value_to_string(max);
    reason = zend_strpprintf(0, "$min (%s) must be less than or equal to $max (%s).", ZSTR_VAL(min_str), ZSTR_VAL(max_str));
    as_string_release(min_str);
    as_string_release(max_str);

    return reason;
}

static zend_string *as_single_bound_arg_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *bound = zend_read_property(ce, Z_OBJ_P(instance), "value", sizeof("value") - 1, false, NULL);

    return as_numeric_bound_error(bound, "value");
}

static zend_string *as_size_arg_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *min = zend_read_property(ce, Z_OBJ_P(instance), "min", sizeof("min") - 1, false, NULL);
    zval *max = zend_read_property(ce, Z_OBJ_P(instance), "max", sizeof("max") - 1, false, NULL);
    const bool has_min = Z_TYPE_P(min) != IS_NULL;
    const bool has_max = Z_TYPE_P(max) != IS_NULL;

    if (has_min && Z_LVAL_P(min) < 0) {
        return zend_strpprintf(0, "$min must not be negative, " ZEND_LONG_FMT " given.", Z_LVAL_P(min));
    }

    if (has_max && Z_LVAL_P(max) < 0) {
        return zend_strpprintf(0, "$max must not be negative, " ZEND_LONG_FMT " given.", Z_LVAL_P(max));
    }

    if (has_min && has_max && Z_LVAL_P(min) > Z_LVAL_P(max)) {
        return zend_strpprintf(0, "$min (" ZEND_LONG_FMT ") must be less than or equal to $max (" ZEND_LONG_FMT ").", Z_LVAL_P(min), Z_LVAL_P(max));
    }

    return NULL;
}

/* #[In], #[StartsWith] and #[EndsWith] need at least one declared value:
 * an empty list makes the constraint fail every input. */
static zend_string *as_declared_values_error(zval *instance, const char *what)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *values = zend_read_property(ce, Z_OBJ_P(instance), "values", sizeof("values") - 1, false, NULL);

    if (zend_hash_num_elements(Z_ARRVAL_P(values)) > 0) {
        return NULL;
    }

    return zend_strpprintf(0, "at least one %s must be declared.", what);
}

/* A declared numeric prefix/suffix is rendered with its string
 * representation, so a float that stringifies to "" cannot exist; empty
 * strings are the only needless entries: they match every value. */
static zend_string *as_empty_affix_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *values = zend_read_property(ce, Z_OBJ_P(instance), "values", sizeof("values") - 1, false, NULL);
    zval *entry;

    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(values), entry)
    {
        if (Z_TYPE_P(entry) == IS_STRING && Z_STRLEN_P(entry) == 0) {
            return zend_string_init("an empty string matches every value: declare only non-empty values.", sizeof("an empty string matches every value: declare only non-empty values.") - 1, 0);
        }
    }
    ZEND_HASH_FOREACH_END();

    return NULL;
}

/* #[Email(domain: ...)] and #[Url(protocol: ..., domain: ...)]: an empty
 * string or an empty list allows no domain/protocol at all, so the
 * constraint fails every input (with a dangling ": " in the message). */
static zend_string *as_allowed_list_error(zval *allowed, const char *argument)
{
    if (Z_TYPE_P(allowed) == IS_NULL) {
        return NULL;
    }

    if (Z_TYPE_P(allowed) == IS_STRING) {
        if (Z_STRLEN_P(allowed) > 0) {
            return NULL;
        }

        return zend_strpprintf(0, "$%s must not be empty.", argument);
    }

    if (zend_hash_num_elements(Z_ARRVAL_P(allowed)) == 0) {
        return zend_strpprintf(0, "$%s must declare at least one entry.", argument);
    }

    zval *entry;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(allowed), entry)
    {
        if (Z_TYPE_P(entry) == IS_STRING && Z_STRLEN_P(entry) == 0) {
            return zend_strpprintf(0, "$%s must not contain an empty string.", argument);
        }
    }
    ZEND_HASH_FOREACH_END();

    return NULL;
}

static zend_string *as_email_arg_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *domain = zend_read_property(ce, Z_OBJ_P(instance), "domain", sizeof("domain") - 1, false, NULL);

    return as_allowed_list_error(domain, "domain");
}

static zend_string *as_url_arg_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *protocol = zend_read_property(ce, Z_OBJ_P(instance), "protocol", sizeof("protocol") - 1, false, NULL);
    zval *domain = zend_read_property(ce, Z_OBJ_P(instance), "domain", sizeof("domain") - 1, false, NULL);

    zend_string *reason = as_allowed_list_error(protocol, "protocol");

    return reason != NULL ? reason : as_allowed_list_error(domain, "domain");
}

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

static zend_string *as_regex_arg_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *pattern = zend_read_property(ce, Z_OBJ_P(instance), "regex", sizeof("regex") - 1, false, NULL);

    return as_regex_pattern_error(Z_STR_P(pattern));
}

/* The argument rules of a constraint instance: the reason its arguments
 * leave it unsatisfiable (or a no-op), or NULL when they are fine. Exposed
 * as the argError() method, and used by the compile-time check below. */
zend_string *as_constraint_arg_error(zval *constraint)
{
    zend_class_entry *ce = Z_OBJCE_P(constraint);

    if (ce == AS_Fields_Constraints_Between_ce) {
        return as_between_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Max_ce || ce == AS_Fields_Constraints_Min_ce || ce == AS_Fields_Constraints_MultipleOf_ce) {
        return as_single_bound_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Size_ce) {
        return as_size_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_In_ce) {
        return as_declared_values_error(constraint, "value");
    }
    if (ce == AS_Fields_Constraints_StartsWith_ce) {
        zend_string *reason = as_declared_values_error(constraint, "prefix");

        return reason != NULL ? reason : as_empty_affix_error(constraint);
    }
    if (ce == AS_Fields_Constraints_EndsWith_ce) {
        zend_string *reason = as_declared_values_error(constraint, "suffix");

        return reason != NULL ? reason : as_empty_affix_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Email_ce) {
        return as_email_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Url_ce) {
        return as_url_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Regex_ce) {
        return as_regex_arg_error(constraint);
    }

    return NULL;
}

/*
 * Runs the argument rules of a compiled constraint instance. Returns false
 * with a pending ValueError (rewritten into InvalidBaseModelException by the
 * compile step) when an argument makes the constraint unsatisfiable (or a
 * no-op); userland constraints and the constraints
 * whose arguments are always meaningful return true.
 */
bool as_validate_constraint_attribute_args(zval *constraint, as_property_info *property)
{
    zend_string *reason = as_constraint_arg_error(constraint);

    if (reason == NULL) {
        return true;
    }

    zend_throw_exception_ex(zend_ce_value_error, 0, "Attribute \"%s\" on %s::$%s: %s", ZSTR_VAL(Z_OBJCE_P(constraint)->name), ZSTR_VAL(property->model_ce->name), ZSTR_VAL(property->property->name), ZSTR_VAL(reason));
    zend_string_release(reason);

    return false;
}

ZEND_METHOD(AS_Constraint, argError)
{
    zend_string *reason = as_constraint_arg_error(getThis());

    if (reason == NULL) {
        RETURN_NULL();
    }

    RETVAL_STR(reason);
}

static const zend_function_entry as_constraint_arg_error_method[] = {ZEND_ME(AS_Constraint, argError, arginfo_class_AS_Constraint_argError, ZEND_ACC_PUBLIC) ZEND_FE_END};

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

static const zend_function_entry as_constraint_pattern_error_method[] = {ZEND_ME(AS_Constraint, patternError, arginfo_class_AS_Constraint_patternError, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC) ZEND_FE_END};

/*
 * Registers argError() on every constraint that has argument rules, and the
 * static pattern rule on Regex, like the pure-PHP implementation declares
 * them on those classes. The classes are already registered when this runs,
 * during MINIT.
 */
void as_register_constraint_arg_error_methods(void)
{
    zend_class_entry *classes[] = {
        AS_Fields_Constraints_Between_ce,    AS_Fields_Constraints_Max_ce,      AS_Fields_Constraints_Min_ce,   AS_Fields_Constraints_MultipleOf_ce, AS_Fields_Constraints_Size_ce,  AS_Fields_Constraints_In_ce,
        AS_Fields_Constraints_StartsWith_ce, AS_Fields_Constraints_EndsWith_ce, AS_Fields_Constraints_Email_ce, AS_Fields_Constraints_Url_ce,        AS_Fields_Constraints_Regex_ce,
    };

    for (size_t i = 0; i < sizeof(classes) / sizeof(classes[0]); i++) {
        zend_register_functions(classes[i], as_constraint_arg_error_method, &classes[i]->function_table, MODULE_PERSISTENT);
    }

    zend_register_functions(AS_Fields_Constraints_Regex_ce, as_constraint_pattern_error_method, &AS_Fields_Constraints_Regex_ce->function_table, MODULE_PERSISTENT);
}
