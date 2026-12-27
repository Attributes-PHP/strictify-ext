---
title: "Guide: validating payloads"
description: "How validate() checks raw data: required fields, strict vs loose mode, return value semantics and validation hooks."
---

# Validating payloads

Turn raw request data into a populated, type-checked model in one call: `validate($rawData, $model)` returns the model instance with every property set, or throws with one error per failing field. See the [validate() reference](/validate/) for the signature.

## Required fields

Every property without a default value is required — typed or not, nullable or not. A missing key produces a `Field is required` error. A property with a declared default value is optional and keeps the default when the key is missing; a nullable property also accepts an explicit `null`:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Exceptions\ValidationException;
use function Attributes\Strictify\validate;

class Profile extends BaseModel
{
    public string $name;             // required (no default)
    public ?string $nickname = null; // optional (has a default)
}

try {
    validate([], new Profile());
} catch (ValidationException $e) {
    print_r($e->getErrors()); // Array ( [name] => Array ( [0] => Field is required ) )
}
```

## Strict and loose mode

Validation **follows the `strict_types` of the file that starts the run**: with `declare(strict_types=1)` a value must already have the declared type, and without it a scalar is coerced. Declare the mode on the model to decide it there instead:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\ModelConfigs;
use function Attributes\Strictify\validate;

#[ModelConfigs(strict: false)]
class User extends BaseModel
{
    public int $age;
    public string $name;
}

$user = validate(['age' => '30', 'name' => 123], new User());
var_dump($user->age);  // int(30)
var_dump($user->name); // string(3) "123"
```

In loose mode:

- An exact type match always wins over coercion, whatever the declaration order.
- A union of basic types coerces in the engine's fixed arm order (`int` → `float` → `string` → `bool`), never in declaration order: both `int|bool` and `bool|int` read `'true'` as `bool(true)`, and an error message lists the arms in that same order.
- A boolean or a null coerced to a string becomes the word it names, or the empty string: `true` → `'true'`, `false` → `'false'`, `null` → `''`. A nullable hint keeps its null.

The full rules — the `int|float` exception, the numeric-arms-first preference, string elements of `Sequence`, `Dict` and `Union` — are on the [validate() reference](/validate/#coercion-in-loose-mode).

`DateTimeInterface` properties coerce from date strings in both modes.

!!! tip "When to use loose mode"
    Loose mode is convenient for form and query-string input, where everything arrives as a string. Keep strict mode for JSON API payloads, where a number in a string field usually signals a client bug.

## Return value semantics

`validate()` returns the passed `$model` instance with every property populated from `$rawData`. Values are written with the type declared on the property:

- `DateTimeInterface`-typed properties hydrate from date strings such as `1994-01-01T09:00:00+00:00`.
- Properties typed with a `BaseModel` class hydrate recursively from nested arrays — see [Nested models and arrays](/guides/nested-models/).
- Enum-typed properties accept cases of that enum and coerce backing values (backed enums) or case names (pure enums) to the matching case in both modes — see [Enums](#enums).
- Union-typed properties keep the raw value's type when it already matches one of the arms; otherwise coercion follows the fixed arm order described above.

## Enums

A property typed with a PHP enum accepts that enum's cases — backed (`string` or `int`) and pure (non-backed) alike — and also coerces a scalar to the matching case, in both strict and loose mode: the backing value for backed enums, the case name for pure enums. A value with no matching case fails with an error listing the allowed cases: backing values for backed enums, case names for pure ones:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Exceptions\ValidationException;
use function Attributes\Strictify\validate;

enum Suit: string
{
    case Hearts = 'hearts';
    case Spades = 'spades';
}

enum Level
{
    case Low;
    case High;
}

class Card extends BaseModel
{
    public Suit $suit;   // string-backed enum
    public Level $level; // pure (non-backed) enum
}

$card = validate(['suit' => 'hearts', 'level' => 'Low'], new Card());
echo $card->suit->value, ' ', $card->level->name, "\n"; // hearts Low

try {
    validate(['suit' => 'diamonds', 'level' => 'Low'], new Card());
} catch (ValidationException $e) {
    print_r($e->getErrors()); // Array ( [suit] => Array ( [0] => Must be 'hearts' or 'spades' ) )
}
```

## Hooks

Models may override two protected hooks, called by `validate()` around the validation run:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\ModelConfigs;
use function Attributes\Strictify\validate;

class Signup extends BaseModel
{
    public string $email;

    protected function beforeValidation(array $rawData, ModelConfigs $configs): array
    {
        // normalize input before validation, e.g. lowercase the email
        if (isset($rawData['email']) && is_string($rawData['email'])) {
            $rawData['email'] = strtolower($rawData['email']);
        }
        return $rawData;
    }

    protected function afterValidation(array $rawData, ModelConfigs $configs): void
    {
        // runs after a successful validation, e.g. audit logging
    }
}

$user = validate(['email' => 'JOHN@EXAMPLE.COM'], new Signup());
echo $user->email, "\n"; // john@example.com
```

`beforeValidation()` may return a modified copy of `$rawData`; `afterValidation()` runs only when validation succeeded. The resolved `ModelConfigs` object is passed to both — see [ModelConfigs](/model-configs/).

### Field preprocessing

A model may define a public or protected, non-static method named `preprocess` followed by the property's PascalCase name. For example, `$tags` uses `preprocessTags()`, and both `$firstName` and `$first_name` use `preprocessFirstName()`. The method name follows the property name, not its input alias.

The method receives the payload value as `mixed` and returns its replacement as `mixed`. It runs after `beforeValidation()` and the model's string normalizations, but before type-hint validation and constraints. The transformed value must satisfy the property's type-hint and constraints. Exceptions thrown by the method propagate.

Missing values keep their default or required-value behavior and do not invoke the method. Values resolved from a container or dependency are also left untouched.

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use function Attributes\Strictify\validate;

class Article extends BaseModel
{
    public array $tags;

    protected function preprocessTags(mixed $value): mixed
    {
        return is_string($value) ? explode(',', $value) : $value;
    }
}

$article = validate(['tags' => 'php,attributes,hooks'], new Article());
echo implode('|', $article->tags), "\n"; // php|attributes|hooks
```

## See also

- [Nested models and arrays](/guides/nested-models/)
- [Aliases and aliasGenerator](/guides/aliases/)
- [Error messages](/guides/error-messages/)
- [Exceptions and error catalog](/exceptions/)
- [validate() reference](/validate/)
