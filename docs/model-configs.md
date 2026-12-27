---
title: "ModelConfigs"
description: "Reference for the #[ModelConfigs] attribute on a model class: every option, its default, inheritance rules and the resolved-config getters."
---

# ModelConfigs

Declare `#[ModelConfigs(...)]` on the model class to change how `validate()` resolves and checks input. A callable takes its own attribute, [CallConfigs](/call-configs/). Every option is optional:

```php
<?php
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\ModelConfigs;

#[ModelConfigs(strict: false)]
class ParentModel extends BaseModel
{
    public int $age;
}

class ChildModel extends ParentModel {} // inherits strict: false

#[ModelConfigs(strToLower: true)] // its own attribute wins: strict falls back to null
class OtherChildModel extends ParentModel {}
```

!!! note "Inheritance"
    A child class inherits the closest ancestor's `#[ModelConfigs]` as a whole. Declaring its own replaces that declaration entirely, and the options it omits fall back to the defaults in the table below, not to the parent's values. Inheritance follows the class hierarchy only: a nested model (a `BaseModel` used as a property of another model) never inherits the enclosing model's configs, so `aliasGenerator`, `strict`, `extra`, the string normalizations and `stopAtFirstError` apply per model class.

## Options

| Option | Type | Default | Description |
| ------ | ---- | ------- | ----------- |
| `aliasGenerator` | `?string` | `null` | `'pascal'` \| `'camel'` \| `'snake'` \| `'kebab'` — derives the expected input keys from property names, see [Aliases](/guides/aliases/) |
| `strict` | `?bool` | `null` | `true` rejects loose scalars, `false` coerces them, `null` follows the file's `strict_types`, see [strict](#strict) |
| `stopAtFirstError` | `bool` | `false` | `true` aborts the validation run at the first error |
| `extra` | `?string` | `null` | `null` resolves to `'allow'` when the class is marked `#[\AllowDynamicProperties]`, `'ignore'` otherwise; `'ignore'` \| `'forbid'` \| `'allow'` — what to do with unknown input keys |
| `strToLower` | `bool` | `false` | lowercase string values before validation |
| `strToUpper` | `bool` | `false` | uppercase string values before validation (wins over `strToLower`) |
| `stripWhitespace` | `bool` | `false` | trim string values before validation |

Error message translation is not a `ModelConfigs` option: it is a static callable on the dedicated `ErrorTranslator` class, set with `ErrorTranslator::set()` and read back with `ErrorTranslator::get()` (null until set) — see [Error messages](/guides/error-messages/).

Option values are read from the attribute arguments and checked against the types above: a `bool` option only accepts `true`/`false`, a `?string` option only a string (at most 127 characters) or `null`. A wrong type throws an `InvalidBaseModelException` instead of being cast, so `#[ModelConfigs(strict: 1)]` or `#[ModelConfigs(strToLower: 'yes')]` never silently flips a flag:

```php
<?php
#[ModelConfigs(strict: 1)]
class User extends BaseModel {}

validate([], new User());
// InvalidBaseModelException: Attributes\Strictify\ModelConfigs::__construct():
//   Argument #6 ($strict) must be of type bool, int given
```

An unknown value for an enumerated option (`aliasGenerator`, `extra`) throws an `InvalidBaseModelException` listing the valid options (e.g. `aliasGenerator` accepts `pascal, camel, snake, kebab`).

## aliasGenerator

Transforms property names into the keys `validate()` expects, so payloads can use a different naming convention than the PHP properties. An explicit `#[Alias]` on a property always wins over the generator. Resolved names are also used in error paths and by `toDict(useAlias: true)`:

```php
<?php
use Attributes\Strictify\ModelConfigs;

#[ModelConfigs(aliasGenerator: 'snake')]
class User extends BaseModel
{
    public string $firstName;
    public int $user2Id;
}

validate(['first_name' => 'John', 'user2_id' => 123], new User()); // ok
validate(['firstName' => 'John'], new User());
// ValidationException: ['first_name' => ['Field is required']]
```

## strict

