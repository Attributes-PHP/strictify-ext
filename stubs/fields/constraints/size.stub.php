<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class Size implements \Attributes\Strictify\Fields\NativeConstraint {
        public ?int $min;
        public ?int $max;

        public function __construct(?int $min = null, ?int $max = null) {}

        /**
         * The reason these arguments make the constraint unsatisfiable, or null when they are fine
         *
         * @internal
         */
        public function argError(): ?string {}
    }
}
