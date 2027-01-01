<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration\Constraints;

use Attributes\Strictify\Fields\Constraints\Between;
use Attributes\Strictify\Fields\Constraints\DateTime;
use Attributes\Strictify\Fields\Field;

$allConstraintClasses = array_values(array_filter(
    get_declared_classes(),
    static fn (string $class): bool => str_starts_with($class, 'Attributes\\Strictify\\Fields\\Constraints\\'),
));

// get_declared_classes() never autoloads, so on the PHP implementation add the
// classes on disk that this run has not loaded yet.
if (! extension_loaded('attributes-strictify')) {
    $allConstraintClasses = array_unique([
        ...$allConstraintClasses,
        ...array_map(
            static fn (string $file): string => 'Attributes\\Strictify\\Fields\\Constraints\\'.basename($file, '.php'),
            (array) glob(__DIR__.'/../../../src/Fields/Constraints/*.php'),
        ),
    ]);
}

describe('built-in constraint classes', function () use ($allConstraintClasses) {
    it('are final: userland constraints implement the Constraint interface instead of extending built-ins', function (
        string $class,
    ) {
        expect((new \ReflectionClass($class))->isFinal())->toBeTrue()
            ->and(is_subclass_of($class, Field::class))
            ->toBeTrue();
    })->with($allConstraintClasses);

    it('are readonly: their properties are typed, readonly and initialized by the constructor', function (
        string $class,
    ) {
        $reflection = new \ReflectionClass($class);

        expect($reflection->isReadOnly())->toBe($class !== DateTime::class);

        foreach ($reflection->getProperties() as $property) {
            $isInternalProperty = ! $property->isPublic();

            if ($isInternalProperty) {
                continue;
            }

            expect($property->isReadOnly())->toBeTrue()
                ->and($property->hasType())
                ->toBeTrue()
                ->and($property->hasDefaultValue())
                ->toBeFalse();
        }
    })->with($allConstraintClasses);

    it('reject property writes after construction', function () {
        $constraint = new Between(1, 10);

        $constraint->min = 5;
    })->throws(\Error::class);
});
