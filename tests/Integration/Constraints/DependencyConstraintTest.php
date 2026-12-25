<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration\Constraints;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Constraint;
use Attributes\Strictify\Fields\Dependency;
use RuntimeException;

use function Attributes\Strictify\call;
use function Attributes\Strictify\validate;

#[Attribute(Attribute::TARGET_PROPERTY | Attribute::TARGET_PARAMETER)]
final class ResolvesConstraintValue implements Constraint, Dependency
{
    public static int $resolutions = 0;
    public static array $arguments = [];
    public static mixed $validated = null;
    public static mixed $resolved = 'resolved';

    public function resolve(mixed ...$args): mixed
    {
        self::$resolutions++;
        self::$arguments = $args;

        return self::$resolved;
    }

    public function validate(mixed $value): bool
    {
        self::$validated = $value;

        return $value === 'resolved';
    }

    public function message(): string
    {
        return 'Invalid resolved value';
    }
}

#[Attribute(Attribute::TARGET_PROPERTY | Attribute::TARGET_PARAMETER)]
final class ThrowingDependencyValue implements Constraint, Dependency
{
    public function resolve(mixed ...$args): mixed
    {
        throw new RuntimeException('dependency resolution failure');
    }

    public function validate(mixed $value): bool
    {
        return true;
    }

    public function message(): string
    {
        return 'unreachable';
    }
}

describe('Dependency constraints', function () {
    beforeEach(function () {
        ResolvesConstraintValue::$resolutions = 0;
        ResolvesConstraintValue::$arguments = [];
        ResolvesConstraintValue::$validated = null;
        ResolvesConstraintValue::$resolved = 'resolved';
    });

    it('declares the variadic mixed interface contract', function () {
        $reflection = new \ReflectionClass(Dependency::class);
        $resolve = $reflection->getMethod('resolve');
        $argument = $resolve->getParameters()[0];

        expect($reflection->isInterface())->toBeTrue()
            ->and($resolve->isAbstract())->toBeTrue()
            ->and($resolve->getNumberOfParameters())->toBe(1)
            ->and($resolve->getNumberOfRequiredParameters())->toBe(0)
            ->and($argument->isVariadic())->toBeTrue()
            ->and($argument->getType()->__toString())->toBe('mixed')
            ->and($resolve->getReturnType()->__toString())->toBe('mixed');
    });

    it('passes a model property value to resolve() and validates its return value', function () {
        $model = new class extends BaseModel {
            #[ResolvesConstraintValue]
            public mixed $value;
        };
        $payload = ['payload' => true];

        validate(['value' => $payload], $model);

        expect(ResolvesConstraintValue::$resolutions)->toBe(1)
            ->and(ResolvesConstraintValue::$arguments)->toBe([$payload])
            ->and(ResolvesConstraintValue::$validated)->toBe('resolved');
    });

    it('passes a call parameter value to resolve() and validates its return value', function () {
        call(fn (#[ResolvesConstraintValue] mixed $value): mixed => $value, ['value' => 42]);

        expect(ResolvesConstraintValue::$resolutions)->toBe(1)
            ->and(ResolvesConstraintValue::$arguments)->toBe([42])
            ->and(ResolvesConstraintValue::$validated)->toBe('resolved');
    });

    it('reports a failure of the resolved value', function () {
        ResolvesConstraintValue::$resolved = 'invalid';
        $model = new class extends BaseModel {
            #[ResolvesConstraintValue]
            public string $value;
        };

        try {
            validate(['value' => 'payload'], $model);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe(['value' => ['Invalid resolved value']]);
        }
    });

    it('propagates exceptions thrown by resolve()', function () {
        $model = new class extends BaseModel {
            #[ThrowingDependencyValue]
            public string $value;
        };

        expect(fn () => validate(['value' => 'payload'], $model))
            ->toThrow(RuntimeException::class, 'dependency resolution failure');
    });
});
