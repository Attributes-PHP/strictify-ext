/**
 * Type enum and type constants
 *
 * Registers the Attributes\\Strictify\Type int-backed enum that names the
 * element types accepted by the array type-hint attributes (Sequence,
 * Union, Intersection and Dict), plus T_-prefixed sugar constants in the
 * Strictify namespace (T_BOOL, T_INT, ...) so attribute arguments read
 * #[Union(T_BOOL, T_INT, T_STRING)] without colliding with the reserved
 * type-hint keywords of the same names.
 *
 * The backing values are the Zend engine's MAY_BE_* type masks, so C code
 * can compare Type case values against engine masks directly, without a
 * translation table. Attribute arguments may combine them with the
 * bitwise OR operator (#[Union(T_BOOL | T_INT | T_STRING)]); the bitmask form
 * loses the declaration order that plain argument lists keep, so
 * coercions apply in a fixed order instead.
 *
 * The engine has no mask for dict-shaped arrays (it only knows array):
 * the dict case carries a private bit, far above every engine mask
 * (including the shifted MAY_BE_ARRAY_OF_* family), which the validator
 * folds into MAY_BE_ARRAY.
 */

#ifndef AS_TYPE_H
#define AS_TYPE_H

#include "php.h"
#include "Zend/zend_type_info.h"

/* Type enum class entry */
extern zend_class_entry *AS_Type_ce;

/* Type case backing values: the Zend engine type masks */
#define AS_TYPE_BOOL     MAY_BE_BOOL
#define AS_TYPE_INT      MAY_BE_LONG
#define AS_TYPE_FLOAT    MAY_BE_DOUBLE
#define AS_TYPE_STRING   MAY_BE_STRING
#define AS_TYPE_NULL     MAY_BE_NULL
#define AS_TYPE_SEQUENCE MAY_BE_ARRAY
#define AS_TYPE_OBJECT   MAY_BE_OBJECT

/* Private dict bit: no engine mask exists for dict-shaped arrays */
#define AS_TYPE_DICT ((zend_long)(1 << 28))

/*
 * Private array bit for the plain `array` type-hint descriptor handed to
 * TypeHintContainer::get(). MAY_BE_ARRAY itself is already carried by the
 * sequence case, and a backed enum cannot repeat a backing value, so the
 * plain-array descriptor gets its own bit above every engine mask.
 */
#define AS_TYPE_ARRAY ((zend_long)(1 << 29))

/* Every mask a Type case value may carry */
#define AS_TYPE_ALL_BITS (MAY_BE_BOOL | MAY_BE_LONG | MAY_BE_DOUBLE | MAY_BE_STRING | MAY_BE_NULL | MAY_BE_ARRAY | MAY_BE_OBJECT | ((uint32_t)AS_TYPE_DICT))

/* Registration functions */
void as_register_Type_enum(void);
void as_register_type_constants(int module_number);

#endif /* AS_TYPE_H */
