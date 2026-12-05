<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields\Constraints {
    #[\Attribute]
    final readonly class Ip implements \Attributes\Strictify\Fields\NativeConstraint {
        public ?string $version;

        public function __construct(?string $version = null) {}
    }
}
