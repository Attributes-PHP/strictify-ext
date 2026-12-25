<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   // Attribute::TARGET_PARAMETER | Attribute::TARGET_PROPERTY
   #[\Attribute(\Attribute::TARGET_PARAMETER | \Attribute::TARGET_PROPERTY)]
   readonly class Depends {
      public bool $useCache;

      public function __construct(bool $useCache = false) {}

      public static function cacheScope(string $per = 'run'): void {}

      public static function cacheClear(): void {}
   }
}
