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

Errors raised while hydrating a parameter carry its field name as a dot-notation prefix, so a client sees the key it sent: `user.age` for the model parameter `$user`, `form.age` for one declared `#[Alias('form')]`. A parameter with no usable source, and a type hint naming a class that does not exist, are on the [call() reference](/call/#model-hydration).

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

Non-model parameters take a `$params` entry named after their field name, the next positional `$params` entry, a `$dependencies` entry named after their field name (an array or a `Container`), then the next positional dependency. The [call() reference](/call/#dependencies) lists the rules for internal functions, optional and required parameters, and variadic targets.

A dependency holding a closure tagged `#[Depends]` is a factory: `call()` invokes it and injects the result. A closure without the marker is injected as the value itself. Every parameter of a factory names a definition of the same `$dependencies`, so a factory builds its service from the other definitions; a parameter without a definition keeps its declared default. A `#[Depends(cache: true)]` factory runs once per run: every later injection of the same closure reuses the value it returned, and `Depends::clearCache()` drops those values.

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

The parameters of a factory name the definitions it builds from, so a service is wired without reaching into the container:

```php
<?php
// doctest: run
use Attributes\Strictify\Depends;
use function Attributes\Strictify\call;

function buildGreeting(string $message): string
{
    return $message;
}

echo call('buildGreeting', [], [
    'message' => #[Depends] fn (string $greeting): string => strtoupper($greeting),
    'greeting' => 'hello',
]), "\n"; // HELLO
```

`#[Depends]` also marks a parameter of the callable, where its `cache` flag belongs to that injection rather than to the definition. A marked parameter without the flag resolves a value of its own every time; with it, the value is filed under the parameter's field name for the run:

```php
<?php
// doctest: run
use Attributes\Strictify\Depends;
use Attributes\Strictify\Fields\Alias;
use function Attributes\Strictify\call;

function greetTwice(#[Depends] string $name, #[Depends(cache: true)] #[Alias('name')] string $cached): string
{
    return "{$name}/{$cached}";
}

$builds = 0;
$factory = #[Depends] function () use (&$builds): string {
    return 'v' . ++$builds;
};

echo call('greetTwice', [], ['name' => $factory]), "\n"; // v1/v2
```

A missing value for an optional parameter lets the engine apply its default:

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

## Strict and loose parameters

A scalar parameter is strict by default: the value must already have the declared type, and a mismatch reports under the parameter's field name. Declare [`#[CallConfigs(strict: false)]`](/call-configs/#strict) on the callable to coerce it.

```php
<?php
// doctest: run
use Attributes\Strictify\CallConfigs;
use Attributes\Strictify\Exceptions\ValidationException;
use function Attributes\Strictify\call;

function refund(int $amount): int
{
    return $amount;
}

try {
    call('refund', ['amount' => '100']);
} catch (ValidationException $e) {
    echo $e->getErrors()['amount'][0], "\n"; // Must be integer
}

#[CallConfigs(strict: false)]
function refundLoose(int $amount): int
{
    return $amount;
}

echo call('refundLoose', ['amount' => '100']), "\n"; // 100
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

## Containers

Instead of an array, pass a `Container`. It is only asked for the dependencies the call actually consumes, so a definition that builds a service runs only when a parameter needs it:

```php
<?php
// doctest: run
use Attributes\Strictify\Container;
use function Attributes\Strictify\call;

$container = new Container([
    'logger' => (object) ['name' => 'app'],
]);

function ship(stdClass $logger): string
{
    return "shipping with {$logger->name}";
}

echo call('ship', [], $container), "\n"; // shipping with app
```

`Container::get()` receives the `ReflectionParameter` of the parameter it serves, so a subclass can read a marker declared on the parameter — an `#[Inject('db')]`, say — and choose the definition from the declaration rather than the name. A `#[Depends]` closure in a definition is invoked to build the value; every other value is handed over as it is.

The container also answers for the properties of a model the call hydrates: a nested model or a service the payload omits is read from the same container, with the payload always winning. `validate()` on its own takes no container.

A lookup the container cannot satisfy is a `NotFoundException`, which `call()` catches to fall back to the declared default and then to its own `Field is required` error. Any other exception thrown by the container propagates as-is. Passing anything other than an `array` or a `Container` throws a `TypeError`.

## Sensitive parameters

A parameter marked `#[\SensitiveParameter]` or `#[Sensitive]` stays out of the errors `call()` raises itself; the engine's stack-trace redaction follows `#[\SensitiveParameter]` only, and the callable always receives the real value. See the [call() reference](/call/#sensitive-parameters) and [Sensitive data](/guides/sensitive-data/#sensitive-parameters-in-call).

## See also

- [call() reference](/call/)
- [Validating payloads](/guides/validating-payloads/)
- [Sensitive data](/guides/sensitive-data/)
