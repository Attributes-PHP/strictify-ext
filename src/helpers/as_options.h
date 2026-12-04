#ifndef AS_HELPERS_OPTIONS_H
#define AS_HELPERS_OPTIONS_H

#include <stdbool.h>
#include <stddef.h>
#include "testing.h"
#include "Zend/zend_types.h"

typedef struct {
    char *class_name;
    char *method_name;
    int parameter_number;
} as_invalid_method_parameter;

/* Registration function. The rejected option is reported with
 * $exception_ce: the attribute path keeps it inside
 * InvalidBaseModelException (the value belongs to the declaration), the
 * public constructor throws ValueError like the pure-PHP implementation. */
bool as_validate_method_parameter(char *value, char **all_options, size_t length, as_invalid_method_parameter *invalid_parameter_error, zend_class_entry *exception_ce);
STATIC_INLINE void throw_invalid_parameter_exception(char *value, char **all_options, size_t length, as_invalid_method_parameter *invalid_parameter_error, zend_class_entry *exception_ce);

#endif /* AS_HELPERS_OPTIONS_H */
