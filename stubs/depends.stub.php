<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   /**
    * A dependency marker a userland attribute class carries: any attribute
    * implementing this interface marks a parameter or a property the way
    * Depends does. The engine enforces the constructor, and reads the flag
    * from the first positional argument or the one named useCache.
    */
   interface DependsMarker {
      public function __construct(bool $useCache = false);
   }

   // Attribute::TARGET_PARAMETER | Attribute::TARGET_PROPERTY
   #[\Attribute(\Attribute::TARGET_PARAMETER | \Attribute::TARGET_PROPERTY)]
   readonly class Depends implements DependsMarker {
      public bool $useCache;

      public function __construct(bool $useCache = false) {}

      public static function cacheScope(string $per = 'run'): void {}

      public static function cacheClear(): void {}
   }
}
