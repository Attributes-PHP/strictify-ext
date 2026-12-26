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
    public function toDict(bool $includeSensitive = false, bool $useAlias = false, string $mode = 'json', bool $includeNulls = true, bool $includeNoSerialize = false, bool $includeUnset = true): array {}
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
- `DateTimeInterface` values become ISO 8601 strings (`Y-m-d\TH:i:sP`) in the default `'json'` mode and stay untouched objects in `'php'` mode. A `#[DateTime(format:)]` constraint overrides the default format.
- Enum values serialize to their own value in `'json'` mode (backing value for backed enums, case name for pure enums) and stay case objects in `'php'` mode.
- Nested `BaseModel` properties are serialized recursively, with the same `$mode`.
- Properties marked with [`#[Sensitive]`](/guides/sensitive-data/) are omitted from the output. Pass `includeSensitive: true` to `toDict()` to serialize their real values (the flag propagates into nested models and arrays). The key is the property name by default and the resolved alias with `useAlias: true`.
- Properties marked with `#[NoSerialize]` are omitted by default. Pass `includeNoSerialize: true` to serialize them; the flag propagates into nested models and arrays.
- Uninitialized typed properties are omitted from the output.
- `null` values are kept by default. Pass `includeNulls: false` to omit them, which reaches nested models. Null array elements are always kept, so a list never changes shape.
- Properties the payload omitted during `validate()` (still holding their class default) are kept by default. Pass `includeUnset: false` to drop them, which reaches nested models. Dynamic properties from `extra: 'allow'` are always kept.
- Any `$mode` other than `'json'` or `'php'` throws a `ValueError`.

```php
<?php
class Address extends BaseModel
{
    public string $street;
}

class User extends BaseModel
{
    public string $name;
    public ?string $nickname = null;
    public Address $address;
}

$user = validate(['name' => 'John', 'address' => ['street' => 'Main St']], new User());

$user->toDict();
// ['name' => 'John', 'nickname' => null, 'address' => ['street' => 'Main St']]

$user->toDict(includeNulls: false);
// ['name' => 'John', 'address' => ['street' => 'Main St']]

$user->toDict(includeUnset: false);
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


## See also

- [Serializing models guide](/guides/serializing-models/)
- [Aliases and aliasGenerator](/guides/aliases/)
- [Sensitive data](/guides/sensitive-data/)
- [validate() reference](/validate/)
