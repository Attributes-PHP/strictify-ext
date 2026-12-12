# Strictify Extension

<p align="center">
    <img src="https://raw.githubusercontent.com/Attributes-PHP/strictify-ext/main/docs/assets/images/strictify-wallpaper.png" alt="strictify logo" width="300">
</p>
<p align="center">
    <a href="https://github.com/Attributes-PHP/strictify-ext/actions"><img alt="GitHub Actions Workflow Status (main)" src="https://img.shields.io/github/actions/workflow/status/Attributes-PHP/strictify-ext/tests.yml"></a>
    <a href="https://codecov.io/gh/Attributes-PHP/strictify-ext" ><img alt="Code Coverage" src="https://codecov.io/gh/Attributes-PHP/strictify/graph/badge.svg?token=8N7N9NMGLG"/></a>
    <a href="https://packagist.org/packages/Attributes-PHP/strictify-ext"><img alt="Latest Version" src="https://img.shields.io/packagist/v/Attributes-PHP/strictify-ext"></a>
    <a href="https://packagist.org/packages/Attributes-PHP/strictify-ext"><img alt="Static Badge" src="https://img.shields.io/badge/PHP-8.3%2B-blue?logo=php"></a>
    <a href="https://opensource.org/licenses/MIT"><img alt="Software License" src="https://img.shields.io/badge/Licence-MIT-brightgreen"></a>
</p>

------

**Strictify Extension** is a Pydantic-inspired PHP library for validating data via type hints at lightning speed ⚡️ It shares its API, behavior and documentation with [strictify](https://github.com/Attributes-PHP/strictify), the pure-PHP Composer flavor of the same library: same models, same functions — the extension just runs them at native speed.

## Prerequisites

- PHP 8.3 or later

Every PHP version still in security support is supported.

## How it works?

```php
<?php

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
var_dump($user->birthday); // object(DateTime) { ["date"] => string(26) "1994-01-01 09:00:00.000000", (...) }
```

### Need to call a function?

```php
<?php

use function Attributes\Strictify\call;

function myFunction(User $user) {
    var_dump($user->age);      // int(30)
    var_dump($user->birthday); // object(DateTime) { ["date"] => string(26) "1994-01-01 09:00:00.000000", (...) }
}

call("myFunction", $rawData);
```

## Installation

```bash
pie install attributes-php/strictify-ext
```

For the widest compatibility — including shared hosting and managed platforms where PHP extensions cannot be installed — use the pure-PHP flavor instead, which requires no code changes:

```bash
composer require attributes-php/strictify
```

## Documentation

Full documentation lives at [strictify.attributes-php.com](https://strictify.attributes-php.com):

- [Quickstart](https://strictify.attributes-php.com/quickstart/) — first model and first validation in under a minute
- [Guides](https://strictify.attributes-php.com/guides/validating-payloads/) — validating payloads, nested models, aliases, error messages, sensitive data, `call()`, `toDict()`
- [Reference](https://strictify.attributes-php.com/validate/) — `validate()`, `toDict()`, `call()`, `ModelConfigs`, `CallConfigs`, constraints, exceptions, API
- [Benchmarks](https://strictify.attributes-php.com/benchmarks/), [FAQ](https://strictify.attributes-php.com/faq/) and [Changelog](https://strictify.attributes-php.com/changelog/)
- For LLMs and agents: [llms.txt](https://strictify.attributes-php.com/llms.txt) indexes every page (each also served as Markdown), and [llms-full.txt](https://strictify.attributes-php.com/llms-full.txt) has the full docs in one file

Strictify Extension was created by **[André Gil](https://www.linkedin.com/in/andre-gil/)** and is open-sourced software licensed under the **[MIT license](https://opensource.org/licenses/MIT)**.
