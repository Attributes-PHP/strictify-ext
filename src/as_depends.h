#ifndef AS_DEPENDS_H
#define AS_DEPENDS_H

#include "php.h"

/* Class entry */
extern zend_class_entry *AS_Depends_ce;

ZEND_BEGIN_ARG_INFO_EX(arginfo_class_AS_Depends___construct, 0, 0, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, cache, _IS_BOOL, 0, "false")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_class_AS_Depends_clearCache, 0, 0, IS_VOID, 0)
ZEND_END_ARG_INFO()

ZEND_METHOD(AS_Depends, __construct);
ZEND_METHOD(AS_Depends, clearCache);

static const zend_function_entry class_AS_Depends_methods[] = {ZEND_ME(AS_Depends, __construct, arginfo_class_AS_Depends___construct, ZEND_ACC_PUBLIC)
                                                                   ZEND_ME(AS_Depends, clearCache, arginfo_class_AS_Depends_clearCache, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC) ZEND_FE_END};

/* Registration function */
void as_register_Depends_class(void);

/*
 * A dependency holding a #[Depends] closure is a factory: it is called and its
 * result is injected. Each declared parameter of the factory names a
 * definition of $source, the dependencies the value was found in, and a
 * parameter the source does not hold keeps its declared default. A
 * #[Depends(cache: true)] factory is called once per run: later injections of
 * the same closure reuse the value it returned. Any other value, an untagged
 * closure included, is injected as it is: the closure is the value.
 */
bool as_dependency_value(zval *value, zval *source, zval *out);

/*
 * A parameter marked #[Depends(cache: true)] keeps the value it resolved under
 * its id, so the later injections of that id reuse it while the run lasts. A
 * parameter marked #[Depends] alone resolves a value of its own every time.
 */
bool as_parameter_caches(const zend_function *function, uint32_t index);
bool as_depends_value_fetch(zend_string *id, zval *out);
void as_depends_value_store(zend_string *id, zval *value);

/* Drops the values the cached factories returned, at each run start and at request shutdown */
void as_clear_depends_cache(void);

#endif /* AS_DEPENDS_H */
