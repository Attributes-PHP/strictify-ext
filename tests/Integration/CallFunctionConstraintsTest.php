<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Exceptions\InvalidBaseModelException;
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Alias;
use Attributes\Strictify\Fields\Constraint;
use Attributes\Strictify\Fields\Constraints\Between;
use Attributes\Strictify\Fields\Constraints\In;
use Attributes\Strictify\Fields\Constraints\Positive;
use Attributes\Strictify\Fields\Constraints\Size;
use RuntimeException;

use function Attributes\Strictify\call;

#[Attribute(Attribute::TARGET_PROPERTY | Attribute::TARGET_PARAMETER)]
final class RejectsWord implements Constraint
{
    public function validate(mixed $value): bool
    {
        return $value !== 'word';
    }

    public function message(): string
    {
        return 'Must not be {value}';
    }
}

#[Attribute(Attribute::TARGET_PROPERTY | Attribute::TARGET_PARAMETER)]
final class RejectsMinor implements Constraint
{
    public function validate(mixed $value): bool
    {
        return ! $value instanceof CallFunctionConstraintUser || $value->age >= 18;
    }

    public function message(): string
    {
        return 'Must be an adult';
    }
}

#[Attribute(Attribute::TARGET_PROPERTY | Attribute::TARGET_PARAMETER)]
final class RejectsEveryValue implements Constraint
{
    public function validate(mixed $value): bool
    {
        throw new RuntimeException('constraint failure');
    }

    public function message(): string
    {
        return 'unreachable';
    }
}

class CallFunctionConstraintUser extends BaseModel
{
    public int $age;
}

describe('call function parameter constraints', function () {
    it('rejects a value that fails the constraint of the parameter', function () {
        try {
            call('Attributes\Strictify\Tests\Integration\call_constraint_positive', ['n' => -5]);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe([
                'n' => ['Must be a positive number'],
            ]);
        }
    });

    it('passes a value that satisfies the constraints of the parameter', function () {
        $result = call('Attributes\Strictify\Tests\Integration\call_constraint_between', ['age' => 30]);

        expect($result)->toBe(30);
    });

    it('reports every failing constraint under the alias of the parameter', function () {
        try {
            call('Attributes\Strictify\Tests\Integration\call_constraint_aliased', ['input' => 'AB']);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe([
                'input' => ['Must have a size of at least 5', "Must be one of: 'a', 'b'"],
            ]);
        }
    });

    it('validates a value taken from the dependencies', function () {
        try {
            call('Attributes\Strictify\Tests\Integration\call_constraint_positive', [], ['n' => -5]);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe([
                'n' => ['Must be a positive number'],
            ]);
        }
    });

    it('validates every leftover entry of a variadic parameter', function () {
        expect(call('Attributes\Strictify\Tests\Integration\call_constraint_variadic', [1, 2]))->toBe([1, 2]);

        try {
            call('Attributes\Strictify\Tests\Integration\call_constraint_variadic', [1, 2, 3]);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe([
                'nums' => ['Must be one of: 1, 2'],
            ]);
        }
    });

    it('applies a userland constraint', function () {
        try {
            call('Attributes\Strictify\Tests\Integration\call_constraint_userland', ['value' => 'word']);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe([
                'value' => ["Must not be 'word'"],
            ]);
        }
    });

    it('applies the constraint of the parameter to the hydrated model', function () {
        try {
            call('Attributes\Strictify\Tests\Integration\call_constraint_model', ['user' => ['age' => 15]]);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe([
                'user' => ['Must be an adult'],
            ]);
        }
    });

    it('rejects malformed constraint arguments naming the parameter', function () {
        call('Attributes\Strictify\Tests\Integration\call_constraint_malformed', ['age' => 30]);
    })->throws(
        InvalidBaseModelException::class,
        'on parameter $age of Attributes\Strictify\Tests\Integration\call_constraint_malformed(): $min (99) must be less than or equal to $max (18).',
    );

    it('redacts a sensitive parameter value in a constraint message', function () {
        try {
            // @mago-ignore lint:no-literal-password
            call('Attributes\Strictify\Tests\Integration\call_constraint_sensitive', ['password' => 'word']);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe([
                'password' => ['Must not be ***'],
            ]);
        }
    });

    it('propagates an exception thrown by a constraint', function () {
        call('Attributes\Strictify\Tests\Integration\call_constraint_throwing', ['value' => 'anything']);
    })->throws(RuntimeException::class, 'constraint failure');
});

function call_constraint_positive(#[Positive] int $n): int
{
    return $n;
}

function call_constraint_between(#[Between(18, 99)] int $age): int
{
    return $age;
}

function call_constraint_aliased(#[Alias('input'), Size(min: 5), In('a', 'b')] string $name): string
{
    return $name;
}

function call_constraint_variadic(#[In(1, 2)] int ...$nums): array
{
    return $nums;
}

function call_constraint_userland(#[RejectsWord] string $value): string
{
    return $value;
}

function call_constraint_model(#[RejectsMinor] CallFunctionConstraintUser $user): int
{
    return $user->age;
}

function call_constraint_malformed(#[Between(99, 18)] int $age): int
{
    return $age;
}

function call_constraint_sensitive(#[\SensitiveParameter, RejectsWord] string $password): string
{
    return $password;
}

function call_constraint_throwing(#[RejectsEveryValue] string $value): string
{
    return $value;
}
