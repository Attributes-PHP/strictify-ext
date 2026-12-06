#ifndef AS_FIELDS_Union_H
#define AS_FIELDS_Union_H

#include "php.h"
#include "../helpers/as_structs.h"

/* Class entry */
extern zend_class_entry *AS_Fields_Union_ce;

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_Fields_Union___construct, 0, 0, 0)
ZEND_ARG_VARIADIC_INFO(0, of)
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Fields_Union, __construct);

static const zend_function_entry class_AS_Fields_Union_methods[] = {ZEND_ME(AS_Fields_Union, __construct, arginfo_class_AS_Fields_Union___construct, ZEND_ACC_PUBLIC) ZEND_FE_END};

/*
 * Scalar whole-value validation: when a Union attribute is declared
 * directly on a non-array property (int|float, string, mixed, untyped),
 * the constraint dispatch calls this and the value must match at least
 * one arm exactly, or coerce into one in the declared order when the model
 * is loose. Array values are rejected here with a ValueError: array element
 * specs belong inside Sequence(of: ...) or Dict(of: ...).
 */
bool as_validate_Union_scalar(zval *constraint, as_field *field, as_property_info *property, zval *errors);

/*
 * The argument rule of a Union instance: one type names no alternative, so at
 * least two are required. A bitmask arm counts one type per bit, so
 * T_BOOL | T_INT declares two. Returns the reason, or NULL when the arms are
 * fine.
 */
zend_string *as_Union_arg_error(zval *constraint);

/*
 * Compile-time consistency rule: a Union attribute declared directly on a
 * property whose native hint is a union must repeat the hint's type-hints
 * exactly (order-insensitive, ignoring nullability). Throws
 * InvalidBaseModelException and returns false on mismatch.
 */
bool as_check_union_matches_hint(zval *union_instance, zend_type hint, zend_class_entry *declaring_ce, zend_string *prop_name);

/* Registration function */
void as_register_Union_class(void);

#endif /* AS_FIELDS_Union_H */
