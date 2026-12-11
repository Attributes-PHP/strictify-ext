<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   // Attribute::TARGET_CLASS | Attribute::TARGET_FUNCTION | Attribute::TARGET_METHOD
   #[\Attribute]
   abstract class Configs {
      private ?string $aliasGenerator = null;
      private bool $strToLower = false;
      private bool $strToUpper = false;
      private bool $stripWhitespace = false;
      private ?string $extra = null;
      private bool $strict = true;
      private bool $stopAtFirstError = false;

      public function __construct(
         ?string $aliasGenerator = null,
         bool $strToLower = false,
         bool $strToUpper = false,
         bool $stripWhitespace = false,
         ?string $extra = null,
         bool $strict = true,
         bool $stopAtFirstError = false
      ) {}

      public function getAliasGenerator(): ?string {}
      public function isStrToLower(): bool {}
      public function isStrToUpper(): bool {}
      public function isStripWhitespace(): bool {}
      public function getExtra(): ?string {}
      public function isStrict(): bool {}
      public function isStopAtFirstError(): bool {}
   }
}
