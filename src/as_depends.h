#ifndef AS_DEPENDS_H
#define AS_DEPENDS_H

#include "php.h"

/* Class entries */
extern zend_class_entry *AS_Depends_ce;
extern zend_class_entry *AS_DependsMarker_ce;

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_DependsMarker___construct, 0, 0, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, useCache, _IS_BOOL, 0, "false")
ZEND_END_ARG_INFO()

static const zend_function_entry class_AS_DependsMarker_methods[] = {ZEND_ABSTRACT_ME_WITH_FLAGS(AS_DependsMarker, __construct, arginfo_class_AS_DependsMarker___construct, ZEND_ACC_PUBLIC | ZEND_ACC_ABSTRACT)
                                                                         ZEND_FE_END};

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_Depends___construct, 0, 0, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, useCache, _IS_BOOL, 0, "false")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Depends_cacheScope, 0, 0, IS_VOID, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, per, IS_STRING, 0, "\"run\"")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Depends_cacheClear, 0, 0, IS_VOID, 0)
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Depends, __construct);
ZEND_METHOD(AS_Depends, cacheScope);
ZEND_METHOD(AS_Depends, cacheClear);

static const zend_function_entry class_AS_Depends_methods[] = {ZEND_ME(AS_Depends, __construct, arginfo_class_AS_Depends___construct, ZEND_ACC_PUBLIC)
                                                                   ZEND_ME(AS_Depends, cacheScope, arginfo_class_AS_Depends_cacheScope, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
                                                                       ZEND_ME(AS_Depends, cacheClear, arginfo_class_AS_Depends_cacheClear, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC) ZEND_FE_END};

/* Registration functions */
void as_register_DependsMarker_interface(void);
void as_register_Depends_class(void);

/*
 * The two places a dependency marker sits: the parameter of a callable the
 * run feeds, and the property of a model it hydrates. The internal Depends
 * marks them by name; any userland attribute class implementing
 * DependsMarker marks them too. The marker asks for the definition to be
 * built by a callable factory. Every build is filed under the field name
 * for the rest of the run, and useCache: true makes a marker read that file.
 */
bool as_parameter_depends(const zend_function *function, uint32_t index);
bool as_parameter_caches(const zend_function *function, uint32_t index);
bool as_property_depends(const zend_property_info *property);
bool as_property_caches(const zend_property_info *property);

/* The values the builds filed, keyed by the field name; only a useCache: true marker reads one */
bool as_depends_value_fetch(zend_string *id, zval *out);
void as_depends_value_store(zend_string *id, zval *value);

/*
 * Drops the filed values: on demand, when a run starts in the default "run"
 * scope, and at request shutdown whatever the scope.
 */
void as_clear_depends_cache(void);

/*
 * Builds the value a marked point receives. The definition must be a callable
 * factory: it is invoked, with the definitions its own parameters name as its
 * arguments, and the result is the value. A definition that is not callable is
 * an InvalidDependencyException, reported against the marked point.
 *
 * A factory parameter takes its definition as it is, except that one declaring
 * a BaseModel class hydrates an array definition into that model, the way a
 * call() parameter hydrates its payload. Either way the argument passes the
 * type check of its parameter under the #[CallConfigs] of the factory: strict
 * requires the declared type, loose coerces a scalar.
 */
bool as_dependency_build(zval *definition, zval *source, const char *kind, zend_string *id, zval *out);

#endif /* AS_DEPENDS_H */
