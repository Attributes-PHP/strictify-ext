<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Container;
use Attributes\Strictify\Depends;
use Attributes\Strictify\Exceptions\InvalidDependencyException;
use Attributes\Strictify\Exceptions\MaxDepthException;
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Alias;
use Closure;
use ReflectionFunction;
use ReflectionParameter;
use ReflectionProperty;

use function Attributes\Strictify\call;

it('marks a parameter and a property, and the cache flag is readable', function () {
    $factory = new ReflectionFunction(fn (): int => 123);
    $parameter = (new ReflectionFunction(fn (#[Depends(cache: true)] int $value) => $value))->getParameters()[0];
    $property = (new ReflectionProperty(DependsMarkedModel::class, 'service'))->getAttributes(Depends::class);

    expect($factory->getAttributes(Depends::class))->toHaveCount(0);
    expect($parameter->getAttributes(Depends::class))->toHaveCount(1);
    expect($property)->toHaveCount(1);

    expect($parameter->getAttributes(Depends::class)[0]->newInstance()->cache)->toBeTrue();
    expect($property[0]->newInstance()->cache)->toBeFalse();
});

it('builds the definition of a marked parameter', function () {
    $definitions = ['value' => fn (): string => 'built'];

    expect(call(depends_marked_target(...), [], $definitions))->toBe('built');
});

it('injects the definition of an unmarked parameter as it is', function () {
    $factory = fn (): string => 'built';

    expect(call(depends_plain_target(...), [], ['value' => $factory]))->toBe($factory);
});

it('fails when a marked parameter holds a value it cannot build', function () {
    expect(fn () => call(depends_marked_target(...), [], ['value' => 'raw']))
        ->toThrow(InvalidDependencyException::class, 'needs a callable factory for "value", string given');
});

it('fails when a marked property holds a value it cannot build', function () {
    $container = new Container(['service' => 'raw']);

    expect(fn () => call(depends_model_target(...), ['payload' => ['name' => 'x']], $container))
        ->toThrow(InvalidDependencyException::class, 'needs a callable factory for "service", string given');
});

it('builds the marked property the payload leaves out', function () {
    $container = new Container(['service' => fn (): DependsService => new DependsService(7)]);

    $model = call(depends_model_target(...), ['payload' => ['name' => 'x']], $container);

    expect($model->service->value)->toBe(7);
});

it('lets the payload win over a marked property', function () {
    $container = new Container(['service' => fn (): DependsService => new DependsService(7)]);

    $model = call(depends_model_target(...), ['payload' => ['name' => 'x', 'service' => new DependsService(99)]], $container);

    expect($model->service->value)->toBe(99);
});

it('builds the marked property from a definitions array', function () {
    $definitions = ['service' => fn (): DependsService => new DependsService(3)];

    $model = call(depends_model_target(...), ['payload' => ['name' => 'x']], $definitions);

    expect($model->service->value)->toBe(3);
});

it('keeps an unmarked property of a model out of the definitions array', function () {
    $definitions = ['service' => fn (): DependsService => new DependsService(3)];

    expect(fn () => call(depends_plain_model_target(...), ['payload' => ['name' => 'x']], $definitions))
        ->toThrow(ValidationException::class);
});

it('builds a cached property once per run', function () {
    $calls = 0;
    $factory = function () use (&$calls): DependsService {
        return new DependsService(++$calls);
    };

    $models = call(depends_cached_model_target(...), ['one' => ['name' => 'a'], 'two' => ['name' => 'b']], ['service' => $factory]);

    expect([$models[0]->service->value, $models[1]->service->value])->toBe([1, 1]);
});

it('leaves a marker on a property outside the schema alone', function () {
    $container = new Container(['service' => fn (): DependsService => new DependsService(3)]);

    $model = call(depends_hidden_model_target(...), ['payload' => ['name' => 'x']], $container);
    $static = new ReflectionProperty(DependsHiddenModel::class, 'static');

    expect([$model->hidden(), $static->isInitialized()])->toBe([[false, false], false]);
});

it('builds a field shared by two marked parameters once with the flag', function () {
    $calls = 0;
    $factory = function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_shared_target(...), [], ['one' => $factory]))->toBe([1, 1]);
});

it('builds a field for every marked parameter without the flag', function () {
    $calls = 0;
    $factory = function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_repeated_target(...), [], ['one' => $factory]))->toBe([1, 2]);
});

it('reuses the value an unmarked point of the field built', function () {
    $calls = 0;
    $factory = function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_mixed_target(...), [], ['one' => $factory]))->toBe([1, 1]);
});

it('builds again in a later run with another factory', function () {
    $builds = 0;
    $factory = function () use (&$builds): string {
        return 'v' . ++$builds;
    };

    expect(call(depends_named_target(...), [], ['name' => $factory]))->toBe('v1/v1');

    $another = function () use (&$builds): string {
        return 'v' . ++$builds;
    };

    expect(call(depends_named_target(...), [], ['name' => $another]))->toBe('v2/v2');
});

