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
    public static int $invocations = 0;
    public static mixed $validated = null;
    public static mixed $resolved = 'resolved';

    public function __invoke(): mixed
    {
        self::$invocations++;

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
    public function __invoke(): mixed
    {
        throw new RuntimeException('dependency invocation failure');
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
        ResolvesConstraintValue::$invocations = 0;
        ResolvesConstraintValue::$validated = null;
        ResolvesConstraintValue::$resolved = 'resolved';
    });

    it('declares the invokable interface contract', function () {
        $reflection = new \ReflectionClass(Dependency::class);
        $invoke = $reflection->getMethod('__invoke');

        expect($reflection->isInterface())->toBeTrue()
            ->and($invoke->isAbstract())->toBeTrue()
            ->and($invoke->getNumberOfParameters())->toBe(0)
            ->and($invoke->getReturnType()->__toString())->toBe('mixed');
    });

    it('validates the value returned by __invoke() for a model property', function () {
        $model = new class extends BaseModel {
            #[ResolvesConstraintValue]
            public string $value;
        };

        validate(['value' => 'payload'], $model);

        expect(ResolvesConstraintValue::$invocations)->toBe(1)
            ->and(ResolvesConstraintValue::$validated)->toBe('resolved');
    });

    it('validates the value returned by __invoke() for a call parameter', function () {
        call(fn (#[ResolvesConstraintValue] string $value): string => $value, ['value' => 'payload']);

        expect(ResolvesConstraintValue::$invocations)->toBe(1)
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

    it('propagates exceptions thrown by __invoke()', function () {
        $model = new class extends BaseModel {
            #[ThrowingDependencyValue]
            public string $value;
        };

        expect(fn () => validate(['value' => 'payload'], $model))
            ->toThrow(RuntimeException::class, 'dependency invocation failure');
    });
});
