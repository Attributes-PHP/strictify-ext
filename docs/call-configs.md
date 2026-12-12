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

A callable is strict by default, so the same call without the attribute reports `Must be integer` under `amount`. The attribute applies to the callable it is declared on: a method does not inherit the [`ModelConfigs`](/model-configs/) of its class, since that one configures the class as a model, so declare `#[CallConfigs]` on the method itself.

## Options

| Option | Type | Default | Description |
| ------ | ---- | ------- | ----------- |
| `aliasGenerator` | `?string` | `null` | `'pascal'` \| `'camel'` \| `'snake'` \| `'kebab'` — derives the expected input keys from parameter names, see [Aliases](/guides/aliases/) |
| `strict` | `bool` | `true` | `false` enables loose-mode coercion, see [Strict and loose mode](/guides/validating-payloads/#strict-and-loose-mode) |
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
use function Attributes\Strictify\call;

#[CallConfigs(aliasGenerator: 'snake')]
function greet(string $firstName): string
{
    return "Hello {$firstName}";
}

echo call('greet', ['first_name' => 'Andre']), "\n"; // Hello Andre
```

A payload keyed the PHP way then resolves to no entry, and the parameter reports `Field is required` under its generated name:

```php
<?php
use Attributes\Strictify\CallConfigs;
use function Attributes\Strictify\call;

#[CallConfigs(aliasGenerator: 'snake')]
function greet(string $firstName): string
{
    return "Hello {$firstName}";
}

call('greet', ['firstName' => 'Andre']);
// ValidationException: ['first_name' => ['Field is required']]
```

## strict

`strict: false` enables loose mode: a scalar value is coerced to the declared type instead of rejected. See [Strict and loose mode](/guides/validating-payloads/#strict-and-loose-mode) for the coercion rules.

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
