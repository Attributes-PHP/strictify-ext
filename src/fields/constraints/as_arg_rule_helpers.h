#ifndef AS_FIELDS_CONSTRAINTS_ARG_RULE_HELPERS_H
#define AS_FIELDS_CONSTRAINTS_ARG_RULE_HELPERS_H

#include "php.h"
#include "../../helpers/as_error_messages.h"
#include "../../helpers/as_wrappers.h"
#include <math.h>

/*
 * The argument rules several constraints share: each returns the reason the
 * declared arguments are unusable, or NULL when they are fine, as a full
 * sentence (it is also the answer of the constraint's argError() method).
 *
 * A rule that belongs to a single constraint lives next to that class, as
 * as_Between_arg_error() / as_Regex_arg_error() and friends; the pieces two or
 * more of them reuse live here. as_constraint.c only maps a class to its rule.
 *
 * Header-only, like as_pattern_helpers.h: the unit build links one constraint
 * source per test, so a shared helper must not need a translation unit of its
 * own.
 */

static zend_always_inline double as_number_of(zval *value)
{
    return Z_TYPE_P(value) == IS_LONG ? (double)Z_LVAL_P(value) : Z_DVAL_P(value);
}

/* Rejects NAN bounds: every comparison against NAN is false, so a NAN bound
 * silently turns the constraint into an always-fail (or, for Max/Min, an
 * always-pass) rule. */
static zend_always_inline zend_string *as_numeric_bound_error(zval *bound, const char *argument)
{
    if (Z_TYPE_P(bound) != IS_DOUBLE || !isnan(Z_DVAL_P(bound))) {
        return NULL;
    }

    return zend_strpprintf(0, "$%s must be a number, NAN given.", argument);
}

/* The same rule for the constraints with a single $value bound: #[Max],
 * #[Min] and #[MultipleOf]. */
static zend_always_inline zend_string *as_single_bound_arg_error(zval *instance)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *bound = zend_read_property(ce, Z_OBJ_P(instance), "value", sizeof("value") - 1, false, NULL);

    return as_numeric_bound_error(bound, "value");
}

/* #[In], #[StartsWith] and #[EndsWith] need at least one declared value: an
 * empty list makes the constraint fail every input. */
static zend_always_inline zend_string *as_declared_values_error(zval *instance, const char *what)
{
    zend_class_entry *ce = Z_OBJCE_P(instance);
    zval *values = zend_read_property(ce, Z_OBJ_P(instance), "values", sizeof("values") - 1, false, NULL);

    if (zend_hash_num_elements(Z_ARRVAL_P(values)) > 0) {
        return NULL;
    }

    return zend_strpprintf(0, "at least one %s must be declared.", what);
}

/* A declared numeric prefix/suffix is rendered with its string
 * representation, so empty strings are the only needless entries: they match
 * every value. */
static zend_always_inline zend_string *as_empty_affix_error(zval *instance)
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
 * string or an empty list allows no domain/protocol at all. */
static zend_always_inline zend_string *as_allowed_list_error(zval *allowed, const char *argument)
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

#endif /* AS_FIELDS_CONSTRAINTS_ARG_RULE_HELPERS_H */
