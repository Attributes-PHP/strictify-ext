<?php
/** @generate-class-entries */

namespace Attributes\Strictify\Fields {
   interface ConfigAwareConstraint extends Constraint {
      public function setConfigs(\Attributes\Strictify\ModelConfigs|\Attributes\Strictify\CallConfigs $configs): void;
   }
}
