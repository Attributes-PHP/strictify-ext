---
title: "Exceptions"
description: "Reference for the exceptions Strictify throws: ValidationException and its getErrors() structure, InvalidBaseModelException, InvalidDependencyException, MaxDepthException, CallException, NoValueFoundException, NotFoundException, and the ValueError/TypeError cases left to the engine."
---

# Exceptions

## At a glance

| Exception | Extends | Raised when |
| --------- | ------- | ----------- |
| `ValidationException` | `\Exception` | a field fails validation: missing key, wrong type, failing constraint, `Sequence`/`Dict` shape errors, unknown keys under `extra: 'forbid'`, a `call()` parameter left without a value. Carries `getErrors()` |
| `InvalidBaseModelException` | `\Error` | the model declaration is malformed — a rejected attribute argument, an attribute on a property type it can never check, a duplicate input key, an empty `#[Alias]`, an invalid `#[ModelConfigs]`/`#[CallConfigs]` option, or a `#[Depends]` factory parameter the dependencies cannot fill. Enumerated below |
| `MaxDepthException` | `\Error` | the payload nests models deeper than the limit (512 by default, or `$maxDepth`), or `#[Depends]` factories resolve each other deeper than it |
| `CallException` | `\ArgumentCountError` | `call()` cannot name the parameter that has no value because it is a `#[\SensitiveParameter]` (`No value provided for parameter 2 of f().`) |
| `NoValueFoundException` | `NotFoundException` | a [Container](/call/#containers) or dependency provider cannot supply a value. Strictify catches it and applies the declared default or required-value rule |
| `NotFoundException` | `\Exception` | the parent of `NoValueFoundException`, retained so existing catches continue to work |
| `StrictifyThrowable` | `\Throwable` | an interface, not a class: the seven exception classes implement it, so one catch covers every extension error |
| `InvalidDependencyException` | `\Error` | a point marked `#[Depends]` holds a definition that cannot build a value — the marker asks for a callable factory, and the definition is not one |
| `ValueError` | `\ValueError` | a call argument is unusable (`$maxDepth` below 1), or a constraint constructor called directly in userland rejects an argument as a value |
| `TypeError` | `\TypeError` | a value or callback PHP refuses by type — a `$dependencies` that is neither `array` nor `Container`, a non-callable translator or one returning something other than `?string`, a non-string `#[ErrorMessage]`, or an attribute object built in userland with a wrong argument type. Detailed below |
| `Error` | `\Error` | an unknown argument to `#[ModelConfigs]`/`#[CallConfigs]`, or an `Error` thrown inside the callable or a dependency container, which propagates as-is. Neither is a `StrictifyThrowable`, so `catch (StrictifyThrowable $e)` misses them |

`catch (StrictifyThrowable $e)` covers every error the extension raises on purpose; `ValueError`, `TypeError` and `Error` stay outside it.

The classes split like PHP's own: a failed validation extends `\Exception` (a data error, like `JsonException`), while a malformed model, an exceeded nesting limit and a parameter whose name cannot be reported extend the `\Error` family (programming errors, like `TypeError`). `catch (\Exception $e)` therefore no longer swallows a malformed model.

## ValidationException

`Attributes\Strictify\Exceptions\ValidationException` is thrown by [validate()](/validate/) and [call()](/call/) when any field fails validation. Call `getErrors()` for the error list:

```php
<?php
use Attributes\Strictify\Exceptions\ValidationException;
use function Attributes\Strictify\validate;

try {
    validate($rawData, new User());
} catch (ValidationException $e) {
    $e->getErrors();
    // [
    //     'name' => ['Field is required'],
    //     'address.street' => ['Must be string'],
    // ]
}
```

`getErrors()` returns an array keyed by field path, each value holding one or more messages. Nested structures report dot-notation paths, including array element keys:

```php
<?php
// ['users.0.email' => ['Must be string'], 'scores.5' => ['Must be integer']]
```

Field paths use the resolved field names — the [alias](/guides/aliases/) when one is declared.

## InvalidBaseModelException

`Attributes\Strictify\Exceptions\InvalidBaseModelException` extends `\Error` and is thrown when a model declares an attribute on an invalid property type, or when two properties claim the same input key — a malformed model definition, not a data error:

- `Union` declared directly on an `array` property, or receiving an array value on `mixed`/untyped (use `Sequence(of: new Union(...))` / `Dict(of: ...)` instead),
- `Union` declared directly on a union-typed property whose arms do not repeat the hint's type-hints exactly,
- `Sequence`/`Dict`/`Intersection` declared on a property that is not array-like (not `array`, a union containing `array`, `mixed` or untyped),
- an empty `#[Alias('')]` on a property,
- two properties resolving to the same input key — `#[Alias('id')]` on `$a` and `$b`, or `aliasGenerator: 'snake'` mapping `$aB` and `$a_b` to `a_b`. The message names both properties and the key,
- a `#[ModelConfigs]` or `#[CallConfigs]` option that cannot be used — an unknown `aliasGenerator` or `extra` value (the message lists the valid ones), a non-boolean for a `bool` option (`strict: 1`, `strToLower: 'yes'`), a non-string for a `?string` option, or a string longer than the accepted length. Attribute arguments bypass the engine's parameter checks, so these are model-definition errors rather than argument errors,
- an attribute argument with the wrong type — `#[Min('fifteen')]`, `#[Union(1.5)]`, `#[Alias(123)]`,
- an array type-hint spec that cannot be built — an unresolvable class-name arm in `Union`/`Intersection`/`Dict`, an unsupported `Type` value, a `Dict` key type outside the permitted ones, empty `Sequence`/`Dict` arguments, a `Sequence(sorted:)` value outside `'asc'`/`'desc'`/`null`,
- a constraint argument that makes the constraint unsatisfiable or a no-op — an inverted or `NAN` bound, a negative `Size` bound, an empty `In`/`StartsWith`/`EndsWith` list, an empty prefix or suffix, an empty `Email`/`Url` restriction, an invalid `DateTime` timezone, an `Ip` `version` outside `'v4'`/`'v6'`, and a `Regex` pattern that does not compile (see [malformed constraint arguments](/constraints/#malformed-constraint-arguments)),
- a constraint declared on a property whose type hint can never hold a value it checks — `#[Uuid]` on `int`, `#[Max(10)]` on `string`, `#[In(1, 2)]` on `float`, `#[PrimeNumber]` on `float` (see [constraint and type-hint compatibility](/constraints/#constraint-and-type-hint-compatibility)).

The same constraint constructors called directly from userland keep the engine's `TypeError`/`ValueError`: `new Size('x')` and `new Union('NoSuchClass')` are not model declarations.

```php
<?php
class User extends BaseModel
{
    #[Alias('')]
    public string $name;
}

validate(['name' => 'John'], new User());
// InvalidBaseModelException: The #[Alias] name of User::$name must not be empty.
```

## ValueError

Attribute arguments declared on a model raise `InvalidBaseModelException`; a `ValueError` is left for the calls that are not model declarations:

- a `$maxDepth` argument below 1,
- constructing a constraint object directly in userland with an argument the constructor rejects as a value — `new Union('NoSuchClass')`, `new DateTime(timezone: 'Nope/Nope')`.

The same constraint arguments in a declaration (`#[Union('NoSuchClass')]`, `#[DateTime(timezone: 'Nope/Nope')]`) raise `InvalidBaseModelException` instead.

## TypeError

A `TypeError` covers the wrong-type and wrong-return cases PHP reports that way:

- a non-callable `ErrorTranslator::set()` argument — `must be a valid callback, function "nope" not found or invalid function name`,
- an `ErrorTranslator` callable that returns something other than `?string`,
- a non-string `#[ErrorMessage]` argument (`#[ErrorMessage(min: 5)]`), reported when the template is first resolved during validation instead of when the model is compiled,
- `call()` receiving a `$dependencies` value that is neither `array` nor `Container`,
- constructing an attribute object in userland with a wrong argument type — `new Size('x')`.

The `ErrorTranslator` return and the non-string `#[ErrorMessage]` value surface during a run rather than while the model is compiled, so they are not rewritten into `InvalidBaseModelException`.

## NoValueFoundException

`Attributes\Strictify\Exceptions\NoValueFoundException` extends `NotFoundException` and signals that a container lookup or dependency provider cannot supply a value. `Container::get()` throws it for a missing id. A `Fields\Dependency` implementation can throw it from `resolve()` when it has no value to provide.

Strictify catches this exception and applies the declared default. When no default exists, the usual required-field or missing-argument error applies. Other exceptions propagate unchanged. The `NotFoundException` parent remains available so existing catches continue to work.

## InvalidDependencyException

`Attributes\Strictify\Exceptions\InvalidDependencyException` extends `\Error` and is thrown when a point marked `#[Depends]` resolves a definition that cannot build a value. The marker asks for a callable factory, so a definition holding a plain value is a wiring mistake rather than a data error:

```php
<?php
function ship(#[Depends] PDO $db) {}

call('ship', [], ['db' => 'pdo:sqlite::memory:']);
// InvalidDependencyException: The #[Depends] parameter needs a callable factory for "db", string given.
```

The message names the marker's kind — `parameter`, `property` or `factory parameter` — and the field it resolved. `validate()` never throws it: a marked property it cannot build is a `Field is required` error instead.

## MaxDepthException

`Attributes\Strictify\Exceptions\MaxDepthException` extends `\Error` and is thrown when the payload nests models deeper than the limit:

```php
<?php
validate($deepPayload, new Node(), maxDepth: 10);
// MaxDepthException: Maximum validation nesting depth of 10 exceeded:
//   the payload nests models or arrays too deeply.
```

The default limit is 512; [`validate()`](/validate/) and [`call()`](/call/) take a `$maxDepth` argument to override it per run, and the message reports the limit that fired. Depth is counted per run and unwound on the way out, including when the deep run fails with a `ValidationException`, so a caught failure does not affect the next call. Only nesting counts — siblings do not — so a long list is fine while a deep chain is not. The limit turns an otherwise unbounded recursion (a self-referencing model fed a deep payload) into a catchable error instead of a stack overflow.

[`#[Depends]`](/call/#dependencies) factories are counted in the same budget: a factory's parameters are definitions, and a definition that builds another factory nests one level deeper. A definition chain that refers back to itself therefore stops at the limit with `Maximum dependency nesting depth of <limit> exceeded` instead of exhausting the stack.

## CallException

`Attributes\Strictify\Exceptions\CallException` extends `\ArgumentCountError` and is thrown by [`call()`](/call/) for a required parameter that has no value and whose name cannot appear in the error — a `#[\SensitiveParameter]`:

```php
<?php
call(login(...), ['user' => 'andre']);
// CallException: No value provided for parameter 2 of login().
```

Every other missing parameter of a call is a field error: `ValidationException` with the parameter under its field name, `['email' => ['Field is required']]`. Optional parameters never reach either exception, since the engine applies their declared defaults. Except for `NoValueFoundException`, exceptions thrown inside the callable or inside a dependency container propagate as-is — they are not wrapped.

## StrictifyThrowable

`Attributes\Strictify\Exceptions\StrictifyThrowable` is an interface extending `\Throwable`, implemented by all seven classes, so `catch (StrictifyThrowable $e)` handles every error the extension raises on purpose. It has no methods of its own; the `Extends` column above lists each parent class.

## See also

- [Error messages guide](/guides/error-messages/) — `ErrorMessage`, translators and the default error catalog
- [validate() reference](/validate/)
