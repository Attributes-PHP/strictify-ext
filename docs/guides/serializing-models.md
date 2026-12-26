---
title: "Guide: serializing models"
description: "Turn a hydrated model back into a plain array with toDict(): field names, useAlias, json/php modes, DateTime formatting, nesting and sensitive fields."
---

# Serializing models

`BaseModel::toDict()` returns the model's public properties as an array, so a hydrated model can be serialized back to plain data. See the [toDict() reference](/toDict/) for the full signature.

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use function Attributes\Strictify\validate;

class User extends BaseModel
{
    public string $name;
    public int $age;
}

$user = validate(['name' => 'John', 'age' => 30], new User());

print_r($user->toDict()); // Array ( [name] => John [age] => 30 )
```

## Field names: property names vs aliases

By default the output is keyed by the **raw PHP property names**. Pass `useAlias: true` to key it by the resolved field names ([aliases](/guides/aliases/) and `aliasGenerator` are applied) — the output then round-trips through `validate()`:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Alias;
use Attributes\Strictify\ModelConfigs;
use function Attributes\Strictify\validate;

#[ModelConfigs(aliasGenerator: 'snake')]
class User extends BaseModel
{
    #[Alias('user_name')]
    public string $name;
    public string $firstName;
}

$user = validate(['user_name' => 'John', 'first_name' => 'John'], new User());

print_r($user->toDict());               // Array ( [name] => John [firstName] => John )
print_r($user->toDict(useAlias: true)); // Array ( [user_name] => John [first_name] => John )

validate($user->toDict(useAlias: true), new User()); // round-trips
```

## Null values

Null fields are kept by default. Pass `includeNulls: false` to omit them, nested models included:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use function Attributes\Strictify\validate;

class Address extends BaseModel
{
    public ?string $line2 = null;
    public string $street;
}

class User extends BaseModel
{
    public ?string $nickname = null;
    public string $name;
    public Address $address;
}

$user = validate(['name' => 'John', 'address' => ['street' => 'Main St']], new User());

print_r($user->toDict());                    // Array ( [nickname] => [name] => John [address] => Array ( [line2] => [street] => Main St ) )
print_r($user->toDict(includeNulls: false)); // Array ( [name] => John [address] => Array ( [street] => Main St ) )
```

Null elements of an array are always kept, so a list never changes shape.

## Skipped properties

Mark a property with `#[NoSerialize]` to omit it from `toDict()` by default. Pass `includeNoSerialize: true` to include marked properties, including properties of nested models and models inside arrays:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\NoSerialize;

class User extends BaseModel
{
    public string $name;
    #[NoSerialize]
    public string $internal;
}

$user = new User();
$user->name = 'John';
$user->internal = 'value';

print_r($user->toDict());                     // Array ( [name] => John )
print_r($user->toDict(includeNoSerialize: true)); // Array ( [name] => John [internal] => value )
```

## Unset properties

Properties the payload omitted during `validate()` still hold their class default. Pass `includeUnset: false` to drop them, nested models included:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use function Attributes\Strictify\validate;

class User extends BaseModel
{
    public string $name = 'default';
    public string $nickname = 'anonymous';
    public int $age = 0;
}

$user = validate(['name' => 'John', 'age' => 30], new User());

print_r($user->toDict());                    // Array ( [name] => John [nickname] => anonymous [age] => 30 )
print_r($user->toDict(includeUnset: false)); // Array ( [name] => John [age] => 30 )
```

Dynamic properties stored by `extra: 'allow'` are always kept, since they came from the payload.

## Value serialization

Values come out as plain data: nested models become arrays, and `#[DateTime]` properties use their declared format. The [toDict() reference](/toDict/#value-serialization) lists every type.

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Constraints\DateTime;
use function Attributes\Strictify\validate;

class Address extends BaseModel
{
    public string $street;
}

class User extends BaseModel
{
    public string $name;
    public Address $address;
    #[DateTime(format: 'Y-m-d')]
    public ?\DateTime $birthday = null;
}

$user = validate([
    'name' => 'John',
    'address' => ['street' => 'Main St'],
    'birthday' => '1994-01-01',
], new User());

print_r($user->toDict());
// Array ( [name] => John [address] => Array ( [street] => Main St ) [birthday] => 1994-01-01 )
```

## Modes: `json` vs `php`

The `$mode` argument controls how `DateTimeInterface` and enum values are serialized, and propagates into nested models and arrays. `'json'` (default) converts them to plain scalars; `'php'` returns them as-is. Any other value throws a `ValueError`.

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use function Attributes\Strictify\validate;

enum Level: string
{
    case Low = 'low';
    case High = 'high';
}

class Task extends BaseModel
{
    public Level $level;
    public ?\DateTime $due = null;
}

$task = validate(['level' => 'high', 'due' => '2026-12-01T09:00:00+00:00'], new Task());

var_export($task->toDict()['level']);                    // 'high'
var_export($task->toDict()['due']);                      // '2026-12-01T09:00:00+00:00'
var_export($task->toDict(mode: 'php')['level'] === Level::High); // true
var_export($task->toDict(mode: 'php')['due'] instanceof \DateTime); // true
```

## See also

- [Aliases and aliasGenerator](/guides/aliases/)
- [Sensitive data](/guides/sensitive-data/)
- [toDict() reference](/toDict/)
