<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Configs;
use Attributes\Strictify\Exceptions\InvalidBaseModelException;
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Alias;

use function Attributes\Strictify\call;

#[Configs(strict: true)]
class CallConfigsStrictModel extends BaseModel
{
    public int $age;
}

class CallConfigsService
{
    #[Configs(strict: false)]
    public function loose(int $age): int
    {
        return $age;
    }

    public function strict(int $age): int
    {
        return $age;
    }
}

#[Configs(strict: false)]
class CallConfigsAnnotatedClass
{
    public function method(int $age): int
    {
        return $age;
    }
}

describe('call() follows the #[Configs] of the callable', function () {
    it('coerces a scalar parameter in loose mode', function () {
        expect(call(#[Configs(strict: false)] fn (int $age): int => $age, ['age' => '30']))->toBe(30);
        // @mago-ignore lint:no-boolean-flag-parameter
        expect(call(#[Configs(strict: false)] fn (bool $flag): bool => $flag, ['flag' => 'yes']))->toBeTrue();
    });

    it('applies only strict to the parameters, leaving the other options to the models', function () {
        $normalized = #[Configs(strict: false, strToLower: true)] fn (string $name): string => $name;

        expect(call($normalized, ['name' => 'ANDRE']))->toBe('ANDRE');
    });

    it('is strict by default, like validate()', function () {
        try {
            call(fn (int $age): int => $age, ['age' => '30']);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe(['age' => ['Must be integer']]);
        }
    });

    it('rejects a loose value under an explicit strict: true', function () {
        expect(fn () => call(#[Configs(strict: true)] fn (int $age): int => $age, ['age' => '30']))
            ->toThrow(ValidationException::class);
    });

    it('reports the error under the parameter alias', function () {
        try {
            call(#[Configs(strict: false)] fn (#[Alias('form')] int $age): int => $age, ['form' => 'oops']);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe(['form' => ['Must be integer']]);
        }
    });

    it('coerces a dependency value', function () {
        expect(call(#[Configs(strict: false)] fn (int $age): int => $age, [], ['age' => '30']))->toBe(30);
    });

    it('coerces the leftover entries of a variadic parameter', function () {
        expect(call(#[Configs(strict: false)] fn (int ...$numbers): array => $numbers, ['1', '2']))->toBe([1, 2]);
    });

    it('accepts null for a nullable hint in loose mode', function () {
        expect(call(#[Configs(strict: false)] fn (?int $age): ?int => $age, ['age' => null]))->toBeNull();
    });

    it('keeps the model parameters on their own Configs', function () {
        expect(fn () => call(#[Configs(strict: false)] fn (CallConfigsStrictModel $user): int => $user->age, [
            'user' => ['age' => '30'],
        ]))
            ->toThrow(ValidationException::class);
    });

    it('reads the attribute of a method', function () {
        expect(call([new CallConfigsService, 'loose'], ['age' => '30']))->toBe(30);
    });

    it('does not inherit the Configs of the class of a method', function () {
        expect(fn () => call([new CallConfigsAnnotatedClass, 'method'], ['age' => '30']))
            ->toThrow(ValidationException::class);
    });

    it('keeps a method without the attribute strict', function () {
        expect(fn () => call([new CallConfigsService, 'strict'], ['age' => '30']))
            ->toThrow(ValidationException::class);
    });

    it('reports a malformed option of a callable attribute', function () {
        expect(fn () => call(#[Configs(strict: 1)] fn (int $age): int => $age, ['age' => 30]))
            ->toThrow(InvalidBaseModelException::class);
    });
});
