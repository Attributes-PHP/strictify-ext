<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   // Attribute::TARGET_FUNCTION | Attribute::TARGET_METHOD
   #[\Attribute(\Attribute::TARGET_FUNCTION | \Attribute::TARGET_METHOD)]
   abstract class CallConfigs {
      private ?string $aliasGenerator = null;
      private bool $strToLower = false;
      private bool $strToUpper = false;
      private bool $stripWhitespace = false;
      private ?bool $strict = null;

      public function __construct(
         ?string $aliasGenerator = null,
         bool $strToLower = false,
         bool $strToUpper = false,
         bool $stripWhitespace = false,
         ?bool $strict = null
      ) {}

      public function getAliasGenerator(): ?string {}
      public function isStrToLower(): bool {}
      public function isStrToUpper(): bool {}
      public function isStripWhitespace(): bool {}
      public function isStrict(): ?bool {}
   }
}
