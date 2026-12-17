---
title: "CallConfigs"
description: "Reference for the #[CallConfigs] attribute on a function, a method or a closure: every option, its default, and what call() does with it."
---

# CallConfigs

Declare `#[CallConfigs(...)]` on a function, a method or a closure to change how [call()](/call/) checks the parameters of that callable:

```php
<?php
// doctest: run
use Attributes\Strictify\CallConfigs;
use function Attributes\Strictify\call;

#[CallConfigs(strict: false)]
function withdraw(int $amount): int
{
    return $amount;
}

echo call('withdraw', ['amount' => '100']), "\n"; // 100
```

A callable that declares nothing takes its mode from the `strict_types` of the file that calls `call()`. The doctest files omit it, so a bare call coerces; `call($withdraw, ['amount' => '100'], strict: true)` reports `Must be integer` under `amount`. The attribute applies to the callable it is declared on: a method does not inherit the [`ModelConfigs`](/model-configs/) of its class, since that one configures the class as a model, so declare `#[CallConfigs]` on the method itself.

## Options

| Option | Type | Default | Description |
| ------ | ---- | ------- | ----------- |
| `aliasGenerator` | `?string` | `null` | `'pascal'` \| `'camel'` \| `'snake'` \| `'kebab'` — derives the expected input keys from parameter names, see [Aliases](/guides/aliases/) |
| `strict` | `?bool` | `null` | `false` enables loose-mode coercion, `true` requires the declared type; `null` leaves the mode to [`call()`'s `$strict`](/call/#parameters), then to `strict_types`. See [Strict and loose mode](/guides/validating-payloads/#strict-and-loose-mode) |
| `strToLower` | `bool` | `false` | lowercase string values before validation |
| `strToUpper` | `bool` | `false` | uppercase string values before validation (wins over `strToLower`) |
| `stripWhitespace` | `bool` | `false` | trim string values before validation |

Like [`ModelConfigs`](/model-configs/), every option is read from the attribute arguments and checked against its type: a `bool` option only accepts `true`/`false`, `aliasGenerator` only a known generator or `null`. A wrong value throws an `InvalidBaseModelException` for the declaration, and a `ValueError` from the public constructor.

The two options that describe a model payload as a whole — `extra` and `stopAtFirstError` — are not part of `CallConfigs`: a parameter has no unknown keys to police and no error list to batch. Declaring one reports `Unknown named parameter $extra`.

Only scalars are checked: an array, an object or a resource is left to the engine and to the model hydration, and a model parameter keeps its own `#[ModelConfigs]`.

## aliasGenerator

Transforms parameter names into the keys `call()` expects, so a payload can use a different naming convention than the PHP parameters. An explicit `#[Alias]` on a parameter always wins over the generator, and the resolved name is also the key its errors report under:

```php
<?php
// doctest: run
use Attributes\Strictify\CallConfigs;
use Attributes\Strictify\Exceptions\ValidationException;
use function Attributes\Strictify\call;

#[CallConfigs(aliasGenerator: 'snake')]
function greet(string $firstName): string
{
    return "Hello {$firstName}";
}

echo call('greet', ['first_name' => 'Andre']), "\n"; // Hello Andre

try {
    call('greet', ['firstName' => 'Andre']); // the PHP spelling resolves to no entry
} catch (ValidationException $e) {
    echo json_encode($e->getErrors()), "\n"; // {"first_name":["Field is required"]}
}
```

## strict

`strict: false` enables loose mode: a scalar value is coerced to the declared type instead of rejected. See [Strict and loose mode](/guides/validating-payloads/#strict-and-loose-mode) for the coercion rules.

Declared on the callable, it wins over the [`$strict` argument of `call()`](/call/#parameters). Left `null`, the default, it declares nothing, and the mode comes from `call()`'s argument, then from the run that called this one, then from the `strict_types` of the file that calls `call()`:

```php
<?php
// doctest: run
use Attributes\Strictify\CallConfigs;
use function Attributes\Strictify\call;

// the attribute decides, whatever the call asks for
echo call(#[CallConfigs(strict: false)] fn (int $amount): int => $amount, ['amount' => '100'], strict: true), "\n"; // 100

// null leaves it to the call
echo call(#[CallConfigs(strict: null)] fn (int $amount): int => $amount, ['amount' => '100'], strict: false), "\n"; // 100
```

`isStrict()` always returns a `bool`: an option left at `null` reports the mode in force, resolved from the `$strict` argument of the run and the `strict_types` of the calling file. The mode an attribute resolves to still reaches a [config-aware constraint](/constraints/) of a parameter, through `CallConfigs::isStrict()`.

## String normalizations

`strToLower`, `strToUpper` and `stripWhitespace` normalize a string parameter in that order, before the type check, the constraints and the callable see it:

```php
<?php
// doctest: run
use Attributes\Strictify\CallConfigs;
use function Attributes\Strictify\call;

echo call(#[CallConfigs(stripWhitespace: true, strToLower: true)] fn (string $name): string => $name, [
    'name' => '  ANDRE  ',
]), "\n"; // andre
```

A value of any other type, and a string bound for a hint that does not accept one, is left untouched.
