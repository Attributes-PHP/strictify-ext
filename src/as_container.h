#ifndef AS_CONTAINER_H
#define AS_CONTAINER_H

#include "php.h"
#include "as_compiled_model.h"
#include "as_container_interface.h"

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

ZEND_METHOD(AS_Container, __construct);
ZEND_METHOD(AS_Container, get);

static const zend_function_entry class_AS_Container_methods[] = {ZEND_ME(AS_Container, __construct, arginfo_class_AS_Container___construct, ZEND_ACC_PUBLIC)
                                                                     ZEND_ME(AS_Container, get, arginfo_class_AS_Container_get, ZEND_ACC_PUBLIC) ZEND_FE_END};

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
 * Asks a container for $id on behalf of a declaration whose native hint is
 * $type, handing over the declaration in $reflection and — for a
 * TypeHintContainer — a descriptor of the type arm currently being tried as a
 * third get() argument.
 *
 * The descriptor is a Type enum case for a builtin arm (Type::int,
 * Type::string, Type::array, Type::null, ...), the full-namespace class name
 * string for a class/interface/enum arm, an Intersection attribute instance
 * (its ->of listing the member class names) for an intersection, or NULL for
 * an untyped or mixed declaration.
 *
 * For a TypeHintContainer, a union hint is tried arm by arm in validation
 * order: the class arms in declaration order first, then the builtin arms in
 * the engine's coercion order (int, float, string, bool, array, object,
 * null). The first arm the container serves wins; a caught NotFoundException
 * moves to the next arm, and any other exception propagates. The value still
 * passes the usual type-hint validation afterwards, exactly like a plain
 * lookup. Any other hint is a single call carrying the hint's own descriptor.
 *
 * Any other container — the built-in Container and every other
 * ContainerInterface implementation — keeps the plain calling convention:
 * one call, no type context, no arm iteration.
 *
 * On AS_CONTAINER_FOUND, $out owns the resolved value; on AS_CONTAINER_FAILED
 * an exception is pending; on AS_CONTAINER_MISSING $out stays undefined.
 */
as_container_result as_container_fetch_typed(zval *container, zval *id, zval *reflection, zend_type type, zval *out);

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

/* The ext/reflection class entries, looked up by name (ext/reflection does
 * not export them). Shared with the TypeHintContainer implementation. */
zend_class_entry *reflection_parameter_class(void);
zend_class_entry *reflection_property_class(void);

/*
 * The lookup shared by Container::get() and TypeHintContainer::get():
 * validates the reflection and finds $id in the object's definitions.
 * Returns the definition (borrowed) on success, or NULL with a pending
 * exception (a type error for a bad reflection, NotFoundException for an
 * id the container does not hold).
 */
zval *as_container_find_definition(zval *object, zval *id, zval *reflection);

/*
 * Applies a $dependencies argument for the duration of one validate()/call()
 * run. Returns the previous container, which the caller restores once the run
 * is over, so a hook that validates again starts without one.
 */
zval *as_apply_dependencies(zval *dependencies);
void as_restore_dependencies(zval *previous);

#endif /* AS_CONTAINER_H */
