<?php
/** @generate-class-entries */

namespace Attributes\Strictify {
   abstract class BaseModel {
      protected array $errors;

      protected function beforeValidation(array $rawData, Configs $configs): array {}
      protected function afterValidation(array $rawData, Configs $configs): void {}
      public function toDict(bool $includeSensitive = false, bool $useAlias = false, string $mode = 'json', bool $includeNulls = true): array {}
   }
}
