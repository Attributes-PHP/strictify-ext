---
title: "toDict()"
description: 'Reference for the Attributes\\Strictify\\BaseModel::toDict() method: array serialization, field names, json/php modes, DateTime formatting, nesting and property hooks.'

---

# toDict()

`BaseModel::toDict()` returns the model's public properties as an array, so a hydrated model can be serialized back to plain data.

```php
<?php
namespace Attributes\Strictify;

abstract class BaseModel
{
    public function toDict(bool $includeSensitive = false, bool $useAlias = false, string $mode = 'json'): array {}
}
```

```php
<?php
use function Attributes\Strictify\validate;

$user = validate($rawData, new User());
$array = $user->toDict();
```

## Field names

By default the output is keyed by the raw PHP property names. Pass `useAlias: true` to key it by the resolved field names [validate()](/validate/) expects instead: [aliases](/guides/aliases/) and the `aliasGenerator` from `#[ModelConfigs]` are applied, and each nested model uses only its own generator (inherited at most from its parent class, never from the enclosing model). With `useAlias: true` the output therefore round-trips through `validate()`:

```php
<?php
use Attributes\\Strictify\\Fields\\Alias;

class User extends BaseModel
{
    #[Alias('user_name')]
    public string $name;
    public ?DateTime $birthday;
}

$user = validate(['user_name' => 'John', 'birthday' => '1994-01-01T09:00:00+00:00'], new User());

$user->toDict();
// ['name' => 'John', 'birthday' => '1994-01-01T09:00:00+00:00']

$user->toDict(useAlias: true);
// ['user_name' => 'John', 'birthday' => '1994-01-01T09:00:00+00:00']

validate($user->toDict(useAlias: true), new User()); // works
```

## Value serialization

- Scalars and arrays (including `Sequence`/`Dict` shapes) are returned as-is, recursing into nested elements.
- `DateTimeInterface` values are formatted as ISO 8601 strings in the default `'json'` mode, and returned as-is in `'php'` mode (`Y-m-d\TH:i:sP`).
- Enum values serialize to their own value in `'json'` mode (backing value for backed enums, case name for pure enums) and stay case objects in `'php'` mode.
- Nested `BaseModel` properties are serialized recursively, with the same `$mode`.
- Properties marked with [`#[Sensitive]`](/guides/sensitive-data/) are omitted from the output. Pass `includeSensitive: true` to `toDict()` to serialize their real values (the flag propagates into nested models and arrays). The key is the property name by default and the resolved alias with `useAlias: true`.
- Uninitialized typed properties are omitted from the output.

```php
<?php
class Address extends BaseModel
{
    public string $street;
}

class User extends BaseModel
{
    public string $name;
    public Address $address;
}

$user = validate(['name' => 'John', 'address' => ['street' => 'Main St']], new User());

$user->toDict();
// ['name' => 'John', 'address' => ['street' => 'Main St']]
```

### DateTime constraints

When a property has a `#[DateTime(format: ..., timezone: ...)]` constraint, `toDict()` uses that format and timezone instead of the ISO 8601 default:

```php
<?php
class Event extends BaseModel
{
    #[DateTime(format: 'Y-m-d', timezone: 'Europe/Madrid')]
    public ?DateTime $startsAt;
}

$event = validate(['startsAt' => '1994-01-01'], new Event());
$event->toDict();
// ['startsAt' => '1994-01-01'] (Madrid is UTC+1 in January, formatted as Y-m-d)
```

A property holding a list of dates uses the same format and timezone for every element, which is why an `array` hint is a valid target for the constraint:

```php
<?php
class Agenda extends BaseModel
{
    #[DateTime(format: 'Y-m-d')]
    public array $dates = [];
}

$agenda = new Agenda();
$agenda->dates = [new DateTime('1994-01-01 09:00:00'), new DateTime('2024-02-29 10:00:00')];

$agenda->toDict();
// ['dates' => ['1994-01-01', '2024-02-29']]
```


## Modes: `json` vs `php`

The `$mode` argument controls how `DateTimeInterface` and enum values are serialized. Any other value throws a `ValueError`.

```php
<?php
enum Level: string
{
    case Low = 'low';
    case High = 'high';
}

class Task extends BaseModel
{
    public Level $level;
    public ?DateTime $due;
}

$task = validate(['level' => 'high', 'due' => '2026-12-01T09:00:00+00:00'], new Task());

$task->toDict();            // ['level' => 'high', 'due' => '2026-12-01T09:00:00+00:00']
$task->toDict(mode: 'php'); // ['level' => Level::High, 'due' => DateTime ...]
```

## See also

- [Serializing models guide](/guides/serializing-models/)
- [Aliases and aliasGenerator](/guides/aliases/)
- [Sensitive data](/guides/sensitive-data/)
- [validate() reference](/validate/)
