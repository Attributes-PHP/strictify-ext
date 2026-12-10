---
title: "Guide: calling functions"
description: "Invoke any callable with validated model parameters and injected dependencies using call()."
---

# Calling functions

`call($function, $params, $dependencies)` invokes a function or callable: every `BaseModel`-typed parameter hydrates from `$params` through the same engine [validate()](/validate/) uses, and every other parameter is injected from `$dependencies`. See the [call() reference](/call/) for the signature.

A parameter finds its entry in `$params` by field name (`'user' => [...]`), or positionally (`[0 => [...]]`) for the parameters in declaration order. A parameter marked `#[Alias('form')]` takes `form` as its field name instead of its own:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use function Attributes\Strictify\call;

class User extends BaseModel
{
    public int $age;
    public string $name;
}

function registerUser(User $user): string
{
    return "registered {$user->name}";
}

// keyed by parameter name, or positionally as [['age' => 30, 'name' => 'Andre']]
echo call('registerUser', ['user' => ['age' => 30, 'name' => 'Andre']]), "\n"; // registered Andre
```

A parameter with no source at all, or with a source that is neither an array nor an instance of the model class, reports `Must be <model class>` under its field name. Errors raised while hydrating a parameter carry that field name as a dot-notation prefix, so a client sees the key it sent: `user.age` for the model parameter `$user`, `form.age` for one declared `#[Alias('form')]`. The [call() reference](/call/) shows a type hint that names a class which does not exist being reported the same way.

Aliases work for every parameter, models and dependencies alike:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Alias;
use function Attributes\Strictify\call;

class Signup extends BaseModel
{
    public string $email;
}

function signup(#[Alias('form')] Signup $contactUsData, #[Alias('mailer')] stdClass $service): string
{
    return $contactUsData->email.' via '.$service->name;
}

$mailer = (object) ['name' => 'smtp'];
echo call('signup', ['form' => ['email' => 'a@b.c']], ['mailer' => $mailer]), "\n"; // a@b.c via smtp
```

## Dependencies

Non-model parameters take a `$params` entry named after their field name, the next positional `$params` entry, a `$dependencies` entry named after their field name (an array or any `ArrayAccess` container), then the next positional dependency:

- Internal functions (whose signatures cannot declare models) are only matched positionally: `call('str_repeat', [], ['x', 3])` returns `xxx`.
- A dependency holding a closure tagged `#[Depends]` is a factory: `call()` invokes it and injects the result. A closure without the marker is injected as the value itself.
- A missing value for an optional parameter lets the engine apply the declared default, and the parameters after it are passed by name.
- A missing value for a required parameter is a field error: `call(fn (int $id) => $id, [])` throws a `ValidationException` with `['id' => ['Field is required']]`.
- Variadic targets receive the leftover positional `$params` entries, then the leftover positional dependencies.

The marker is read from the closure's function, so a `#[Depends]` function or method reached through `Closure::fromCallable()` or `$object->factory(...)` is a factory too. Every other callable — an untagged closure, an invokable object, a first-class callable whose declaration carries no marker — is injected as the value:

```php
<?php
// doctest: run
use Attributes\Strictify\Depends;
use function Attributes\Strictify\call;

function registerUser(string $name, int $id): string
{
    return "{$name}#{$id}";
}

function chooseStrategy(Closure $strategy): Closure
{
    return $strategy;
}

// tagged: call() invokes the closure and injects the result
echo call('registerUser', ['name' => 'Andre'], ['id' => #[Depends] fn (): int => 20]), "\n"; // Andre#20

// untagged: the closure itself is the value
$strategy = fn (): int => 20;
echo call('chooseStrategy', [], ['strategy' => $strategy]) === $strategy ? 'same closure' : 'not the closure', "\n"; // same closure
```

```php
<?php
// doctest: run
use function Attributes\Strictify\call;

function greet(string $name, string $punctuation = '!'): string
{
    return "Hello {$name}{$punctuation}";
}

echo call('greet', [], ['name' => 'Andre']), "\n"; // Hello Andre!
```

## Parameter constraints

[Constraint attributes](/constraints/) declared on a parameter run on the value it receives, whatever its source. A failure reports under the parameter's field name, the `#[Alias]` name included:

```php
<?php
// doctest: run
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Constraints\In;
use Attributes\Strictify\Fields\Constraints\Positive;
use function Attributes\Strictify\call;

function withdraw(#[Positive] int $amount): int
{
    return $amount;
}

try {
    call('withdraw', [], ['amount' => -5]);
} catch (ValidationException $e) {
    echo json_encode($e->getErrors()), "\n"; // {"amount":["Must be a positive number"]}
}

function tag(#[In('news', 'sport')] string ...$names): array
{
    return $names;
}

echo implode(',', call('tag', ['news', 'sport'])), "\n"; // news,sport
```

The [call() reference](/call/#parameter-constraints) covers malformed constraint arguments and the redaction of a `#[\SensitiveParameter]` value.

## Lazy containers

Instead of an array, pass any `ArrayAccess` instance — `ArrayObject` or a lazy DI container. The container is only asked for the dependencies the call actually consumes: `offsetGet()` runs solely for parameters that look a value up, so a service inside a lazy container is constructed only when a parameter needs it:

```php
<?php
// doctest: run
use function Attributes\Strictify\call;

$container = new ArrayObject(['logger' => (object) ['name' => 'app']]);

function ship(stdClass $logger): string
{
    return "shipping with {$logger->name}";
}

echo call('ship', [], $container), "\n"; // shipping with app
```

Exceptions thrown by a container's `offsetExists()`/`offsetGet()` propagate as-is. Passing anything other than an `array` or `ArrayAccess` throws a `TypeError`.

## Sensitive parameters

When the target's parameter is marked `#[\SensitiveParameter]`, `call()` reports a missing dependency as a `CallException` worded positionally (`No value provided for parameter 2 of login().`) instead of naming the parameter, and the engine replaces the argument with a `\SensitiveParameterValue` object in `getTrace()`/`getTraceAsString()` of any exception the callable throws — while the callable still receives the real value:

```php
<?php
function login(string $user, #[\SensitiveParameter] string $password): void
{
    throw new RuntimeException('failed');
}

call('login', [], ['user' => 'andre', 'password' => $secret]);
// RuntimeException trace frame: login('andre', Object(SensitiveParameterValue))
```

## See also

- [call() reference](/call/)
- [Validating payloads](/guides/validating-payloads/)
- [Sensitive data](/guides/sensitive-data/)
