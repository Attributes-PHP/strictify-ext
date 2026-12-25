/*
 * Per-request module globals: the request-scoped caches live here
 * instead of file-scope statics, so each thread gets its own copy
 * under ZTS. The engine calls the GINIT ctor (zeros the pointers)
 * when the module starts, or per thread via TSRM under ZTS.
 */

#ifndef AS_GLOBALS_H
#define AS_GLOBALS_H

#include "Zend/zend_API.h"

ZEND_BEGIN_MODULE_GLOBALS(strictify)
HashTable *as_model_configs_cache;
HashTable *as_field_name_cache;
HashTable *as_plans_cache;
HashTable *as_spec_cache;
HashTable *as_error_templates_cache;
/* Current nesting level of as_compiled_validate_model(): nested models and
 * nested array shapes recurse, and the C stack is a finite resource. */
uint32_t validation_depth;
/* Limit for that depth: AS_MAX_VALIDATION_DEPTH by default, overridden for
 * the duration of a validate()/call() run that passes $maxDepth. */
uint32_t validation_depth_limit;
/* The container of the current run, or NULL: validate() and call() set it
 * for their duration so nested models reach the same definitions. Borrowed
 * from the caller's argument, which outlives the run. */
zval *dependencies;
/* The strict mode of the run in progress, and whether one is running at all. A
 * nested call() that passes no $strict inherits it, so one mode governs the
 * whole tree of runs; the outermost one resolves it from strict_types. */
bool run_strict;
bool run_strict_active;
/* The values #[Depends(useCache: true)] factories returned, keyed by the field
 * name each one resolved, so each one is built once per run. */
HashTable *as_depends_cache;
/* call() entries in progress. A nested run shares the depends cache of the run
 * it was called from, so only the outermost one starts from an empty cache. */
uint32_t call_depth;
/* Lifetime of the depends cache: false drops the filed values when a run
 * starts, true keeps them for the request. Set through Depends::cacheScope(). */
bool depends_cache_per_request;
ZEND_END_MODULE_GLOBALS(strictify)

#define AS_G(v) ZEND_MODULE_GLOBALS_ACCESSOR(strictify, v)

ZEND_EXTERN_MODULE_GLOBALS(strictify)

#endif /* AS_GLOBALS_H */
