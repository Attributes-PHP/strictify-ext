---
title: "call()"
description: 'Reference for the Attributes\Strictify\call() function: model hydration, dependencies and lazy ArrayAccess containers.'

---

# call()

Calls a function or callable with validated models: `BaseModel` parameters hydrate from the raw data array through the same engine [validate()](/validate/) uses, and every other parameter is injected from a dependencies array or `ArrayAccess` container.

```php
<?php
namespace Attributes\Strictify;

function call(string|callable $function, array $params, array|ArrayAccess $dependencies = [], int $maxDepth = 512): mixed
```

```php
<?php
use function Attributes\Strictify\call;

$result = call(myFunction(...), $rawData, $dependencies);
```

## Parameters

| Parameter | Type | Description |
| --------- | ---- | ----------- |
| `$function` | `string\|callable` | The function name or callable to invoke. |
| `$params` | `array` | The raw data, taken by field name (the parameter name or its `#[Alias]` name) or positionally and hydrated into every `BaseModel` parameter exactly like [validate()](/validate/). |
| `$dependencies` | `array\|ArrayAccess` | Values for the non-model parameters, matched by field name first and then positionally. Defaults to `[]`. |
| `$maxDepth` | `int` | Nesting limit for this run: how many models deep the hydrated parameters may nest before a `MaxDepthException` is thrown. Defaults to 512; the value must be greater than 0. |

## Model hydration

Every `BaseModel`-typed parameter of the callable is hydrated from `$params` through the full validate() flow: strict/loose mode, [aliases](/guides/aliases/), array type-hint attributes, hooks and `ValidationException` with dot-notation field paths all behave identically. A parameter finds its entry by field name, or takes the next positional entry; an entry holding an instance of the model class is passed through as it is. The [calling functions guide](/guides/calling-functions/) runs this end to end.

The field name of a parameter is its name, or the `#[Alias]` name it declares:

```php
<?php
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Alias;
use function Attributes\Strictify\call;

class Contact extends BaseModel
{
    public string $email;
}

function contact(#[Alias('form')] Contact $contactUsData): string
{
    return $contactUsData->email;
}

echo call('contact', ['form' => ['email' => 'a@b.c']]), "\n"; // a@b.c
```

A parameter with no source at all, or with a source that is neither an array nor an instance of the model class, reports `Must be <model class>` under its field name. Errors raised while hydrating a parameter carry that field name as a dot-notation prefix: `user.age` for the model parameter `$user`, `form.age` for one declared `#[Alias('form')]`.

A type hint that names a class which does not exist can never be satisfied, so the parameter reports it instead of passing the raw payload to the callable:

```php
<?php
call('contact', ['form' => ['email' => 'a@b.c']]);
// ValidationException: ['form' => ['The type hint class Unknown of parameter $contactUsData of contact() does not exist.']]
```

## Dependencies

Non-model parameters take a `$params` entry named after their field name, the next positional `$params` entry, a `$dependencies` entry named after their field name, then the next positional dependency — in that order:

- Internal functions (whose signatures cannot declare models) are only matched positionally: `call('str_repeat', [], ['x', 3])` returns `xxx`.
- A dependency holding a closure tagged `#[Depends]` is a factory: `call()` invokes it and injects the result. A closure without the marker is injected as the value itself.
- A missing value for an optional parameter lets the engine apply the declared default, and the parameters after it are passed by name.
- A missing value for a required parameter throws a `CallException` (an `ArgumentCountError` subclass): `No value provided for parameter $second of registerUser().`.
- Variadic targets receive the leftover positional `$params` entries, then the leftover positional dependencies.

The marker is read from the closure's function, so a `#[Depends]` function or method reached through `Closure::fromCallable()` or `$object->factory(...)` is a factory too. Every other callable — an untagged closure, an invokable object, a first-class callable whose declaration carries no marker — is injected as the value:

```php
<?php
use Attributes\Strictify\Depends;

// tagged: call() invokes the closure and injects the result
call('registerUser', ['user' => ['age' => 30, 'name' => 'Andre']], ['id' => #[Depends] fn (): int => 20]);
// $id = 20

// untagged: the closure itself is the value
call('subscribe', ['email' => 'a@b.c'], ['notifier' => fn (): int => 20]);
// $notifier = the Closure
```

## Lazy ArrayAccess containers

Instead of an array, pass any `ArrayAccess` instance — `ArrayObject` or a lazy DI container. The container is only asked for the dependencies the call actually consumes: `offsetGet()` runs solely for parameters that look a value up by name or position, so a service inside a lazy container is constructed only when a parameter needs it.

```php
<?php
// doctest: run
use function Attributes\Strictify\call;

class LazyContainer implements ArrayAccess
{
    public array $built = [];

    public function __construct(private array $factories) {}

    public function offsetExists(mixed $offset): bool
    {
        return isset($this->factories[$offset]);
    }

    public function offsetGet(mixed $offset): mixed
    {
        $this->built[] = $offset;

        return ($this->factories[$offset])();
    }

    public function offsetSet(mixed $offset, mixed $value): void {}

    public function offsetUnset(mixed $offset): void {}
}

$container = new LazyContainer([
    'logger' => fn (): stdClass => (object) ['name' => 'app'],
    'mailer' => fn (): stdClass => (object) ['name' => 'smtp'],
]);

function ship(stdClass $logger): string
{
    return "shipping with {$logger->name}";
}

echo call('ship', [], $container), "\n";    // shipping with app
echo implode(', ', $container->built), "\n"; // logger
```

Exceptions thrown by a container's `offsetExists()`/`offsetGet()` propagate as-is. Passing anything other than an `array` or `ArrayAccess` (an integer, a plain object, a string) throws a `TypeError`.

## Sensitive parameters

When the target's parameter is marked `#[\SensitiveParameter]`, `call()` keeps it out of the errors it raises itself: a missing required dependency is reported positionally (`No value provided for parameter 2 of login().`) instead of naming the parameter, and so is a type-hint class that does not exist. Stack-trace redaction is unchanged — the engine replaces the argument with a `\SensitiveParameterValue` object in `getTrace()`/`getTraceAsString()` of any exception the callable throws, while the callable still receives the real value. The [calling functions guide](/guides/calling-functions/) shows the resulting trace frame.

## Return value

`call()` returns the callable's return value, unchanged.

## See also

- [Calling functions guide](/guides/calling-functions/)
- [validate() reference](/validate/)
- [Sensitive data](/guides/sensitive-data/)
