<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration\Constraints;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\CallConfigs;
use Attributes\Strictify\Depends;
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Alias;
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
    public static ?string $property = null;
    public static mixed $validated = null;
    public static mixed $resolved = 'resolved';

    public function resolve(mixed ...$args): mixed
    {
        self::$resolutions++;
        self::$property = $args[0] ?? null;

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
    public function resolve(string $property, Closure $factory, #[Depends] int $count): mixed
    {
        self::$arguments = [$property, $factory, $count];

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
    public function resolve(string $property): mixed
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
        ResolvesConstraintValue::$property = null;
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
            ->and($resolve->getParameters()[0]->getName())->toBe('property')
            ->and($resolve->getParameters()[0]->getType()->__toString())->toBe('string')
            ->and($resolve->getParameters()[2]->getType()->__toString())->toBe('int');
    });

    it('passes the resolved model alias to resolve() and validates its return value', function () {
        $model = new class extends BaseModel {
            #[Alias('model_alias'), ResolvesConstraintValue]
            public mixed $value;
        };

        validate(['model_alias' => ['payload' => true]], $model);

        expect(ResolvesConstraintValue::$resolutions)->toBe(1)
            ->and(ResolvesConstraintValue::$property)->toBe('model_alias')
            ->and(ResolvesConstraintValue::$validated)->toBe('resolved');
    });

    it('passes the resolved alias of a call parameter to resolve()', function () {
        call(fn (#[Alias('parameter_alias'), ResolvesConstraintValue] mixed $value): mixed => $value, ['parameter_alias' => 42]);

        expect(ResolvesConstraintValue::$resolutions)->toBe(1)
            ->and(ResolvesConstraintValue::$property)->toBe('parameter_alias')
            ->and(ResolvesConstraintValue::$validated)->toBe('resolved');
    });

    it('resolves dependencies as is and follows the resolver CallConfigs', function () {
        $factory = fn (): int => 42;

        call(
            fn (#[Alias('constraint_alias'), ResolvesDependencyArguments] mixed $value): mixed => $value,
            ['constraint_alias' => 'payload'],
            [
                'factory' => $factory,
                'count' => fn (): string => '42',
            ],
        );

        expect(ResolvesDependencyArguments::$arguments[0])->toBe('constraint_alias')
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

        expect(ResolvesConstraintValue::$property)->toBe('value');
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
