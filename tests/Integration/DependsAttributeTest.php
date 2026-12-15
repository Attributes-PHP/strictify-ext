<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\Container;
use Attributes\Strictify\Depends;
use Attributes\Strictify\Exceptions\InvalidBaseModelException;
use Attributes\Strictify\Exceptions\MaxDepthException;
use Attributes\Strictify\Fields\Alias;
use ReflectionFunction;
use ReflectionMethod;
use ReflectionParameter;
use ReflectionProperty;

use function Attributes\Strictify\call;

it('Depends is a valid PHP Attribute for functions and methods', function () {
    $function = new ReflectionFunction(depends_test_target(...));
    $method = new ReflectionMethod(DependsTestTarget::class, 'handle');
    $closure = new ReflectionFunction(#[Depends] fn (): int => 123);

    expect($function->getAttributes(Depends::class))->toHaveCount(1);
    expect($method->getAttributes(Depends::class))->toHaveCount(1);
    expect($closure->getAttributes(Depends::class))->toHaveCount(1);

    expect($function->getAttributes()[0]->newInstance())->toBeInstanceOf(Depends::class);
    expect($method->getAttributes()[0]->newInstance())->toBeInstanceOf(Depends::class);
});

it('exposes the cache flag, false by default', function () {
    $flagged = (new ReflectionFunction(#[Depends(cache: true)] fn (): int => 123))->getAttributes(Depends::class)[0]->newInstance();
    $default = (new ReflectionFunction(#[Depends] fn (): int => 123))->getAttributes(Depends::class)[0]->newInstance();

    expect($flagged->cache)->toBeTrue();
    expect($default->cache)->toBeFalse();
});

it('calls a #[Depends(cache: true)] factory once and injects its value for every parameter', function () {
    $calls = 0;
    $factory = #[Depends(cache: true)] function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_pair_target(...), [], ['first' => $factory, 'second' => $factory]))->toBe([1, 1]);
});

it('calls a #[Depends] factory once per injection without the flag', function () {
    $calls = 0;
    $factory = #[Depends] function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_pair_target(...), [], ['first' => $factory, 'second' => $factory]))->toBe([1, 2]);
});

it('reuses the cached value of a container definition', function () {
    $calls = 0;
    $container = new Container([
        'value' => #[Depends(cache: true)] function () use (&$calls): int {
            return ++$calls;
        },
    ]);
    $parameter = new ReflectionParameter(fn (int $value) => $value, 0);

    expect($container->get('value', $parameter))->toBe(1);
    expect($container->get('value', $parameter))->toBe(1);
});

it('keeps calling a container definition without the flag', function () {
    $calls = 0;
    $container = new Container([
        'value' => #[Depends] function () use (&$calls): int {
            return ++$calls;
        },
    ]);
    $parameter = new ReflectionParameter(fn (int $value) => $value, 0);

    expect($container->get('value', $parameter))->toBe(1);
    expect($container->get('value', $parameter))->toBe(2);
});

it('drops the cached values on demand', function () {
    $calls = 0;
    $factory = #[Depends(cache: true)] function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_pair_target(...), [], ['first' => $factory, 'second' => $factory]))->toBe([1, 1]);

    Depends::clearCache();

    expect(call(depends_pair_target(...), [], ['first' => $factory, 'second' => $factory]))->toBe([2, 2]);
});

it('resolves the parameters of a factory from the same dependencies', function () {
    $definitions = [
        'value' => #[Depends] fn (string $dsn): string => strtoupper($dsn),
        'dsn' => 'pdo:x',
    ];

    expect(call(depends_value_target(...), [], $definitions))->toBe('PDO:X');
});

it('resolves a chain of factories', function () {
    $definitions = [
        'value' => #[Depends] fn (string $one): string => $one . '-two',
        'one' => #[Depends] fn (string $base): string => $base . '-one',
        'base' => 'base',
    ];

    expect(call(depends_value_target(...), [], $definitions))->toBe('base-one-two');
});

it('builds a definition shared by two factories once per run', function () {
    $calls = 0;

    $definitions = [
        'rows' => #[Depends(cache: true)] function () use (&$calls): int {
            return ++$calls;
        },
        'first' => #[Depends] fn (int $rows): int => $rows,
        'second' => #[Depends] fn (int $rows): int => $rows,
    ];

    expect(call(depends_pair_target(...), [], $definitions))->toBe([1, 1]);
    expect($calls)->toBe(1);
});

it('hands the container the declaration of the factory parameter it resolves', function () {
    $container = new DependsTaggedContainer([
        'db.read' => 'replica',
        'value' => #[Depends] fn (#[DependsRoute('db.read')] string $db): string => $db,
    ]);

    expect(call(depends_value_target(...), [], $container))->toBe('replica');
});

it('keeps the declared default of a factory parameter without a definition', function () {
    $definitions = ['value' => #[Depends] fn (string $dsn = 'fallback'): string => $dsn];

    expect(call(depends_value_target(...), [], $definitions))->toBe('fallback');
});

it('fails when a required parameter of a factory has no definition', function () {
    $definitions = ['value' => #[Depends] fn (string $dsn): string => $dsn];

    expect(fn () => call(depends_value_target(...), [], $definitions))
        ->toThrow(InvalidBaseModelException::class, 'needs a definition for "dsn"');
});

it('rejects a factory parameter taken by reference', function () {
    $definitions = [
        'value' => #[Depends] fn (string &$dsn): string => $dsn,
        'dsn' => 'pdo:x',
    ];

    expect(fn () => call(depends_value_target(...), [], $definitions))
        ->toThrow(InvalidBaseModelException::class, 'cannot take $dsn by reference');
});

it('passes no argument to a variadic factory parameter', function () {
    $definitions = [
        'value' => #[Depends] fn (string ...$dsn): int => count($dsn),
        'dsn' => 'pdo:x',
    ];

    expect(call(depends_count_target(...), [], $definitions))->toBe(0);
});

it('stops a cyclic chain of factories with MaxDepthException', function () {
    $definitions = [
        'value' => #[Depends] fn (string $other): string => $other,
        'other' => #[Depends] fn (string $value): string => $value,
    ];

    expect(fn () => call(depends_value_target(...), [], $definitions, 4))
        ->toThrow(MaxDepthException::class, 'Maximum dependency nesting depth of 4 exceeded');
});

it('resolves a factory parameter through its #[Alias]', function () {
    $container = new Container([
        'db.read' => 'replica',
        'value' => #[Depends] fn (#[Alias('db.read')] string $db): string => $db,
    ]);

    expect(call(depends_value_target(...), [], $container))->toBe('replica');
});

it('caches the value of a parameter marked #[Depends(cache: true)]', function () {
    $calls = 0;
    $factory = #[Depends] function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_marked_target(...), [], ['first' => $factory]))->toBe([1, 2, 2]);
});

it('keeps the parameter cache for one run', function () {
    $calls = 0;
    $factory = #[Depends] function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_marked_target(...), [], ['first' => $factory]))->toBe([1, 2, 2]);
    expect(call(depends_marked_target(...), [], ['first' => $factory]))->toBe([3, 4, 4]);
});

it('resolves a parameter marked #[Depends] without a cache every time', function () {
    $calls = 0;
    $factory = #[Depends] function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_plain_target(...), [], ['first' => $factory]))->toBe([1, 2]);
});

it('caches a marked parameter resolved from a container', function () {
    $calls = 0;
    $container = new Container([
        'first' => #[Depends] function () use (&$calls): int {
            return ++$calls;
        },
    ]);

    expect(call(depends_marked_target(...), [], $container))->toBe([1, 2, 2]);
});

it('keeps the declared default of a marked parameter without a definition', function () {
    expect(call(depends_default_target(...), [], []))->toBe(7);
});

#[Depends]
function depends_test_target(): int
{
    return 123;
}

function depends_marked_target(#[Depends] int $first, #[Depends(cache: true)] #[Alias('first')] int $second, #[Depends(cache: true)] #[Alias('first')] int $third): array
{
    return [$first, $second, $third];
}

function depends_plain_target(#[Depends] int $first, #[Depends] #[Alias('first')] int $second): array
{
    return [$first, $second];
}

function depends_default_target(#[Depends(cache: true)] int $missing = 7): int
{
    return $missing;
}

function depends_pair_target(int $first, int $second): array
{
    return [$first, $second];
}

function depends_value_target(string $value): string
{
    return $value;
}

function depends_count_target(int $value): int
{
    return $value;
}

#[\Attribute(\Attribute::TARGET_PARAMETER)]
final class DependsRoute
{
    public function __construct(public string $id) {}
}

final class DependsTaggedContainer extends Container
{
    public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
    {
        foreach ($reflection->getAttributes(DependsRoute::class) as $attribute) {
            $id = $attribute->newInstance()->id;
        }

        return parent::get($id, $reflection);
    }
}

class DependsTestTarget
{
    #[Depends]
    public function handle(): int
    {
        return 123;
    }
}
