<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class Between implements \Attributes\Strictify\Fields\NativeConstraint {
        public int|float $min;
        public int|float $max;

        public function __construct(int|float $min, int|float $max) {}

        /**
         * The reason these arguments make the constraint unsatisfiable, or null when they are fine
         *
         * @internal
         */
        public function argError(): ?string {}
    }
}
