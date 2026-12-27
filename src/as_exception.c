#include "as_exception.h"
#include "Zend/zend_API.h"
#include "Zend/zend_exceptions.h"
#include "Zend/zend_interfaces.h"
#include "Zend/zend_types.h"

zend_class_entry *class_AS_Exceptions_StrictifyThrowable;
zend_class_entry *class_AS_Exceptions_ValidationException;
zend_class_entry *class_AS_Exceptions_InvalidBaseModelException;
zend_class_entry *class_AS_Exceptions_MaxDepthException;
zend_class_entry *class_AS_Exceptions_CallException;
zend_class_entry *class_AS_Exceptions_NotFoundException;
zend_class_entry *class_AS_Exceptions_NoValueFoundException;
zend_class_entry *class_AS_Exceptions_InvalidDependencyException;

static void register_StrictifyThrowable_interface(void);
static void register_ValidationException_class(void);
static void register_InvalidBaseModelException_class(void);
static void register_MaxDepthException_class(void);
static void register_CallException_class(void);
static void register_NotFoundException_class(void);
static void register_NoValueFoundException_class(void);
static void register_InvalidDependencyException_class(void);

void as_register_all_exception_classes(void)
{
    register_StrictifyThrowable_interface();
    register_ValidationException_class();
    register_InvalidBaseModelException_class();
    register_MaxDepthException_class();
    register_CallException_class();
    register_NotFoundException_class();
    register_NoValueFoundException_class();
    register_InvalidDependencyException_class();
    ZEND_ASSERT(class_AS_Exceptions_StrictifyThrowable != NULL && class_AS_Exceptions_ValidationException != NULL && class_AS_Exceptions_InvalidBaseModelException != NULL);
}

void as_throw_validation_exception(zval *errors)
{
    zval exception_val;

    object_init_ex(&exception_val, class_AS_Exceptions_ValidationException);
    zend_call_method_with_1_params(Z_OBJ(exception_val), class_AS_Exceptions_ValidationException, NULL, "__construct", NULL, errors);
    zend_throw_exception_object(&exception_val);
}

/*
 * The marker the four classes share, so one catch covers every error the
 * extension raises on purpose. They cannot share a parent: a malformed model,
 * an exceeded nesting limit and an unbuildable argument list are programming
 * errors (\Error family, like the engine's own TypeError/ValueError), while a
 * failed validation is a data error (\Exception family, like JsonException).
 */
static void register_StrictifyThrowable_interface(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Exceptions", "StrictifyThrowable", class_AS_Exceptions_StrictifyThrowable_methods);
    class_AS_Exceptions_StrictifyThrowable = zend_register_internal_interface(&ce);
    zend_class_implements(class_AS_Exceptions_StrictifyThrowable, 1, zend_ce_throwable);
}

static void register_InvalidBaseModelException_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Exceptions", "InvalidBaseModelException", class_AS_Exceptions_InvalidBaseModelException_methods);
    class_AS_Exceptions_InvalidBaseModelException = zend_register_internal_class_ex(&ce, zend_ce_error);
    zend_class_implements(class_AS_Exceptions_InvalidBaseModelException, 1, class_AS_Exceptions_StrictifyThrowable);
}

static void register_MaxDepthException_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Exceptions", "MaxDepthException", class_AS_Exceptions_MaxDepthException_methods);
    class_AS_Exceptions_MaxDepthException = zend_register_internal_class_ex(&ce, zend_ce_error);
    zend_class_implements(class_AS_Exceptions_MaxDepthException, 1, class_AS_Exceptions_StrictifyThrowable);
}

static void register_CallException_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Exceptions", "CallException", class_AS_Exceptions_CallException_methods);
    class_AS_Exceptions_CallException = zend_register_internal_class_ex(&ce, zend_ce_argument_count_error);
    zend_class_implements(class_AS_Exceptions_CallException, 1, class_AS_Exceptions_StrictifyThrowable);
}

/*
 * A point marked #[Depends] whose definition cannot build a value: the marker
 * asks for a callable factory, so a definition holding a plain value is a
 * wiring mistake rather than a data error.
 */
static void register_InvalidDependencyException_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Exceptions", "InvalidDependencyException", class_AS_Exceptions_InvalidDependencyException_methods);
    class_AS_Exceptions_InvalidDependencyException = zend_register_internal_class_ex(&ce, zend_ce_error);
    zend_class_implements(class_AS_Exceptions_InvalidDependencyException, 1, class_AS_Exceptions_StrictifyThrowable);
}

