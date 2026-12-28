<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
    /*
     * The backing values are the Zend engine MAY_BE_* type masks, so C code
     * can compare them against engine masks directly. dict has no engine
     * mask (the engine only knows array) and carries a private bit the
     * validator folds into MAY_BE_ARRAY. array also carries a private bit:
     * MAY_BE_ARRAY itself is already held by sequence, and a backed enum
     * cannot repeat a backing value, so the plain-array descriptor handed to
     * TypeHintContainer::get() gets its own bit above every engine mask.
     */
    enum Type: int {
        case bool = 12;         // MAY_BE_BOOL
        case int = 16;          // MAY_BE_LONG
        case float = 32;        // MAY_BE_DOUBLE
        case string = 64;       // MAY_BE_STRING
        case null = 2;          // MAY_BE_NULL
        case sequence = 128;    // MAY_BE_ARRAY
        case array = 536870912; // private bit (1 << 29): plain-array descriptor
        case dict = 268435456;  // private dict bit (1 << 28)
        case object = 256;      // MAY_BE_OBJECT
    }
}
