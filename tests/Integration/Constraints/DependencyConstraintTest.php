<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration\Constraints;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\CallConfigs;
use Attributes\Strictify\Depends;
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Constraint;
use Attributes\Strictify\Fields\Dependency;
use Closure;
use RuntimeException;

use function Attributes\Strictify\call;
use function Attributes\Strictify\validate;

#[Attribute(Attribute::TARGET_PROPERTY | Attribute::TARGET_PARAMETER)]
final class ResolvesConstraintValue implements Constraint, Dependency
{
    public static int $resolutions = 0;
    public static mixed $validated = null;
    public static mixed $resolved = 'resolved';

    public function resolve(mixed ...$args): mixed
    {
        self::$resolutions++;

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
final class ResolvesDependencyArguments implements Constraint, Dependency
{
    public static array $arguments = [];

    #[CallConfigs(strict: false)]
    public function resolve(string $name, Closure $factory, #[Depends] int $count): mixed
    {
        self::$arguments = [$name, $factory, $count];

        return 'resolved';
    }

    public function validate(mixed $value): bool
    {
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
        ResolvesConstraintValue::$validated = null;
        ResolvesConstraintValue::$resolved = 'resolved';
        ResolvesDependencyArguments::$arguments = [];
    });

    it('allows implementations to declare required typed parameters', function () {
        $reflection = new \ReflectionClass(Dependency::class);
        $resolve = new \ReflectionMethod(ResolvesDependencyArguments::class, 'resolve');

        expect($reflection->isInterface())->toBeTrue()
            ->and($reflection->getMethods())->toHaveCount(0)
            ->and($resolve->getNumberOfRequiredParameters())->toBe(3)
            ->and($resolve->getParameters()[0]->getType()->__toString())->toBe('string')
            ->and($resolve->getParameters()[2]->getType()->__toString())->toBe('int');
    });

    it('validates the value returned by resolve() for a model property', function () {
        $model = new class extends BaseModel {
            #[ResolvesConstraintValue]
            public mixed $value;
        };

        validate(['value' => ['payload' => true]], $model);

        expect(ResolvesConstraintValue::$resolutions)->toBe(1)
            ->and(ResolvesConstraintValue::$validated)->toBe('resolved');
    });

    it('validates the value returned by resolve() for a call parameter', function () {
        call(fn (#[ResolvesConstraintValue] mixed $value): mixed => $value, ['value' => 42]);

        expect(ResolvesConstraintValue::$resolutions)->toBe(1)
            ->and(ResolvesConstraintValue::$validated)->toBe('resolved');
    });

    it('resolves dependencies as is and follows the resolver CallConfigs', function () {
        $factory = fn (): int => 42;

        call(
            fn (#[ResolvesDependencyArguments] mixed $value): mixed => $value,
            ['value' => 'payload'],
            [
                'name' => 'andre',
                'factory' => $factory,
                'count' => fn (): string => '42',
            ],
        );

        expect(ResolvesDependencyArguments::$arguments[0])->toBe('andre')
            ->and(ResolvesDependencyArguments::$arguments[1])->toBe($factory)
            ->and(ResolvesDependencyArguments::$arguments[2])->toBe(42);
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
