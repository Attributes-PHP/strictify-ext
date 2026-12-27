<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   class Container {
      private array $definitions;

      public function __construct(array $definitions = []) {}
      public function get(string|int $id, \ReflectionParameter|\ReflectionProperty $reflection): mixed {}
      public function has(string|int $id, \ReflectionParameter|\ReflectionProperty $reflection): bool {}
   }
}
