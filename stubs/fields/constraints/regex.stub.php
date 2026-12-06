<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class Regex implements \Attributes\Strictify\Fields\NativeConstraint {
        public string $regex;

        public function __construct(string $regex) {}

        /**
         * The reason this pattern is unusable, or null when it compiles
         *
         * @internal
         */
        public function argError(): ?string {}

        /**
         * The reason a preg pattern is unusable, or null when it compiles
         *
         * @internal
         */
        public static function patternError(string $pattern): ?string {}
    }
}
