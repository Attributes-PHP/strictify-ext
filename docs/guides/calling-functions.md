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

Dependencies come from `$dependencies`, keyed by the parameter name, so a service is wired without touching the payload. The [call() reference](/call/#dependencies) covers the positional fallback, internal functions, variadics and caching.

`#[Depends]` on a parameter asks for its definition to be built: the definition must be a callable factory, and its result is the value. Without the marker the definition is injected as it is — a closure included:

```php
<?php
// doctest: run
use Attributes\Strictify\Depends;
use function Attributes\Strictify\call;

function registerUser(string $name, #[Depends] int $id): string
{
    return "{$name}#{$id}";
}

function chooseStrategy(Closure $strategy): Closure
{
    return $strategy;
}

// marked: call() invokes the definition and injects its result
echo call('registerUser', ['name' => 'Andre'], ['id' => fn (): int => 20]), "\n"; // Andre#20

// unmarked: the closure itself is the value
$strategy = fn (): int => 20;
echo call('chooseStrategy', [], ['strategy' => $strategy]) === $strategy ? 'same closure' : 'not the closure', "\n"; // same closure
```

A factory declares the definitions it builds from as its parameters, so a service is wired without reaching into the container:

```php
<?php
// doctest: run
use Attributes\Strictify\Depends;
use function Attributes\Strictify\call;

function buildGreeting(#[Depends] string $message): string
{
    return $message;
}

echo call('buildGreeting', [], [
    'message' => fn (string $greeting): string => strtoupper($greeting),
    'greeting' => 'hello',
]), "\n"; // HELLO
```

The `useCache` flag belongs to the point that consumes the definition. Every build is filed under the field name for the run: a marked parameter without the flag ignores that file and builds a value of its own every time, with the flag it reuses the filed value instead of calling the factory again:

```php
<?php
// doctest: run
use Attributes\Strictify\Depends;
use Attributes\Strictify\Fields\Alias;
use function Attributes\Strictify\call;

function greetTwice(#[Depends] string $name, #[Depends(useCache: true)] #[Alias('name')] string $cached): string
{
    return "{$name}/{$cached}";
}

$builds = 0;
$factory = function () use (&$builds): string {
    return 'v' . ++$builds;
};

echo call('greetTwice', [], ['name' => $factory]), "\n"; // v1/v1

// the filed values belong to the run, so the next call builds again
$anotherFactory = function () use (&$builds): string {
    return 'v' . ++$builds;
};

echo call('greetTwice', [], ['name' => $anotherFactory]), "\n"; // v2/v2
```

A `BaseModel` property takes the marker as well, and is built the same way when the payload leaves it out. The [call() reference](/call/#containers) shows the property side.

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

A scalar parameter follows the `strict_types` of the file that calls `call()`: the value must already have the declared type, and a mismatch reports under the parameter's field name. Pass the `$strict` argument to decide it at the call, or declare [`#[CallConfigs(strict: false)]`](/call-configs/#strict) on the callable to coerce it.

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

Instead of an array, pass a `ContainerInterface` implementation. The built-in `Container` resolves definitions by field name; you can also write your own implementation that resolves from the type-hint, a marker attribute, or an external service. The container is only asked for the dependencies the call actually consumes, so a definition that builds a service runs only when a parameter needs it:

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

`Container::get()` receives the `ReflectionParameter` of the parameter it serves, so a subclass can read a marker declared on the parameter — an `#[Inject('db')]`, say — and choose the definition from the declaration rather than the name. The definition comes back as it is: the `#[Depends]` marker on the parameter decides whether it is invoked.

Any class implementing `ContainerInterface` can serve as the source, not just the built-in `Container`. `TypeHintContainer` extends `Container` with the same definitions and, by default, resolves exactly like one; its `get()` also receives a descriptor of the type arm being validated as an optional third argument, so a subclass can let the arm change which value is returned. The descriptor is a `Type` enum case for a builtin arm (`Type::int`, `Type::string`, `Type::array`, `Type::null`, ...) and the full-namespace class-name string for a class/interface/enum arm. For a `TypeHintContainer`, `call()` tries a union arm by arm — a simple type (`int $name`) comes as one call with `Type::int`, a union (`int|string $name`) as `Type::int` then `Type::string` when the first throws `NotFoundException`, and an intersection (`A&B $name`) as a single call carrying an `Intersection` instance whose `->of` lists the member class names. The built-in `Container` and other implementations keep the plain single-call behavior. See the [call() reference](/call/#type-hint-aware-containers) for an example.

The source also answers for the properties of a model the call hydrates: a nested model or a service the payload omits is read from the same `ContainerInterface` implementation or definitions array, with the payload always winning. An unmarked property is only served by a container; a property marked `#[Depends]` reads either source and builds its definition. `validate()` on its own takes no source.

A lookup the container cannot satisfy throws `NotFoundException`, which `call()` catches to fall back to the declared default and then to its own `Field is required` error. Any other exception thrown by the container propagates as-is. Passing anything other than an `array` or a `ContainerInterface` implementation throws a `TypeError`.

## Sensitive parameters

A parameter marked `#[\SensitiveParameter]` or `#[Sensitive]` stays out of the errors `call()` raises itself; the engine's stack-trace redaction follows `#[\SensitiveParameter]` only, and the callable always receives the real value. See the [call() reference](/call/#sensitive-parameters) and [Sensitive data](/guides/sensitive-data/#sensitive-parameters-in-call).

## See also

- [call() reference](/call/)
- [Validating payloads](/guides/validating-payloads/)
- [Sensitive data](/guides/sensitive-data/)
