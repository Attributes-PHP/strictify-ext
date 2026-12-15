---
title: "Overview"
description: "Strictify brings data validation via type-hinting to PHP — as a pure-PHP Composer library or, at native speed, as a C extension."
---

![Strictify](assets/images/strictify-ext-wallpaper-white.jpeg#only-light)
![Strictify](assets/images/strictify-ext-wallpaper-black.jpeg#only-dark)

**Strictify** validates your data against the type hints of a model class. Your models are the schema — no configuration files, no YAML.

The same `Attributes\Strictify` API ships as two interchangeable packages, and this documentation covers both:

| | Package | Install |
|---|---|---|
| **Strictify** (pure PHP) | [`attributes-php/strictify`](https://github.com/Attributes-PHP/strictify) | `composer require attributes-php/strictify` |
| **Strictify Extension** | [`attributes-php/strictify-ext`](https://github.com/Attributes-PHP/strictify-ext) | `pie install attributes-php/strictify-ext` |

The library runs wherever Composer runs — shared hosting, managed platforms, serverless. The extension is for hosts where you can install a PHP extension: on average ~47x faster than the library, up to ~148x on nested payloads ([Benchmarks](/benchmarks/)).

```php
<?php
// doctest: run
use function Attributes\Strictify\validate;
use Attributes\Strictify\BaseModel;

class User extends BaseModel
{
    public float|int $age;
    public ?DateTime $birthday;
}

$rawData = [
    'age' => 30,
    'birthday' => '1994-01-01T09:00:00+00:00',
];

$user = validate($rawData, new User());

var_dump($user->age);      // int(30)
var_dump($user->birthday); // object(DateTime) "1994-01-01 09:00:00.000000" (+00:00)
```

## How it works

```text
$rawData ──▶ validate($rawData, new User())
               │
               ├─ valid ───▶ hydrated User model (typed properties)
               └─ invalid ─▶ ValidationException ─▶ getErrors(): ['field.path' => ['message', ...]]
```

## What's next

- [Quickstart](/quickstart/) — install, first model, first validation error.
- **Guides** — task-oriented: [validating payloads](/guides/validating-payloads/), [nested models and arrays](/guides/nested-models/), [aliases](/guides/aliases/), [error messages](/guides/error-messages/), [sensitive data](/guides/sensitive-data/), [calling functions](/guides/calling-functions/), [serializing models](/guides/serializing-models/).
- **Reference** — [validate()](/validate/), [toDict()](/toDict/), [call()](/call/), [ModelConfigs](/model-configs/), [CallConfigs](/call-configs/), [Constraints](/constraints/), [Exceptions](/exceptions/), [API](/api/).
- **Resources** — [Benchmarks](/benchmarks/), [FAQ](/faq/) and [Changelog](/changelog/).

## Using with AI assistants

This documentation is also available in LLM-friendly Markdown: [llms.txt](/llms.txt) indexes every page (each page is also served as Markdown at its own URL), and [llms-full.txt](/llms-full.txt) contains the full documentation in a single file.
