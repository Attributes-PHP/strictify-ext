<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields {
   /**
    * Marker for constraints that resolve their validation value through resolve().
    *
    * Implementations must provide a public resolve() method returning mixed. Its
    * signature is intentionally not declared so required typed dependency
    * parameters remain valid. The first argument is the resolved field name;
    * remaining arguments are resolved from the active dependencies.
    */
   interface Dependency {}
}
