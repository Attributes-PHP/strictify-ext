#ifndef AS_CONTAINER_H
#define AS_CONTAINER_H

#include "php.h"
#include "as_compiled_model.h"

/* Class entry */
extern zend_class_entry *AS_Container_ce;

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_Container___construct, 0, 0, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, definitions, IS_ARRAY, 0, "[]")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Container_get, 0, 2, IS_MIXED, 0)
ZEND_ARG_TYPE_MASK(0, id, MAY_BE_STRING | MAY_BE_LONG, NULL)
/* The class list is stringified: the spaces clang-format would add around the
 * pipe become part of the resolved class names, so the line stays untouched. */
/* clang-format off */
ZEND_ARG_OBJ_TYPE_MASK(0, reflection, ReflectionParameter|ReflectionProperty, 0, NULL)
/* clang-format on */
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Container_has, 0, 2, _IS_BOOL, 0)
ZEND_ARG_TYPE_MASK(0, id, MAY_BE_STRING | MAY_BE_LONG, NULL)
/* clang-format off */
ZEND_ARG_OBJ_TYPE_MASK(0, reflection, ReflectionParameter|ReflectionProperty, 0, NULL)
/* clang-format on */
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Container, __construct);
ZEND_METHOD(AS_Container, get);
ZEND_METHOD(AS_Container, has);

static const zend_function_entry class_AS_Container_methods[] = {ZEND_ME(AS_Container, __construct, arginfo_class_AS_Container___construct, ZEND_ACC_PUBLIC)
                                                                     ZEND_ME(AS_Container, get, arginfo_class_AS_Container_get, ZEND_ACC_PUBLIC) ZEND_ME(AS_Container, has, arginfo_class_AS_Container_has, ZEND_ACC_PUBLIC)
                                                                         ZEND_FE_END};

/*
 * Outcome of a container lookup: the definition exists, the container has no
 * definition for the id (a caught NotFoundException), or the lookup itself
 * failed with a pending exception the caller must propagate.
 */
typedef enum {
    AS_CONTAINER_FAILED = -1,
    AS_CONTAINER_MISSING = 0,
    AS_CONTAINER_FOUND = 1,
} as_container_result;

/* Registration function */
void as_register_Container_class(void);

/*
 * Asks a container for $id, handing over the declaration the id belongs to.
 * On AS_CONTAINER_FOUND, $out owns the resolved value; on AS_CONTAINER_FAILED
 * an exception is pending; on AS_CONTAINER_MISSING $out stays undefined.
 */
as_container_result as_container_get(zval *container, zval *id, zval *reflection, zval *out);

/*
 * Looks $field up in the container of the current run. Returns
 * AS_CONTAINER_MISSING when the run has no container, so a validate() without
 * $dependencies behaves exactly as before.
 */
as_container_result as_container_fetch_property(as_compiled_field *field, zval *out);

/*
 * Resolves $id from a dependencies source: a plain array, or a Container asked
 * with the declaration behind the id, the ReflectionParameter of $callable's
 * $index-th parameter. On AS_CONTAINER_FOUND, $out owns the value.
 */
as_container_result as_dependency_fetch(zval *source, zend_string *id, zval *callable, uint32_t index, zval *out);

/*
 * Builds the ReflectionParameter of $callable's $index-th parameter, or the
 * ReflectionProperty of $ce::$name. Returns false with a pending exception
 * when the object cannot be built.
 */
bool as_reflection_parameter(zval *callable, uint32_t index, zval *out);
bool as_reflection_property(zend_class_entry *ce, zend_string *name, zval *out);

/*
 * Applies a $dependencies argument for the duration of one validate()/call()
 * run. Returns the previous container, which the caller restores once the run
 * is over, so a hook that validates again starts without one.
 */
zval *as_apply_dependencies(zval *dependencies);
void as_restore_dependencies(zval *previous);

#endif /* AS_CONTAINER_H */
