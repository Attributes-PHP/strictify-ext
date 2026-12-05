#ifndef AS_Fields_Constraints_Regex_H
#define AS_Fields_Constraints_Regex_H

#include "php.h"
#include "../../helpers/as_structs.h"

/* Class entry */
extern zend_class_entry *AS_Fields_Constraints_Regex_ce;

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_Fields_Constraints_Regex___construct, 0, 0, 1)
ZEND_ARG_TYPE_INFO(0, regex, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Fields_Constraints_Regex, __construct);

/* argError() and patternError() are registered by as_constraint.c, on every
 * constraint that has argument rules and on this class, once every class
 * exists. */
static const zend_function_entry class_AS_Fields_Constraints_Regex_methods[] = {ZEND_ME(AS_Fields_Constraints_Regex, __construct, arginfo_class_AS_Fields_Constraints_Regex___construct, ZEND_ACC_PUBLIC) ZEND_FE_END};

/* Validation logic: returns true when the field value satisfies the
 * constraint, false after appending the constraint error message. */
bool as_validate_Regex_constraint(zval *constraint, as_field *field, as_property_info *property, zval *errors);

/* Registration function */
void as_register_Regex_class(void);
zend_always_inline static void add_invalid_regex_error_message(zval *regex, as_field *field, as_property_info *property, zval *errors);

/* Why a preg pattern is unusable, or NULL when it compiles: the answer of
 * Regex::patternError() and of the argument rule below. */
zend_string *as_regex_pattern_error(zend_string *pattern);

/* The argument rule: the reason the declared pattern is unusable, or NULL
 * when it compiles. */
zend_string *as_Regex_arg_error(zval *instance);

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Constraint_patternError, 0, 1, IS_STRING, 1)
ZEND_ARG_TYPE_INFO(0, pattern, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Constraint, patternError);

#endif /* AS_Fields_Constraints_Regex_H */
