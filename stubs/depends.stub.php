<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   // Attribute::TARGET_FUNCTION | Attribute::TARGET_METHOD
   #[\Attribute(\Attribute::TARGET_FUNCTION | \Attribute::TARGET_METHOD)]
   readonly class Depends {
      public bool $cache;

      public function __construct(bool $cache = false) {}

      public static function clearCache(): void {}
   }
}
