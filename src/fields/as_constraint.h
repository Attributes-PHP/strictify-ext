#ifndef AS_FIELDS_Constraint_H
#define AS_FIELDS_Constraint_H

#include "php.h"
#include "../helpers/as_structs.h"

/* Class entry */
extern zend_class_entry *AS_Fields_Constraint_ce;

typedef enum {
    AS_DEPENDENCY_FAILED = -1,
    AS_DEPENDENCY_MISSING = 0,
    AS_DEPENDENCY_FOUND = 1,
} as_dependency_result;

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Fields_Constraint_validate, 0, 1, _IS_BOOL, 0)
ZEND_ARG_TYPE_INFO(0, value, IS_MIXED, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Fields_Constraint_message, 0, 0, IS_STRING, 0)
ZEND_END_ARG_INFO()

static const zend_function_entry class_AS_Fields_Constraint_methods[] = {ZEND_ABSTRACT_ME_WITH_FLAGS(AS_Fields_Constraint, validate, arginfo_class_AS_Fields_Constraint_validate, ZEND_ACC_PUBLIC | ZEND_ACC_ABSTRACT)
                                                                             ZEND_ABSTRACT_ME_WITH_FLAGS(AS_Fields_Constraint, message, arginfo_class_AS_Fields_Constraint_message, ZEND_ACC_PUBLIC | ZEND_ACC_ABSTRACT)
                                                                                 ZEND_FE_END};

/* Registration function */
void as_register_Constraint_interface(void);

/* Validation logic for userland Constraint implementations: calls the
 * instance's validate() and, on failure, message() methods. */
bool as_validate_userland_constraint(zval *constraint, as_field *field, as_property_info *property, zval *errors);
as_dependency_result as_resolve_dependency_constraint(zval *constraint, as_field *field, as_property_info *property, zval *value);

/* Argument rules of a compiled built-in constraint instance, run once per
 * declaration compile: rejects the arguments that would make the constraint
 * unsatisfiable or a no-op (inverted or NAN bounds, empty value lists,
 * invalid regex patterns, empty domain lists). $target names the declaration
 * the attribute sits on, e.g. "User::$age" or "parameter $age of f()".
 * Returns false with a pending ValueError, which the compile step rewrites
 * into InvalidBaseModelException: the arguments belong to the declaration. */
bool as_validate_constraint_attribute_args(zval *constraint, zend_string *target);

/* The same rules, as the answer of the constraint's argError() method: the
 * reason its arguments leave it unsatisfiable, or NULL. */
zend_string *as_constraint_arg_error(zval *constraint);

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Constraint_argError, 0, 0, IS_STRING, 1)
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Constraint, argError);

/* Registers argError() on the constraints that declare argument rules, and
 * the static pattern rule on Regex (see constraints/as_regex.h). */
void as_register_constraint_arg_error_methods(void);

#endif /* AS_FIELDS_Constraint_H */