/*
 * A container lookup that finds no definition. call() and the nested model
 * fallback catch it to fall back to their own "Field is required" /
 * "Must be <class>" errors, so a payload never changes shape because a
 * service is absent.
 */
static void register_NotFoundException_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Exceptions", "NotFoundException", class_AS_Exceptions_NotFoundException_methods);
    class_AS_Exceptions_NotFoundException = zend_register_internal_class_ex(&ce, zend_ce_exception);
    zend_class_implements(class_AS_Exceptions_NotFoundException, 1, class_AS_Exceptions_StrictifyThrowable);
}

static void register_NoValueFoundException_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Exceptions", "NoValueFoundException", class_AS_Exceptions_NoValueFoundException_methods);
    class_AS_Exceptions_NoValueFoundException = zend_register_internal_class_ex(&ce, class_AS_Exceptions_NotFoundException);
}

static void register_ValidationException_class(void)
{
    zend_class_entry ce;
    INIT_NS_CLASS_ENTRY(ce, "Attributes\\Strictify\\Exceptions", "ValidationException", class_AS_Exceptions_ValidationException_methods);
    class_AS_Exceptions_ValidationException = zend_register_internal_class_ex(&ce, zend_ce_exception);
    zend_class_implements(class_AS_Exceptions_ValidationException, 1, class_AS_Exceptions_StrictifyThrowable);

    zval property_allErrors_default_value;
    ZVAL_EMPTY_ARRAY(&property_allErrors_default_value);
    zend_string *property_allErrors_name = zend_string_init("allErrors", sizeof("allErrors") - 1, 1);
    zend_declare_typed_property(class_AS_Exceptions_ValidationException, property_allErrors_name, &property_allErrors_default_value, ZEND_ACC_PRIVATE, NULL, (zend_type)ZEND_TYPE_INIT_MASK(MAY_BE_ARRAY));
    zend_string_release(property_allErrors_name);
}

ZEND_METHOD(AS_Exceptions_ValidationException, __construct)
{
    zval *all_errors;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY(all_errors)
    ZEND_PARSE_PARAMETERS_END();

    zend_object *this = Z_OBJ_P(getThis());

    zend_update_property(class_AS_Exceptions_ValidationException, this, "allErrors", sizeof("allErrors") - 1, all_errors);

    zval default_error_message;
    ZVAL_STRING(&default_error_message, "Invalid data");
    zend_call_method_with_1_params(this, zend_ce_exception, NULL, "__construct", NULL, &default_error_message);
    zval_ptr_dtor(&default_error_message);
}

ZEND_METHOD(AS_Exceptions_ValidationException, getErrors)
{
    zval *allErrors, rv;
    zend_object *this = Z_OBJ_P(getThis());

    allErrors = zend_read_property(class_AS_Exceptions_ValidationException, this, "allErrors", sizeof("allErrors") - 1, 0, &rv);

    if (Z_TYPE_P(allErrors) == IS_NULL) {
        array_init(return_value);
        return;
    }

    RETURN_ZVAL(allErrors, 1, 0);
}

void as_convert_attribute_exception(void)
{
    zend_object *exception = EG(exception);

    if (exception == NULL) {
        return;
    }

    zend_class_entry *ce = exception->ce;
    if (!instanceof_function(ce, zend_ce_type_error) && !instanceof_function(ce, zend_ce_value_error)) {
        return;
    }

    /* Reading through the object's own class: the inherited Exception::$message
     * is not readable with the base class as scope. */
    zval rv;
    zval *message = zend_read_property(ce, exception, "message", sizeof("message") - 1, 1, &rv);
    zend_string *text = message != NULL && Z_TYPE_P(message) == IS_STRING ? zend_string_copy(Z_STR_P(message)) : NULL;

    /* Detach instead of clearing: the original keeps its reference to become
     * the previous exception of the wrapper, as the declaration error does in
     * the pure-PHP implementation. The message is copied with its length
     * because a declaration error can name an anonymous class, whose name
     * carries a NUL byte that a formatted message would cut off. */
    EG(exception) = NULL;

    zend_object *wrapper;
    if (text == NULL) {
        wrapper = zend_throw_exception(class_AS_Exceptions_InvalidBaseModelException, "The model declaration is invalid.", 0);
    } else {
        wrapper = zend_throw_exception(class_AS_Exceptions_InvalidBaseModelException, "", 0);
        zend_update_property_stringl(class_AS_Exceptions_InvalidBaseModelException, wrapper, "message", sizeof("message") - 1, ZSTR_VAL(text), ZSTR_LEN(text));
        zend_string_release(text);
    }

    zend_exception_set_previous(wrapper, exception);
}