it('keeps the cached field for one run', function () {
    $calls = 0;
    $factory = function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_shared_target(...), [], ['one' => $factory]))->toBe([1, 1]);
    expect(call(depends_shared_target(...), [], ['one' => $factory]))->toBe([2, 2]);
});

it('drops the cached fields on demand', function () {
    $calls = 0;
    $factory = function () use (&$calls): int {
        return ++$calls;
    };

    expect(call(depends_int_target(...), [], ['value' => $factory]))->toBe(1);

    Depends::clearCache();

    expect(call(depends_int_target(...), [], ['value' => $factory]))->toBe(2);
});

it('hands the container definition over for the marked point to build', function () {
    $factory = fn (): DependsService => new DependsService(1);
    $container = new Container(['service' => $factory]);

    expect($container->get('service', new ReflectionParameter(fn (DependsService $service) => $service, 0)))->toBe($factory);
});

it('resolves the parameters of a factory as definitions of the same source', function () {
    $definitions = [
        'value' => fn (string $name): string => "hello {$name}",
        'name' => 'andre',
    ];

    expect(call(depends_marked_target(...), [], $definitions))->toBe('hello andre');
});

it('resolves a factory parameter through its #[Alias]', function () {
    $container = new Container([
        'db.read' => 'replica',
        'value' => fn (#[Alias('db.read')] string $db): string => $db,
    ]);

    expect(call(depends_marked_target(...), [], $container))->toBe('replica');
});

it('keeps the declared default of a factory parameter without a definition', function () {
    $definitions = ['value' => fn (string $db = 'fallback'): string => $db];

    expect(call(depends_marked_target(...), [], $definitions))->toBe('fallback');
});

it('rejects a factory parameter taken by reference', function () {
    $definitions = ['value' => fn (string &$db): string => $db];

    expect(fn () => call(depends_marked_target(...), [], $definitions))
        ->toThrow(\Attributes\Strictify\Exceptions\InvalidBaseModelException::class, 'cannot take $db by reference');
});

it('builds a marked argument of a factory before calling it', function () {
    $definitions = [
        'value' => fn (#[Depends] string $inner): string => "[{$inner}]",
        'inner' => fn (): string => 'deep',
    ];

    expect(call(depends_marked_target(...), [], $definitions))->toBe('[deep]');
});

it('stops a cyclic chain of factories with MaxDepthException', function () {
    $definitions = ['value' => fn (#[Depends] string $value): string => $value];

    expect(fn () => call(depends_marked_target(...), [], $definitions, 4))
        ->toThrow(MaxDepthException::class, 'Maximum dependency nesting depth of 4 exceeded');
});

function depends_marked_target(#[Depends] string $value): string
{
    return $value;
}

function depends_plain_target(Closure $value): Closure
{
    return $value;
}

function depends_int_target(#[Depends(cache: true)] int $value): int
{
    return $value;
}

function depends_shared_target(#[Depends(cache: true)] int $one, #[Depends(cache: true)] #[Alias('one')] int $two): array
{
    return [$one, $two];
}

function depends_repeated_target(#[Depends] int $one, #[Depends] #[Alias('one')] int $two): array
{
    return [$one, $two];
}

function depends_mixed_target(#[Depends] int $one, #[Depends(cache: true)] #[Alias('one')] int $two): array
{
    return [$one, $two];
}

function depends_named_target(#[Depends] string $name, #[Depends(cache: true)] #[Alias('name')] string $cached): string
{
    return "{$name}/{$cached}";
}

function depends_model_target(array $payload): DependsMarkedModel
{
    return \Attributes\Strictify\validate($payload, new DependsMarkedModel());
}

function depends_plain_model_target(array $payload): DependsPlainModel
{
    return \Attributes\Strictify\validate($payload, new DependsPlainModel());
}

function depends_cached_model_target(array $one, array $two): array
{
    return [
        \Attributes\Strictify\validate($one, new DependsCachedModel()),
        \Attributes\Strictify\validate($two, new DependsCachedModel()),
    ];
}

function depends_hidden_model_target(array $payload): DependsHiddenModel
{
    return \Attributes\Strictify\validate($payload, new DependsHiddenModel());
}

final class DependsService
{
    public function __construct(public int $value) {}
}

final class DependsMarkedModel extends BaseModel
{
    public string $name;

    #[Depends]
    public DependsService $service;
}

final class DependsPlainModel extends BaseModel
{
    public string $name;

    public DependsService $service;
}

final class DependsCachedModel extends BaseModel
{
    public string $name;

    #[Depends(cache: true)]
    public DependsService $service;
}

final class DependsHiddenModel extends BaseModel
{
    public string $name;

    #[Depends]
    private DependsService $service;

    #[Depends]
    protected DependsService $protected;

    #[Depends]
    public static DependsService $static;

    public function hidden(): array
    {
        return [
            (new ReflectionProperty($this, 'service'))->isInitialized($this),
            (new ReflectionProperty($this, 'protected'))->isInitialized($this),
        ];
    }
}
