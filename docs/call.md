---
title: "call()"
description: 'Reference for the Attributes\Strictify\call() function: model hydration, dependencies and containers.'

---

# call()

Calls a function or callable with validated models: `BaseModel` parameters hydrate from the raw data array through the same engine [validate()](/validate/) uses, and every other parameter is injected from a dependencies array or a `ContainerInterface` implementation.

```php
<?php
namespace Attributes\Strictify;

function call(string|callable $function, array $params, array|ContainerInterface $dependencies = [], int $maxDepth = 512, ?bool $strict = null): mixed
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
| `$dependencies` | `array\|ContainerInterface` | Values for the non-model parameters, matched by field name first and then positionally. Defaults to `[]`. A [Container](/call/#containers) (or any `ContainerInterface` implementation) is asked for the declaration behind every parameter it serves. |
| `$maxDepth` | `int` | Nesting limit for this run: how many models deep the hydrated parameters may nest, and how deep `#[Depends]` factories may resolve each other, before a `MaxDepthException` is thrown. Defaults to 512; the value must be greater than 0. |
| `$strict` | `?bool` | Strictness of the scalar parameters of the callable for this run, when its [`#[CallConfigs]`](/call-configs/#strict) leaves `strict` null. `true` requires the exact type, `false` coerces like a loose-mode property. Defaults to `null`, which falls through to the `strict_types` of the file that calls `call()`. Model parameters keep their own [`#[ModelConfigs]`](/model-configs/). |

## Model hydration

Every `BaseModel`-typed parameter of the callable is hydrated from `$params` through the full validate() flow: the model's own strict/loose mode, [aliases](/guides/aliases/), array type-hint attributes, hooks and `ValidationException` with dot-notation field paths all behave identically. The scalar parameters follow the callable's own [`#[CallConfigs]`](/call-configs/). A parameter finds its entry by field name, or takes the next positional entry; an entry holding an instance of the model class is passed through as it is. The [calling functions guide](/guides/calling-functions/) runs this end to end.

The field name of a parameter is its name, the name the `aliasGenerator` of the callable derives from it, or the `#[Alias]` name it declares:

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

A required parameter with no source at all, or with a source that is neither an array nor an instance of the model class, reports `Must be <model class>` under its field name. An optional one falls back to its declared default instead, and a `null` source satisfies a nullable hint. Errors raised while hydrating a parameter carry that field name as a dot-notation prefix: `user.age` for the model parameter `$user`, `form.age` for one declared `#[Alias('form')]`.

A union hint that names exactly one `BaseModel` arm hydrates it: `Contact|Unknown $value` reads a params array like `Contact $value`. A payload that belongs to another arm of the hint is passed through untouched.

A type hint that names a class which does not exist can never be satisfied, so the parameter reports it instead of passing the raw payload to the callable. The check covers every arm of a union, an intersection and a DNF group, one message per missing class:

```php
<?php
call('contact', ['form' => ['email' => 'a@b.c']]);
// ValidationException: ['form' => ['The type hint class Unknown of parameter $contactUsData of contact() does not exist.']]
```

A nullable hint still accepts `null`; it reports its missing class only once it is given a non-null value.

## Strict and loose parameters

A scalar parameter takes its mode from the first of these that applies:

1. the [`#[CallConfigs(strict:)]`](/call-configs/#strict) of the callable, when it declares `true` or `false`. It always wins, the `$strict` argument included.
2. the `$strict` argument of the call, when the attribute leaves it `null` or is absent.
3. the `strict_types` of the file that calls `call()`, read the way the engine reads it for a direct call.

A `call()` triggered from inside another run resolves on its own: it does not inherit the mode of the run that triggers it, so each call states its own argument or follows the file it is written in. The parameters of a [`#[Depends]`](/call/#dependencies) factory are the exception: they are not the caller's own call, so they follow the run that resolves them.

A model parameter follows the same shape, one level down: the `#[ModelConfigs(strict:)]` of its class, then the `$strict` argument of the `call()` that hydrates it, then the `strict_types` of the file that calls that `call()` — or the `validate()`.

So a callable with no attribute is strict in a file that declares `strict_types=1`, and coerces in a file that omits it. The examples below run in a file without the declaration:

```php
<?php
// doctest: expect-throw
use function Attributes\Strictify\call;

function withdraw(int $amount): int
{
    return $amount;
}

call('withdraw', ['amount' => '100'], strict: true);
// ValidationException: ['amount' => ['Must be integer']]
```

```php
<?php
// doctest: run
use Attributes\Strictify\CallConfigs;
use function Attributes\Strictify\call;

// no strict_types in this file, so the parameter coerces
echo call(fn (int $amount): int => $amount, ['amount' => '100']), "\n"; // 100

// the attribute of the callable decides, whatever the call asks for
echo call(#[CallConfigs(strict: false)] fn (int $amount): int => $amount, ['amount' => '100'], strict: true), "\n"; // 100
```

Loose mode coerces with the [rules a property follows](/validate/#coercion-in-loose-mode), a `bool` parameter included. A failed parameter reports under its field name — the `#[Alias]` name when it declares one. A coerced or normalized value is what the callable receives: `$params` itself is left as it was passed, since it is taken by value and may be an array literal shared with other calls. The [string normalizations](/call-configs/#string-normalizations) and the [alias generator](/call-configs/#aliasgenerator) of the callable apply to a parameter the way they apply to a model property.

Only scalars are checked. An array, an object or a resource is left to the engine and to the model hydration, and a model parameter keeps its own `#[ModelConfigs]`.

## Parameter constraints

The [constraint attributes](/constraints/) a parameter declares run on the value it receives, exactly like the ones a property declares run on its value. Built-in and userland constraints alike run in declaration order, and each failing one reports its message under the parameter's field name — the `#[Alias]` name when the parameter declares one:

```php
<?php
// doctest: run
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Constraints\Positive;
use function Attributes\Strictify\call;

function withdraw(#[Positive] int $amount): int
{
    return $amount;
}

try {
    call('withdraw', ['amount' => -5]);
} catch (ValidationException $e) {
    echo json_encode($e->getErrors()), "\n"; // {"amount":["Must be a positive number"]}
}
```

They run on the value whatever its source: the `$params` entry named after the field, the next positional `$params` entry, the dependency, and each leftover entry of a variadic parameter. A `BaseModel` parameter hands its hydrated model to them, so a userland constraint can check the whole instance; the constraints of the model's own properties run while it hydrates. A parameter that receives no value runs none of them: its declared default applies, or `CallException` reports it.

An argument that makes a constraint unsatisfiable is a malformed declaration, reported the way `validate()` reports a malformed property: `InvalidBaseModelException` naming the callable and the parameter.

```php
function withdraw(#[Between(99, 18)] int $amount): int
{
    return $amount;
}

call('withdraw', ['amount' => 30]);
// InvalidBaseModelException: Attribute "Attributes\Strictify\Fields\Constraints\Between" on
//   parameter $amount of withdraw(): $min (99) must be less than or equal to $max (18).
```

A `#[\SensitiveParameter]` or `#[Sensitive]` parameter keeps its value out of the messages: `{value}` renders as `***`, like a `#[Sensitive]` property.

## Dependencies

Non-model parameters take a `$params` entry named after their field name, the next positional `$params` entry, a `$dependencies` entry named after their field name, then the next positional dependency — in that order:

- Internal functions (whose signatures cannot declare models) are only matched positionally: `call('str_repeat', [], ['x', 3])` returns `xxx`.
- A definition is injected as it is — an array, an object, a closure included. Mark the parameter `#[Depends]` to build it instead: the definition must then be a callable factory, and its result is the value. The result goes through the same type check as any other value: a loose call coerces it, and a factory returning the wrong type is a field error on that parameter. A marked point whose definition is not callable throws an [`InvalidDependencyException`](/exceptions/#invaliddependencyexception).
- Every marked point files the value it built under its field name for the run. `#[Depends(useCache: true)]` reads that file, so the point reuses the value an earlier point of the field produced instead of calling the factory again; without the flag a marked point ignores the file and builds a value of its own. The flag belongs to the point, so an `#[Alias]` lets a second consumer read what the first one built. A nested `call()`, from a hook or from a factory, shares the file of the run it was called from. [`Depends::cacheScope(per: 'request')`](#cache-scope) makes the file outlive the run instead, and `Depends::cacheClear()` drops it on demand.
- A model the call hydrates reads the properties its payload omits from the same source, and the payload always wins. A marked property builds its definition like a marked parameter does; an unmarked one is only served by a `ContainerInterface` implementation. Only a public instance property is part of the schema, so a marker on a static, protected or private property does nothing.
- A factory declares what it needs as its parameters. Each parameter name is a definition of the same `$dependencies`, and an `#[Alias]` names the definition when the id is not a valid parameter name (`#[Alias('db.read')]`). A factory parameter receives its definition as it is, except that one declaring a `BaseModel` class hydrates an array definition into that model, the way a `call()` parameter hydrates its payload; one marked `#[Depends]` is built instead. Every argument then passes the type check of its parameter, under the [`#[CallConfigs]`](/call-configs/) of the factory: strict, the default, requires the declared type, and loose coerces a scalar, so a mismatch reports under the definition id instead of reaching the engine. A parameter the dependencies hold no definition for keeps its declared default, a required one without a definition is an `InvalidBaseModelException`, a parameter taken by reference is rejected, and a variadic parameter receives nothing.
- A missing value for an optional parameter lets the engine apply the declared default, and the parameters after it are passed by name.
- A missing value for a required parameter is a field error, like any other failure of that parameter: `call(fn (int $id) => $id, [])` throws a `ValidationException` with `['id' => ['Field is required']]`. It uses the `required` catalogue key, so an `ErrorTranslator` translates it with the rest.
- Variadic targets receive the leftover positional `$params` entries, then the leftover positional dependencies.

The marker belongs to the point that consumes the dependency, never to the factory. On a function or method it is a compile error:

```php
<?php
use Attributes\Strictify\Depends;

function registerUser(string $name, #[Depends] int $id): string
{
    return "{$name}#{$id}";
}

// marked: call() invokes the definition and injects its result
call('registerUser', ['name' => 'Andre'], ['id' => fn (): int => 20]); // $id = 20

// unmarked: the closure itself is the value
call('subscribe', ['email' => 'a@b.c'], ['notifier' => fn (): int => 20]); // $notifier = the Closure
```

A factory builds its value from the other definitions, and `useCache: true` lets a second point reuse the build:

```php
<?php
use Attributes\Strictify\Container;
use Attributes\Strictify\Depends;

function ship(#[Depends(useCache: true)] array $rows, #[Depends] Repo $repo) {}

$container = new Container([
    'dsn' => 'pdo:sqlite::memory:',
    'db' => fn (string $dsn): PDO => new PDO($dsn),
    'rows' => fn (#[Depends] PDO $db): array => $db->query('SELECT id FROM users')->fetchAll(),
    'repo' => fn (#[Depends(useCache: true)] array $rows): Repo => new Repo($rows),
]);

call('ship', [], $container); // the query runs once, for both marked points
```

### Cache scope

`Depends::cacheScope(per: 'run')` — the default — drops the filed values each time a run starts. `per: 'request'` keeps them for the rest of the request, so a later run reuses what an earlier one built, a model property included. `Depends::cacheClear()` drops them at any point, and the request end drops them whatever the scope:

```php
<?php
// doctest: run
use Attributes\Strictify\Depends;
use function Attributes\Strictify\call;

$builds = 0;
$definitions = ['mailer' => function () use (&$builds): string { return 'mailer-' . ++$builds; }];
$ship = fn (#[Depends(useCache: true)] string $mailer): string => $mailer;

echo call($ship, [], $definitions), "\n"; // mailer-1, the run built it
echo call($ship, [], $definitions), "\n"; // mailer-2, the run starts clean

Depends::cacheScope(per: 'request');

echo call($ship, [], $definitions), "\n"; // mailer-3
echo call($ship, [], $definitions), "\n"; // mailer-3, the request kept it
```

A factory parameter declaring a model takes over the payload the same way a parameter of the target does, so the service is wired without a `validate()` call in between:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Container;
use Attributes\Strictify\Depends;
use function Attributes\Strictify\call;

class Post extends BaseModel
{
    public string $title;
}

function slug(#[Depends] string $name): string
{
    return $name;
}

$container = new Container([
    'post' => ['title' => 'Hello'],
    'name' => fn (Post $post): string => strtolower($post->title),
]);

echo call('slug', [], $container), "\n"; // hello
```

## Containers

Instead of an array, pass a `ContainerInterface` implementation. The built-in `Container` resolves definitions by field name; any class implementing `ContainerInterface` can resolve them its own way — from the type-hint, from a marker attribute, or from an external service. The container is only asked for the dependencies the call actually consumes, so a definition that builds a service runs only when a parameter needs it, and it receives the `ReflectionParameter` of the parameter it serves:

```php
<?php
use Attributes\Strictify\Container;
use function Attributes\Strictify\call;

$container = new Container([
    'logger' => (object) ['name' => 'app'],
]);

function ship(stdClass $logger): string
{
    return "shipping with {$logger->name}";
}

call('ship', [], $container);
```

A definition is handed over as it is: `Container::get()` does not invoke it. The `#[Depends]` marker of the parameter or property that consumes the definition is what asks for a build, so a subclass overriding `get()` still chooses the definition while the marker decides what happens to it. A definition the container does not hold throws `NotFoundException`, which `call()` catches to fall back to the declared default and then to its own `Field is required` error, so an absent service never changes the shape of a payload. Any other exception thrown by the container propagates as-is.

A `ReflectionParameter` exposes the parameter's own attributes through `getAttributes()`, which is what lets a container read a marker such as `#[Inject('db')]` and pick the definition from the declaration instead of the name:

```php
<?php
use Attributes\Strictify\Container;
use ReflectionParameter;
use ReflectionProperty;

// An #[Inject('db')] marker of your own, read from the parameter instead of
// the field name
$container = new class(['db' => $db]) extends Container {
    public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
    {
        foreach ($reflection->getAttributes(Inject::class) as $attribute) {
            $id = $attribute->newInstance()->id;
        }

        return parent::get($id, $reflection);
    }
};
```

The source of the call also answers for the properties of a model it hydrates, so a nested model or a service can hydrate without being part of the payload. A container is asked with the `ReflectionProperty` of the field, so a subclass reads the property's own markers; a definitions array is read under the field name, and only for a property marked `#[Depends]`. `#[Depends(useCache: true)]` files the value under the property's field name for the run. `validate()` on its own takes no source: the wiring belongs to the `call()` run.

### Type-hint-aware containers

`TypeHintContainer` extends `Container` and receives the same definitions. By default it resolves exactly like a `Container` — the definitions are looked up by id and the type hint is ignored. The difference is that `get()` also receives a **descriptor of the type arm currently being validated** as an optional third argument, so a subclass can let the arm change which value is returned:

```php
public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection, mixed $typeHint = null): mixed
```

The descriptor describes the arm being tried:

- A **builtin type** (`int`, `float`, `string`, `bool`, `array`, `object`, `null`) is its `Type` enum case — `Type::int`, `Type::string`, `Type::array`, `Type::null`, and so on.
- A **class, interface or enum** type is its full-namespace name string.
- An **intersection** type is an `Attributes\Strictify\Fields\Intersection` instance whose `->of` lists the member class names.

For a `TypeHintContainer`, `call()` tries a union arm by arm in validation order, handing each arm's descriptor to `get()`:

- A **simple type** (`int $name`) is a single call with `Type::int`.
- A **union type** (`int|string $name`) calls `get($id, $reflection, Type::int)` first, then `get($id, $reflection, Type::string)` when the first throws `NotFoundException`. The first arm served wins, and the value still passes the usual type-hint validation. Class arms come in declaration order, then the builtin arms in the engine's coercion order (int, float, string, bool, array, object, null).
- An **intersection type** (`Countable&IteratorAggregate $name`) is a single call — one call for all of its type-hints, since the value must satisfy every member — carrying an `Attributes\Strictify\Fields\Intersection` instance whose `->of` lists the member class names.

The built-in `Container` and every other `ContainerInterface` implementation keep the plain calling convention: one call per lookup, no type context, no arm iteration.

```php
<?php
use Attributes\Strictify\Type;
use Attributes\Strictify\TypeHintContainer;
use Attributes\Strictify\Exceptions\NotFoundException;
use ReflectionParameter;
use ReflectionProperty;
use function Attributes\Strictify\call;

// Same definitions as a Container; the subclass decides how the arm is used
$container = new class(['value' => 'default']) extends TypeHintContainer {
    public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection, mixed $typeHint = null): mixed
    {
        return match ($typeHint) {
            Type::int => 42,
            Type::string => 'hello',
            default => parent::get($id, $reflection, $typeHint),
        };
    }
};

call(fn (int $value): int => $value, [], $container);          // 42, one call with Type::int
call(fn (int|string $v): int|string => $v, [], $container);    // 42, the Type::int arm is served first
```

A subclass that cannot serve an arm throws `NotFoundException`, and the run tries the next arm:

Passing anything other than an `array` or a `ContainerInterface` implementation (an integer, a plain object, a string) throws a `TypeError`.

## Sensitive parameters

When the target's parameter is marked `#[\SensitiveParameter]` or `#[Sensitive]`, `call()` keeps it out of the errors it raises itself: a missing required dependency is a `CallException` reported positionally (`No value provided for parameter 2 of login().`) instead of naming the parameter, and so is a type-hint class that does not exist. A field name would disclose the parameter, so it keeps its own exception.

Stack-trace redaction is the engine's job, and only `#[\SensitiveParameter]` reaches it: the engine replaces the argument with a `\SensitiveParameterValue` object in `getTrace()`/`getTraceAsString()` of any exception the callable throws, while the callable still receives the real value. `#[Sensitive]` covers the messages `call()` and the constraints render, nothing else. The [calling functions guide](/guides/calling-functions/) shows the resulting trace frame.

## Return value

`call()` returns the callable's return value, unchanged.

## See also

- [Calling functions guide](/guides/calling-functions/)
- [validate() reference](/validate/)
- [Sensitive data](/guides/sensitive-data/)
