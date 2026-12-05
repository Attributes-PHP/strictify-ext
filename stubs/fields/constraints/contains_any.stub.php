<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class ContainsAny implements \Attributes\Strictify\Fields\NativeConstraint {
        public array $values;

        public function __construct(string|int|float ...$values) {}
    }
}
