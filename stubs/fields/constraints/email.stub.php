<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class Email implements \Attributes\Strictify\Fields\NativeConstraint {
        /** Allowed domains after the @: a string or a list of strings; null allows any */
        public string|array|null $domain;

        public function __construct(string|array|null $domain = null) {}

        /**
         * The reason this argument makes the constraint unsatisfiable, or null when it is fine
         *
         * @internal
         */
        public function argError(): ?string {}
    }
}
