<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class MultipleOf implements \Attributes\Strictify\Fields\NativeConstraint {
        public int|float $value;

        public function __construct(int|float $value) {}

        /**
         * The reason this argument makes the constraint unsatisfiable, or null when it is fine
         *
         * @internal
         */
        public function argError(): ?string {}
    }
}
