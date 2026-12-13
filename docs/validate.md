---
title: "validate()"
description: "Reference for the Attributes\\Strictify\\validate() function: signature, parameters, return value, exceptions, and a map of the validation rules."
---

# validate()

Validates a raw data array against the type hints and attributes of a `BaseModel` instance, and returns the hydrated model.

```php
<?php
namespace Attributes\\Strictify;

function validate(array $rawData, BaseModel $model, int $maxDepth = 512, ?Container $dependencies = null): BaseModel
```

```php
<?php
use function Attributes\\Strictify\\validate;

$user = validate($rawData, new User());
```

New to Strictify? Start with the [Quickstart](/quickstart/), then the [guides](/guides/validating-payloads/).

## Parameters

| Parameter | Type | Description |
| --------- | ---- | ----------- |
| `$rawData` | `array` | The input data, keyed by property name (or by [alias](/guides/aliases/)). Missing keys fail validation unless the property is nullable or declares a default value. |
| `$model` | `BaseModel` | The model instance to hydrate. Its public property type hints and attribute declarations define the validation schema. |
| `$maxDepth` | `int` | Nesting limit for this run: how many models deep the payload may nest before a `MaxDepthException` is thrown. Defaults to 512; the value must be greater than 0. The limit only applies to this call — a nested `validate()` from a hook starts from the default again. |
| `$dependencies` | `?Container` | A container consulted for a property the payload leaves empty, so a nested model or a service can hydrate without being part of the payload. Defaults to `null`. The container applies to this run only, nested models included, and a nested `validate()` from a hook starts without one. |

## Return value

Returns the passed `$model` instance with every property populated from `$rawData`. Values are written with the type declared on the property:

