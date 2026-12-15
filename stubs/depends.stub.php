<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   // Attribute::TARGET_PARAMETER | Attribute::TARGET_PROPERTY
   #[\Attribute(\Attribute::TARGET_PARAMETER | \Attribute::TARGET_PROPERTY)]
   readonly class Depends {
      public bool $cache;

      public function __construct(bool $cache = false) {}

      public static function clearCache(): void {}
   }
}
