<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class In implements \Attributes\Strictify\Fields\NativeConstraint {
        public array $values;

        public function __construct(string|int|float|bool ...$values) {}

        /**
         * The reason these arguments make the constraint unsatisfiable, or null when they are fine
         *
         * @internal
         */
        public function argError(): ?string {}
    }
}
