<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class Url implements \Attributes\Strictify\Fields\NativeConstraint {
        /** Allowed schemes (the part before ://): a string or a list of strings; null allows any */
        public string|array|null $protocol;

        /** Allowed hosts: a string or a list of strings; null allows any */
        public string|array|null $domain;

        public function __construct(string|array|null $protocol = null, string|array|null $domain = null) {}

        /**
         * The reason these arguments make the constraint unsatisfiable, or null when they are fine
         *
         * @internal
         */
        public function argError(): ?string {}
    }
}
