---
title: "FAQ"
description: "Frequently asked questions about Strictify: library vs extension, strict vs loose mode, extra keys, error paths, constraints and type hints, property hooks, performance and caching."
---

# FAQ

## Which package should I use: the library or the extension?

They expose the same `Attributes\Strictify` API and behave identically, so the choice is about your environment. [`attributes-php/strictify`](https://github.com/Attributes-PHP/strictify) is the pure-PHP library (`composer require attributes-php/strictify`) — the widest-compatibility option, it runs anywhere Composer runs, including hosts where PHP extensions cannot be installed. [`attributes-php/strictify-ext`](https://github.com/Attributes-PHP/strictify-ext) is the C extension (`pie install attributes-php/strictify-ext`) — for those who control the host and can install a PHP extension; it is on average ~12x faster, up to ~96x on nested payloads (see [Benchmarks](/benchmarks/)). Your model code does not change between them.

## Why is my constraint reported as a malformed model?

The property's type hint can never hold a value the constraint checks, so the rule would fail every input: `#[Uuid]` needs a `string`, `#[Max(10)]` needs `int` or `float`, `#[Size]`/`#[Contains]`/`#[ContainsAny]` need `string` or `array`, `#[DateTime]` needs `string`, `array` or `object`, and `#[In(1, 2)]` needs the types of the values it declares — `1` never matches a `float`, because the comparison is strict. A union is enough (`string|int`), and `mixed`, untyped properties and userland constraints are never rejected. See [Constraint and type-hint compatibility](/constraints/#constraint-and-type-hint-compatibility).

## Why is my numeric string rejected?

Validation is **strict by default**: a value must already have the declared type, so `validate(['age' => '30'], ...)` on an `int $age` property fails with `Must be integer`. Declare `#[ModelConfigs(strict: false)]` on the model to enable loose-mode coercion. See [Strict and loose mode](/guides/validating-payloads/#strict-and-loose-mode).

## I get "Extra inputs are not permitted" — what does that mean?

Your input contains a key that resolves to no property of the model. Control this with the `extra` option of [`#[ModelConfigs]`](/model-configs/#extra): `'ignore'` (default) silently drops unknown keys, `'allow'` stores them as dynamic properties, `'forbid'` reports them as errors.

## Why do error keys look like `address.street` or `users.0.email`?

`ValidationException::getErrors()` keys errors by dot-notation field path, so nested models and array elements report exactly where the failure happened. Paths use the resolved field name — the [alias](/guides/aliases/) when one is declared.

## Why does my `snake_case` payload not match my `camelCase` properties?

Use `#[ModelConfigs(aliasGenerator: 'snake')]` on the model, or `#[Alias('...')]` on individual properties. See [Aliases and aliasGenerator](/guides/aliases/).

## Does toDict() output work as input to validate() again?

Yes, with `useAlias: true`: `toDict()` is keyed by raw property names by default, and by the resolved alias names with `useAlias: true`, which is what `validate()` expects. See [Serializing models](/guides/serializing-models/).

## Do property hooks work?

Yes — on PHP 8.4+, hooked (including virtual) properties run their `get` hook when hydrated by `validate()` and when read by `toDict()`. On older versions, plain properties are used.

## Is validation slow on the second call?

No. The model class is compiled once per request (field names, constraints, type arms are resolved and cached), so steady-state validation is a flat iteration over the property slots.

## Can I use Strictify without Composer/PIE?

The library is a plain Composer package (`composer require attributes-php/strictify`); without Composer, clone the repository and wire up its PSR-4 autoloader manually. The extension is distributed through PIE (`pie install attributes-php/strictify-ext`); to build it from source: `phpize && ./configure --enable-attributes-strictify && make`, then load `modules/attributes_strictify.so`. See [DEVELOPMENT.md](https://github.com/Attributes-PHP/strictify-ext/blob/main/DEVELOPMENT.md).

## Why is my closure dependency injected instead of being called?

Only a closure tagged `#[Depends]` is a factory that `call()` invokes; any other closure is injected as the value itself. Add the marker to the closure, or to the function or method it is built from. The [call() reference](/call/) shows both outcomes.

## Where do I report bugs or request features?

Open an issue on the GitHub repository of the flavor you use: [attributes-php/strictify](https://github.com/Attributes-PHP/strictify/issues) (library) or [attributes-php/strictify-ext](https://github.com/Attributes-PHP/strictify-ext/issues) (extension).
