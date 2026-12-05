<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields {
   interface Constraint extends BaseConstraint {
      public function validate(mixed $value): bool;
      public function message(): string;
   }
}
