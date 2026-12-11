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
    public function toDict(bool $includeSensitive = false, bool $useAlias = false, string $mode = 'json', bool $includeNulls = true): array {}
}
```

```php
<?php
use function Attributes\Strictify\validate;

$user = validate($rawData, new User());
$array = $user->toDict();
```

## Field names

By default the output is keyed by the raw PHP property names. Pass `useAlias: true` to key it by the resolved field names [validate()](/validate/) expects instead: [aliases](/guides/aliases/) and the `aliasGenerator` from `#[ModelConfigs]` are applied, and each nested model uses only its own generator (inherited at most from its parent class, never from the enclosing model). The output then round-trips through `validate()`. The [serializing models guide](/guides/serializing-models/) runs both forms.

## Value serialization

- Scalars and arrays (including `Sequence`/`Dict` shapes) are returned as-is, recursing into nested elements.
- `DateTimeInterface` values are formatted as ISO 8601 strings in the default `'json'` mode, and returned as-is in `'php'` mode (`Y-m-d\TH:i:sP`).
- Enum values serialize to their own value in `'json'` mode (backing value for backed enums, case name for pure enums) and stay case objects in `'php'` mode.
- Nested `BaseModel` properties are serialized recursively, with the same `$mode`.
- Properties marked with [`#[Sensitive]`](/guides/sensitive-data/) are omitted from the output. Pass `includeSensitive: true` to `toDict()` to serialize their real values (the flag propagates into nested models and arrays). The key is the property name by default and the resolved alias with `useAlias: true`.
- Uninitialized typed properties are omitted from the output.
- `null` values are kept by default. Pass `includeNulls: false` to drop every null field from the output, which propagates into [nested models](/guides/nested-models/). Array elements are never dropped, so a list keeps its shape and its keys.

```php
<?php
class User extends BaseModel
{
    public string $name;
    public ?string $nickname = null;
}

$user = validate(['name' => 'John'], new User());

$user->toDict();                             // ['name' => 'John', 'nickname' => null]
$user->toDict(includeNulls: false);          // ['name' => 'John']
```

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

The `$mode` argument controls how `DateTimeInterface` and enum values are serialized. Any other value throws a `ValueError`. The [serializing models guide](/guides/serializing-models/) shows both modes on the same model.

## See also

- [Serializing models guide](/guides/serializing-models/)
- [Aliases and aliasGenerator](/guides/aliases/)
- [Sensitive data](/guides/sensitive-data/)
- [validate() reference](/validate/)
