<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\Container;
use Attributes\Strictify\Depends;
use ReflectionFunction;
use ReflectionMethod;
use ReflectionParameter;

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

#[Depends]
function depends_test_target(): int
{
    return 123;
}

function depends_pair_target(int $first, int $second): array
{
    return [$first, $second];
}

class DependsTestTarget
{
    #[Depends]
    public function handle(): int
    {
        return 123;
    }
}
