#include "as_constraint.h"
#include "as_base_constraint.h"
#include "as_config_aware_constraint.h"
#include "as_dependency.h"
#include "as_field.h"
#include "as_union.h"
#include "constraints/as_arg_rule_helpers.h"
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
#include "../as_call_configs.h"
#include "../as_depends.h"
#include "../as_exception.h"
#include "../as_globals.h"
#include "../as_model_configs.h"
#include "../helpers/as_error_messages.h"
#include "Zend/zend_API.h"
#include "Zend/zend_exceptions.h"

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

static void as_set_configs_if_aware(zval *constraint, as_property_info *property);
static void add_invalid_custom_error_message(zval *constraint, as_field *field, as_property_info *property, zval *errors);

/*
 * ConfigAwareConstraint constraints receive the resolved configs of what they
 * constrain before validate() runs (and thus before message()): the owning
 * ModelConfigs for a property, and the CallConfigs of the callable for a
 * call() parameter. Exceptions thrown by setConfigs() propagate to the caller
 * like model hook errors.
 */
static void as_set_configs_if_aware(zval *constraint, as_property_info *property)
{
    zend_class_entry *ce = Z_OBJCE_P(constraint);
    if (!instanceof_function(ce, AS_Fields_ConfigAwareConstraint_ce)) {
        return;
    }

    zval configs;

    if (property->model != NULL) {
        as_model_configs_properties properties;
        as_get_model_configs(&configs, property->model, &properties, true);
    } else if (property->configs != NULL) {
        as_build_call_configs(&configs, property->configs);
    } else {
        return;
    }

    if (UNEXPECTED(EG(exception) != NULL)) {
        return;
    }

    zend_function *set_configs = zend_hash_str_find_ptr(&ce->function_table, "setconfigs", sizeof("setconfigs") - 1);
    ZEND_ASSERT(set_configs != NULL);

    zend_call_known_instance_method_with_1_params(set_configs, Z_OBJ_P(constraint), NULL, &configs);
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

as_dependency_result as_resolve_dependency_constraint(zval *constraint, as_field *field, as_property_info *property, zval *value)
{
    zend_class_entry *ce = Z_OBJCE_P(constraint);

    as_set_configs_if_aware(constraint, property);
    if (UNEXPECTED(EG(exception) != NULL)) {
        return AS_DEPENDENCY_FAILED;
    }

    zend_function *set_field_name = zend_hash_str_find_ptr(&ce->function_table, "setfieldname", sizeof("setfieldname") - 1);
    ZEND_ASSERT(set_field_name != NULL);

    zval field_name;
    if (field->name != NULL) {
        ZVAL_STR_COPY(&field_name, field->name);
    } else {
        ZVAL_NULL(&field_name);
    }

    zend_call_known_instance_method_with_1_params(set_field_name, Z_OBJ_P(constraint), NULL, &field_name);
    zval_ptr_dtor(&field_name);
    if (UNEXPECTED(EG(exception) != NULL)) {
        return AS_DEPENDENCY_FAILED;
    }

    zval callable;
    array_init_size(&callable, 2);
    Z_ADDREF_P(constraint);
    add_next_index_zval(&callable, constraint);
    add_next_index_stringl(&callable, "resolve", sizeof("resolve") - 1);

    zval resolved;
    ZVAL_UNDEF(&resolved);
    const bool built = as_dependency_build(&callable, AS_G(dependencies), "constraint", field->name, &resolved);
    zval_ptr_dtor(&callable);

    if (!built) {
        if (EG(exception) != NULL && instanceof_function(EG(exception)->ce, class_AS_Exceptions_NoValueFoundException)) {
            zend_clear_exception();
            if (Z_TYPE(resolved) != IS_UNDEF) {
                zval_ptr_dtor(&resolved);
            }
            return AS_DEPENDENCY_MISSING;
        }
        if (Z_TYPE(resolved) != IS_UNDEF) {
            zval_ptr_dtor(&resolved);
        }
        return AS_DEPENDENCY_FAILED;
    }

    if (Z_TYPE_P(value) != IS_UNDEF) {
        zval_ptr_dtor(value);
    }
    ZVAL_COPY_VALUE(value, &resolved);
    field->value = value;

    return AS_DEPENDENCY_FOUND;
}

bool as_validate_userland_constraint(zval *constraint, as_field *field, as_property_info *property, zval *errors)
{
    zend_class_entry *ce = Z_OBJCE_P(constraint);

    if (!instanceof_function(ce, AS_Fields_Dependency_ce)) {
        as_set_configs_if_aware(constraint, property);
        if (UNEXPECTED(EG(exception) != NULL)) {
            return false;
        }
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
 * constructors only enforce their stub signatures; the rule of each
 * constraint (as_Between_arg_error(), as_Regex_arg_error(), ...) rejects the
 * arguments that would make it unsatisfiable or a no-op, which would
 * otherwise stay silent forever. The rule lives next to the class it belongs
 * to, the pieces several constraints share live in as_arg_rule_helpers.h, and
 * the mapping below is all this file knows about them.
 *
 * Each rule returns the reason its arguments are unusable, or NULL when they
 * are fine, so the same code answers the public argError() of a constraint
 * and the compile-time check that turns the reason into an exception.
 * ========================================================================= */

/* The argument rule of a constraint instance: the reason its arguments
 * leave it unsatisfiable (or a no-op), or NULL when they are fine. Exposed
 * as the argError() method, and used by the compile-time check below. */
zend_string *as_constraint_arg_error(zval *constraint)
{
    zend_class_entry *ce = Z_OBJCE_P(constraint);

    if (ce == AS_Fields_Constraints_Between_ce) {
        return as_Between_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Max_ce || ce == AS_Fields_Constraints_Min_ce || ce == AS_Fields_Constraints_MultipleOf_ce) {
        return as_single_bound_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Size_ce) {
        return as_Size_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_In_ce) {
        return as_declared_values_error(constraint, "value");
    }
    if (ce == AS_Fields_Constraints_StartsWith_ce) {
        return as_StartsWith_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_EndsWith_ce) {
        return as_EndsWith_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Email_ce) {
        return as_Email_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Url_ce) {
        return as_Url_arg_error(constraint);
    }
    if (ce == AS_Fields_Constraints_Regex_ce) {
        return as_Regex_arg_error(constraint);
    }
    if (ce == AS_Fields_Union_ce) {
        return as_Union_arg_error(constraint);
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
bool as_validate_constraint_attribute_args(zval *constraint, zend_string *target)
{
    zend_string *reason = as_constraint_arg_error(constraint);

    if (reason == NULL) {
        return true;
    }

    zend_throw_exception_ex(zend_ce_value_error, 0, "Attribute \"%s\" on %s: %s", ZSTR_VAL(Z_OBJCE_P(constraint)->name), ZSTR_VAL(target), ZSTR_VAL(reason));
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

/* Regex::patternError(): the compile-time pattern rule, callable on its own.
 * The handler lives with the rule, in as_regex.c. */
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
