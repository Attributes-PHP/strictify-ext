<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   class Container implements ContainerInterface {
      private array $definitions;

      public function __construct(array $definitions = []) {}
      public function get(string|int $id, \ReflectionParameter|\ReflectionProperty $reflection): mixed {}
   }
}
