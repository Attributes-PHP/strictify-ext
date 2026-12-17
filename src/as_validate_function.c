#include "as_validate_function.h"
#include "as_compiled_model.h"
#include "as_globals.h"
#include "as_exception.h"
#include "as_base_model.h"
#include "as_model_configs.h"
#include "Zend/zend_API.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_portability.h"
#include "Zend/zend_types.h"
#include "php.h"

zend_result as_hydrate_model(zval *raw_data, zval *model, zend_string *parent_path)
{
    // The compiled plan carries the parsed ModelConfigs and the hook
    // override check; only a model overriding a hook pays for the
    // ModelConfigs object
    as_compiled_model *plan = as_get_root_compiled_model(model);
    if (UNEXPECTED(plan == NULL)) {
        return FAILURE;
    }

    zval configs_obj;
    ZVAL_UNDEF(&configs_obj);

    if (plan->hooks_overridden) {
        as_model_configs_properties hook_properties;
        as_get_model_configs(&configs_obj, model, &hook_properties, true);
        if (UNEXPECTED(EG(exception) != NULL)) {
            zval_ptr_dtor(&configs_obj);
            return FAILURE;
        }

        as_call_before_validation_hook(model, raw_data, &configs_obj);
        if (EG(exception)) {
            zval_ptr_dtor(&configs_obj);
            return FAILURE;
        }
    }

    zval errors;
    array_init(&errors);

    // The plan caches the declared ModelConfigs, the run decides the mode: a
    // model left at the default follows the run, not #[ModelConfigs] defaults
    as_model_configs_properties configs = plan->configs;
    configs.strict = as_model_configs_strict(&plan->configs);

    if (!as_compiled_validate_model(raw_data, model, &configs, &errors, parent_path)) {
        // A failure with a pending exception comes from a thrown error
        // (unbuildable attribute spec, class not found, hook exception):
        // let it propagate instead of masking it with an empty
        // ValidationException
        if (UNEXPECTED(EG(exception) != NULL)) {
            zval_ptr_dtor(&configs_obj);
            zval_ptr_dtor(&errors);
            return FAILURE;
        }

        ZEND_ASSERT(zend_hash_num_elements(Z_ARRVAL_P(&errors)) > 0);

        as_throw_validation_exception(&errors);
        zval_ptr_dtor(&configs_obj);
        zval_ptr_dtor(&errors);
        return FAILURE;
    }

    if (plan->hooks_overridden) {
        as_call_after_validation_hook(model, raw_data, &configs_obj);
        zval_ptr_dtor(&configs_obj);
    }
    zval_ptr_dtor(&errors);

    if (UNEXPECTED(EG(exception) != NULL)) {
        return FAILURE;
    }

    return SUCCESS;
}

/* Function implementation for validate */
ZEND_FUNCTION(validate)
{
    zval *raw_data;
    zval *model;
    zend_long max_depth = AS_MAX_VALIDATION_DEPTH;

    ZEND_PARSE_PARAMETERS_START(2, 3)
    Z_PARAM_ARRAY(raw_data)
    Z_PARAM_OBJECT_OF_CLASS(model, AS_BaseModel_ce)
    Z_PARAM_OPTIONAL
    Z_PARAM_LONG(max_depth)
    ZEND_PARSE_PARAMETERS_END();

    if (max_depth < 1) {
        zend_argument_value_error(3, "must be greater than 0, " ZEND_LONG_FMT " given", max_depth);
        RETURN_THROWS();
    }

    uint32_t previous_limit = as_apply_validation_depth_limit(max_depth);
    as_run_strict_state previous_strict;
    as_apply_run_strict(NULL, &previous_strict);
    zend_result result = as_hydrate_model(raw_data, model, NULL);
    as_restore_run_strict(&previous_strict);
    as_restore_validation_depth_limit(previous_limit);

    if (result == FAILURE) {
        RETURN_THROWS();
    }

    RETURN_COPY(model);
}

/*
 * The nesting limit only changes for the duration of one run, so a hook that
 * calls validate() again starts from the default unless it passes its own
 * $maxDepth.
 */
uint32_t as_apply_validation_depth_limit(zend_long limit)
{
    const uint32_t previous = AS_G(validation_depth_limit);

    AS_G(validation_depth_limit) = (uint32_t)limit;

    return previous;
}

void as_restore_validation_depth_limit(uint32_t previous)
{
    AS_G(validation_depth_limit) = previous;
}

/*
 * The mode of the run, resolved before it is entered: the $strict argument,
 * else the strict_types of the file that calls call() or validate(). A run
 * nested in another does not inherit its mode — each one stands on its own, the
 * way a #[CallConfigs(strict:)] or a #[ModelConfigs(strict:)] of its target
 * always wins. Only the parameters of a #[Depends] factory follow the run that
 * resolves them, since they are not the caller's own call.
 */
bool as_apply_run_strict(const bool *explicit_mode, as_run_strict_state *previous)
{
    previous->strict = AS_G(run_strict);
    previous->active = AS_G(run_strict_active);

    AS_G(run_strict) = explicit_mode != NULL ? *explicit_mode : ZEND_ARG_USES_STRICT_TYPES();
    AS_G(run_strict_active) = true;

    return AS_G(run_strict);
}

void as_restore_run_strict(const as_run_strict_state *previous)
{
    AS_G(run_strict) = previous->strict;
    AS_G(run_strict_active) = previous->active;
}

bool as_run_strict_mode(void)
{
    return AS_G(run_strict_active) ? AS_G(run_strict) : ZEND_ARG_USES_STRICT_TYPES();
}
