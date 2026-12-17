#ifndef AS_HELPERS_CONFIGS_H
#define AS_HELPERS_CONFIGS_H

#include "php.h"

// Alias
#define AS_PASCAL_CASE 'p'
#define AS_CAMEL_CASE  'c'
#define AS_SNAKE_CASE  's'
#define AS_KEBAB_CASE  'k'

// Extra
#define AS_IGNORE 'i'
#define AS_FORBID 'f'
#define AS_ALLOW  'a'

/* Buffer size of a resolved option name ("pascal", "forbid", ...) */
#define AS_PRETTY_NAME_SIZE 8

typedef struct as_model_configs_properties {
    char alias_generator;
    bool str_to_lower;
    bool str_to_upper;
    bool strip_whitespace;
    char extra;
    bool strict;
    /* Whether the attribute declared strict. A CallConfigs that leaves it null
     * declares nothing, so the run decides the mode; a ModelConfigs always
     * declares one. */
    bool strict_declared;
    bool stop_first_error;
} as_model_configs_properties;

/*
 * The option plumbing #[ModelConfigs] and #[CallConfigs] share.
 *
 * The two attributes declare overlapping options — aliasGenerator, strict and
 * the string normalizations on both, extra and stopAtFirstError on the model
 * alone — so both read, normalize and report them with the same code. Each
 * helper takes the class it speaks for, since a malformed option names the
 * attribute it belongs to.
 */

/* Resolves every option to the default the option table documents */
void as_set_configs_defaults(as_model_configs_properties *properties);

/*
 * Lowercases an enumerated option value in place: the option tables, the
 * resolved flags and the getters all use the normalized spelling, so 'SNAKE'
 * and 'snake' behave (and report) the same.
 */
void as_normalize_configs_option(char *option);

/*
 * Reads a bool option. Attribute arguments bypass the engine's parameter type
 * checks, so a truthy string would silently flip a flag: only real booleans
 * are accepted, like the option table documents. $class_name is the full name
 * of the attribute the option belongs to, the way its errors report it.
 */
bool as_parse_configs_bool_option(zval *arg_val, int argument_number, const char *name, const char *class_name, bool *target);

/*
 * Reads a ?string option: null keeps it unset (empty pretty name), anything
 * else must be a string of at most $pretty_name_size - 1 characters.
 * $class_name is the full name of the attribute, as above.
 */
bool as_parse_configs_string_option(zval *arg_val, int argument_number, const char *name, const char *class_name, char *pretty_name, size_t pretty_name_size);

/*
 * Checks an alias generator value against the declared ones. $class_name is
 * the full name of the attribute and $parameter_number the position of the
 * option in its constructor, both used by the error.
 */
bool as_validate_configs_alias_generator(char *pretty_alias_generator, const char *class_name, int parameter_number, zend_class_entry *exception_ce);

/* Declares one of the private, typed properties behind the options */
void as_declare_configs_bool_property(zend_class_entry *ce, const char *name, size_t length, bool default_value);
void as_declare_configs_string_property(zend_class_entry *ce, const char *name, size_t length, char *default_value, size_t default_length, bool allow_null);
void as_declare_configs_property(zend_class_entry *ce, const char *name, size_t length, zval *default_value, int type, int visibility);

/*
 * Reads a property of $class_entry from the current object and returns it.
 * Used by every getter of both attribute classes.
 */
#define AS_GET_CONFIGS_PROPERTY_AND_RETURN(class_entry, prop_name)                                         \
    ZEND_PARSE_PARAMETERS_NONE();                                                                          \
    zval rv, *value;                                                                                       \
    value = zend_read_property(class_entry, Z_OBJ_P(getThis()), prop_name, sizeof(prop_name) - 1, 1, &rv); \
    RETURN_COPY_DEREF(value)

#endif /* AS_HELPERS_CONFIGS_H */