`strict: true` rejects a scalar that does not match the declared type, `strict: false` coerces it. See [Strict and loose mode](/guides/validating-payloads/#strict-and-loose-mode) for the coercion rules.

The default is `null`: the model then follows the run it is validated in, and `isStrict()` reports that mode as a `bool` rather than the declared `null`. Three levels decide, the first one set wins:

1. `#[ModelConfigs(strict:)]` of the model class.
2. The `$strict` argument of the [`call()`](/call/) that hydrates the model, when it is a parameter of that call.
3. The `strict_types` of the file that calls `validate()`, or the `call()` that hydrates the model — a `call()` nested in another run does not inherit its mode.

```php
<?php
declare(strict_types=1);

use Attributes\Strictify\ModelConfigs;

class User extends BaseModel
{
    public int $age;
}

#[ModelConfigs(strict: false)]
class LooseUser extends BaseModel
{
    public int $age;
}

validate(['age' => '30'], new User());
// ValidationException: ['age' => ['Must be integer']] — this file declares strict_types

call(fn (User $user): User => $user, ['user' => ['age' => '30']], strict: false);
// coerced: the $strict argument of the call decides, since ModelConfigs declares nothing

call(fn (LooseUser $user): LooseUser => $user, ['user' => ['age' => '30']], strict: true);
// coerced: ModelConfigs(strict: false) wins over the $strict argument
```

## stopAtFirstError

By default every failing field is collected into `ValidationException::getErrors()`. With `stopAtFirstError: true` the run aborts at the first error:

```php
<?php
use Attributes\Strictify\ModelConfigs;

#[ModelConfigs(stopAtFirstError: true)]
class User extends BaseModel
{
    public string $name;
    public string $email;
}

validate([], new User());
// ValidationException: ['name' => ['Field is required']] — email is not reported
```

## extra

Controls what happens with input keys that resolve to no property of the model:

- `null` (default): resolved per model class — `'allow'` when the class is marked `#[\AllowDynamicProperties]`, `'ignore'` otherwise.
- `'ignore'`: unknown keys are silently dropped.
- `'allow'`: unknown keys are stored as dynamic properties on the model instance. Integer keys have no property name and keys naming a declared property (e.g. the raw property name when `aliasGenerator` renames the expected key) are never stored.
- `'forbid'`: every unknown key produces an error keyed by the raw key (dot path for nested models), with the default message `Extra inputs are not permitted`, translatable under the `extra` key. Keys produced by `aliasGenerator`/`Alias` count as known, integer keys are reported under their numeric name, and `stopAtFirstError` reports only the first one.

```php
<?php
use Attributes\Strictify\ModelConfigs;

#[ModelConfigs(extra: 'forbid')]
class User extends BaseModel
{
    public string $name;
}

validate(['name' => 'John', 'junk' => 1], new User());
// ValidationException: ['junk' => ['Extra inputs are not permitted']]
```

## strToLower, strToUpper, stripWhitespace

Normalize string input values before field preprocessing and the type check. Constraints and the written property see the normalized value unless a field preprocessing hook replaces it. Applied only to values of properties whose hint accepts `string` (including `mixed` and string arms of unions) — non-string values, and strings bound for non-string hints such as `DateTime` coercion, are left untouched. The order is strip → lower → upper, so `strToUpper` wins when both case flags are set. Works in strict and loose mode. Normalization applies to the model's own properties only — nested models resolve their own configs:

```php
<?php
use Attributes\Strictify\ModelConfigs;

#[ModelConfigs(stripWhitespace: true, strToLower: true)]
class User extends BaseModel
{
    public string $name;

    public int $age;
}

validate(['name' => '  JOHN DOE  ', 'age' => 30], new User())->name; // "john doe"
```

Case conversion is byte-wise ASCII: `'ÄNDRE'` lowercases to `'Ändre'`, not `'ändre'`, and no locale rule applies. Array elements are never normalized — only the string value bound to a property is, so a `string` property holding a serialized list keeps its inner casing. A `preprocess{Property}()` hook runs next and may replace the normalized value before constraints and the type check.

## Resolved-config getters

All options are also exposed through getters on the resolved `ModelConfigs` object — `getExtra()`, `isStrToLower()`, `isStrToUpper()`, `isStripWhitespace()` (plus `getAliasGenerator()`, `isStrict()`, `isStopAtFirstError()`) — which `validate()` passes to the model hooks (`beforeValidation()`/`afterValidation()`, see [Hooks](/guides/validating-payloads/#hooks)) and to `ConfigAwareConstraint::setConfigs()`. The constraints of a `call()` parameter receive the [`CallConfigs`](/call-configs/) of the callable instead.

## See also

- [Aliases and aliasGenerator guide](/guides/aliases/)
- [Error messages guide](/guides/error-messages/)
- [validate() reference](/validate/)
