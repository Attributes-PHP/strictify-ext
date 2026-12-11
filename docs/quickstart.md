---
title: "Quickstart"
description: "Install Strictify, define your first model and validate data in under a minute."
---

# Quickstart

Strictify turns a plain array into a typed model, and reports every problem at once when it cannot.

## Installation

Strictify ships as two interchangeable packages with the same `Attributes\Strictify` API. Pick one:

```bash
# Pure-PHP library — no compiled extension needed
composer require attributes-php/strictify

# C extension — same API and behavior, much faster
pie install attributes-php/strictify-ext
```

Both require PHP 8.3 or later.

## Your first model

A model is a class extending `BaseModel`. Its public property type hints **are** the schema — no configuration files, no YAML:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use function Attributes\Strictify\validate;

class Member extends BaseModel
{
    public string $name;
    public int $age;
    public ?DateTime $birthday = null;
}

$member = validate([
    'name' => 'John',
    'age' => 30,
    'birthday' => '1994-01-01T09:00:00+00:00',
], new Member());

echo $member->name, "\n";                    // John
echo $member->age, "\n";                     // 30
echo $member->birthday->format('Y-m-d'), "\n"; // 1994-01-01
```

`validate()` returns the same model instance with every property hydrated to its declared type: `DateTimeInterface` properties hydrate from date strings, nested models hydrate recursively.

## Invalid data

When any field fails, `validate()` throws a `ValidationException`. `getErrors()` returns every problem at once, keyed by field path:

```php
<?php
// doctest: run
use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Exceptions\ValidationException;
use function Attributes\Strictify\validate;

class Signup extends BaseModel
{
    public string $email;
    public int $age;
}

try {
    validate(['email' => 123, 'age' => 'old'], new Signup());
} catch (ValidationException $e) {
    print_r($e->getErrors());
    // Array
    // (
    //     [email] => Array ( [0] => Must be string )
    //     [age] => Array ( [0] => Must be integer )
    // )
}
```

Nested structures report dot-notation paths (`address.street`, `users.0.email`).

Next: [Validating payloads](/guides/validating-payloads/) — required fields, strict and loose mode, hooks.