- Scalars are coerced to the declared type in [loose mode](/guides/validating-payloads/#strict-and-loose-mode).
- `DateTimeInterface`-typed properties hydrate from date strings such as `1994-01-01T09:00:00+00:00`.
- Properties typed with a `BaseModel` class hydrate recursively from nested arrays.
- Enum-typed properties accept cases of that enum and coerce backing values (backed enums) or case names (pure enums) to the matching case in both modes — see [Enums](/guides/validating-payloads/#enums).
- Union-typed properties keep the raw value's type when it already matches one of the arms; otherwise the engine coerces them in its fixed order (`int` → `float` → `string` → `bool`), never in declaration order — see [Strict and loose mode](/guides/validating-payloads/#strict-and-loose-mode).

## Coercion in loose mode

Loose mode (`#[ModelConfigs(strict: false)]`) coerces a scalar to the declared type. An exact type match always wins first, whatever the declaration order. A PHP type hint carries no arm order, so the arms it falls back to are tried in the fixed order `int` → `float` → `string` → `bool`:

- `int|bool` and `bool|int` both read `'1'` as `int(1)`; only a value no earlier arm can take falls through, so `'true'` becomes `bool(true)`. Error messages list the arms in that same order.
- An `int|float` union is the exception: a numeric string keeps its natural type — `'1'` becomes `int(1)`, `'1.5'` becomes `float(1.5)`.
- A boolean or a null coerced to a string becomes the word it names, or the empty string: `true` → `'true'`, `false` → `'false'`, `null` → `''`. A nullable hint keeps its null as it is.
- An arm that also accepts an integer or a float prefers the number for a boolean, so `int|string` reads `true` as `int(1)`; a null has no numeric form and takes the string arm.
- A `bool` arm reads `1`, `0`, `1.0`, `0.0`, `'1'`, `'0'`, `'yes'`, `'no'`, `'on'`, `'off'`, `'true'`, `'false'` and the one-letter forms `'y'`, `'n'`, `'t'`, `'f'`, in either case. Any other value fails.

The same holds for string elements of `Sequence`, `Dict` and `Union` specs. A `#[Union(...)]` attribute coerces in its declaration order instead, and a bitmask passed to `of:` or `key:` falls back to the fixed order — see [Nested models and arrays](/guides/nested-models/#union-on-non-array-properties).

## Exceptions

| Exception | Thrown when |
| --------- | ----------- |
| `Attributes\Strictify\Exceptions\ValidationException` | Any field fails validation. Call `getErrors()` for the error list — see [Exceptions](/exceptions/). |
| `Attributes\Strictify\Exceptions\InvalidBaseModelException` | The model declaration is malformed, for example an attribute argument with the wrong type (`#[Min('fifteen')]`), an unresolvable class arm, a `#[ModelConfigs]` option with an unknown value or the wrong type, or a constraint declared on a type hint it can never check (`#[Uuid]` on `int`). |
| `Attributes\Strictify\Exceptions\MaxDepthException` | The payload nests models deeper than `$maxDepth` (512 by default). |
| `ValueError` | A call argument is unusable: `$maxDepth` below 1, or a translator returning something other than `?string`. |

## Validation rules at a glance

| Rule | Behavior | Guide |
| ---- | -------- | ----- |
| Required fields | Every property without a default value is required (typed or nullable); defaulted properties are optional | [Validating payloads](/guides/validating-payloads/#required-fields) |
| Union arm count | `#[Union(...)]` declares at least two types; a bitmask arm counts one per bit, so `T_BOOL \| T_INT` is valid and a lone `T_INT` throws `InvalidBaseModelException` | [Nested models and arrays](/guides/nested-models/#union-on-non-array-properties) |
| Intersection arm count | `#[Intersection(...)]` declares at least two classes or interfaces, as a property attribute or nested in `Sequence`/`Dict`; a single one throws `InvalidBaseModelException` | [Nested models and arrays](/guides/nested-models/#typed-arrays-sequence-union-intersection-dict) |
| Union on union hints | `#[Union(...)]` on a union-typed property must repeat the hint's type-hints exactly, else `InvalidBaseModelException` | [Nested models and arrays](/guides/nested-models/#union-on-non-array-properties) |
| Strict vs loose mode | Strict by default; `#[ModelConfigs(strict: false)]` enables scalar coercion | [Validating payloads](/guides/validating-payloads/#strict-and-loose-mode) |
| Aliases | `#[Alias]` maps one input key; `aliasGenerator` transforms all keys; resolved names appear in error paths | [Aliases](/guides/aliases/) |
| Nested models & arrays | `BaseModel` properties hydrate recursively; `Sequence`/`Union`/`Intersection`/`Dict` shape arrays | [Nested models and arrays](/guides/nested-models/) |
| Enums | Enum-typed properties accept cases of the enum and coerce a scalar (backing value, or case name for pure enums) to the matching case in both strict and loose mode; the error lists the allowed cases | [Validating payloads](/guides/validating-payloads/#enums) |
| Constraints | Value-level rules via constraint attributes, running after the type check | [Constraints](/constraints/) |
| Constraint and type hints | A built-in constraint is declared only on a type hint it can check (`#[Uuid]` takes `string`, `#[Max]` takes `int`/`float`, `#[In(1, 2)]` takes `int`); a pair with no overlap throws `InvalidBaseModelException` | [Constraint and type-hint compatibility](/constraints/#constraint-and-type-hint-compatibility) |
| Error messages | `Must be <type>` defaults; per-property `ErrorMessage`; translatable via `ErrorTranslator::set()` | [Error messages](/guides/error-messages/) |
| Sensitive fields | `#[Sensitive]` keeps values out of `toDict()`, error messages and debug output | [Sensitive data](/guides/sensitive-data/) |
| Model configuration | `#[ModelConfigs(...)]` options: `aliasGenerator`, `strict`, `stopAtFirstError`, `extra`, `strToLower`/`strToUpper`/`stripWhitespace`. Resolved per model class — inherited from parent classes only, never from an enclosing model | [ModelConfigs](/model-configs/) |
| Hooks | `beforeValidation()` / `afterValidation()` around the validation run | [Validating payloads](/guides/validating-payloads/#hooks) |

## Serializing back to an array

See [toDict()](/toDict/) and the [serializing guide](/guides/serializing-models/).

## See also

- [call()](/call/) — invoke a callable with hydrated model parameters
- [Exceptions and error catalog](/exceptions/)
- [API reference](/api/)
