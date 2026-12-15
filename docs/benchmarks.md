---
title: "Benchmarks"
description: "How Strictify compares with other PHP validation frameworks: benchmark suite, methodology and measured results."
---

# Benchmarks

The extension is on average **~47x faster** than the pure-PHP library (20x–148x per scenario) and **~16x faster** than the fastest framework tested, up to **8,288x** on large union and nested-list payloads. Both flavors expose the same API and validate the same data; the extension does the work in C instead of the interpreter.

## Running the benchmarks

The suite uses [PHPBench](https://phpbench.readthedocs.io) and lives in `tests/Benchmark`:

```bash
composer install
task build

# PHPBench forks a child process per subject, so the extension must be loaded
# through php.ini: a -d flag on the command line only reaches the parent.
mkdir -p /tmp/strictify-ini
echo "extension=$(pwd)/modules/attributes_strictify.so" > /tmp/strictify-ini/strictify.ini
PHP_INI_SCAN_DIR=/tmp/strictify-ini php vendor/bin/phpbench run

# cross-framework comparison: Symfony Validator, Respect/Validation, Laravel
PHP_INI_SCAN_DIR=/tmp/strictify-ini php vendor/bin/phpbench run --group=frameworks
```

Each scenario validates the same input arrays defined once in `tests/Benchmark/Scenarios.php`, so every implementation validates identical data. Models and framework validators are built once per benchmark class. The compiled validation plan is built lazily, on the first `validate()` call, which falls in the first measured iteration.

The cross-framework benches live in `tests/Benchmark/Frameworks`.

## Measured comparison

PHP 8.3.37 (NTS, no opcache/xdebug) on an Apple M2, no core pinning. Columns run fastest first; each framework cell is its cost as a multiple of the Strictify call, with its absolute time beneath.

| Scenario | Strictify (ext) | strictify (pure PHP) | respect/validation 2.5.0 | symfony/validator 7.4.25 | illuminate/validation 13.45.0 | Strictify vs slowest |
|---|---:|---:|---:|---:|---:|---:|
| SimpleModel (5 scalar fields) | 142ns | 72.0x <sub>10.22µs</sub> | 12.7x <sub>1.80µs</sub> | 101x <sub>14.40µs</sub> | 219x <sub>31.16µs</sub> | 219x |
| LooseModel (stringly scalars) | 142ns | 75.2x <sub>10.67µs</sub> | 12.1x <sub>1.71µs</sub> | 103x <sub>14.57µs</sub> | 223x <sub>31.73µs</sub> | 223x |
| ConstrainedModel (15 constraints) | 1.37µs | 23.8x <sub>32.63µs</sub> | 6.9x <sub>9.41µs</sub> | 39.7x <sub>54.47µs</sub> | 172x <sub>236.22µs</sub> | 172x |
| ConstrainedModelFailing (1 violation) | 1.91µs | 20.5x <sub>39.22µs</sub> | 0.9x <sub>1.63µs</sub> | 28.3x <sub>54.09µs</sub> | 132x <sub>253.06µs</sub> | 132x |
| NestedModel (10 nested models) | 2.27µs | 29.2x <sub>66.40µs</sub> | 3.9x <sub>8.92µs</sub> | 34.4x <sub>78.24µs</sub> | 104x <sub>236.62µs</sub> | 104x |
| 32FieldModel | 644ns | 25.9x <sub>16.68µs</sub> | 22.6x <sub>14.57µs</sub> | 125x <sub>80.73µs</sub> | 280x <sub>180.28µs</sub> | 280x |
| NestedSequences (20x50 int matrix) | 2.14µs | 147x <sub>315.53µs</sub> | 69.9x <sub>149.69µs</sub> | 860x <sub>1841.10µs</sub> | 4,660x <sub>9972.43µs</sub> | 4,660x |
| DictOfSequences (20 keyed lists) | 2.14µs | 148x <sub>317.29µs</sub> | 69.9x <sub>149.53µs</sub> | 869x <sub>1858.61µs</sub> | 4,678x <sub>10009.92µs</sub> | 4,678x |
| UnionExactScalars (100 int/string/bool) | 106ns | 23.8x <sub>2.52µs</sub> | 225x <sub>23.84µs</sub> | 1,969x <sub>208.69µs</sub> | 8,288x <sub>878.48µs</sub> | 8,288x |
| NineDistinctModels | 1.24µs | 51.2x <sub>63.28µs</sub> | 9.8x <sub>12.15µs</sub> | 74.7x <sub>92.32µs</sub> | 170x <sub>210.72µs</sub> | 170x |

How the numbers were taken: PHPBench means per validation call over 5 iterations — what `task bench` prints — so the first iteration of each subject is cold and carries the one-off plan compilation. Strictify (ext) is the extension built from `main`; strictify (pure PHP) is [attributes-php/strictify](https://github.com/Attributes-PHP/strictify) `main`, measured in a separate process, because it redeclares the same API and cannot be autoloaded alongside the extension. Framework versions come from `composer install` on PHP 8.3: **symfony/validator 7.4.25**, **illuminate/validation 13.45.0** (Laravel), **respect/validation 2.5.0** (3.x requires PHP >= 8.5).

Against the pure-PHP library the extension is on average **~47x faster** (geomean; 20x–148x per scenario). Against the **fastest** framework per scenario, Respect/Validation in all ten, it is on average **~16x faster** (geomean; 0.9x–225x). Against Symfony Validator, the second fastest, it is on average **~149x faster** (28x–1,969x). Against the slowest framework, Laravel, it is on average **~501x faster**, up to **8,288x** on the union scenario. The gap grows with payload size — nested lists and unions — because the pure-PHP implementations pay per-element interpreter overhead while Strictify walks the hash table in C.

How the numbers were taken: PHPBench means per validation call over 5 iterations — what `task bench` prints — so the first iteration of each subject is cold and carries the one-off plan compilation. Strictify (ext) is the extension built from `main`; strictify (pure PHP) is [attributes-php/strictify](https://github.com/Attributes-PHP/strictify) `main`, measured in a separate process, because it redeclares the same API and cannot be autoloaded alongside the extension. Framework versions come from `composer install` on PHP 8.3: **symfony/validator 7.4.25**, **illuminate/validation 13.45.0** (Laravel), **respect/validation 2.5.0** (3.x requires PHP >= 8.5).

One exception: on the *failing* constrained case Respect completes in 1.63µs against Strictify's 1.91µs. Its `validate()` returns `false` and stops; Strictify builds the error collection and renders message templates.

## Caveats

- These are cold-first means, which inflates the Strictify rows more than the framework rows: the framework classes warm their validators in the constructor, while Strictify compiles its plans on the first `validate()` call. Warmed, it runs at ~120ns on the scalar models and ~124ns on NestedModel instead of the values above.
- Rules are mapped per framework idiom, not rule-for-rule identical: Symfony never coerces (the "loose" scenario uses union types there), while Laravel/Respect accept numeric strings natively; Laravel has no built-in union rule, so the union scenario uses a closure rule there.
- Absolute numbers vary with hardware and PHP version; the *ratios* are the stable signal. Re-run locally with the commands above to reproduce.
- Framework versions follow the PHP version you build on: PHP 8.3 resolves symfony/validator 7.4.25 and illuminate/validation 13.45.0, while newer majors need PHP 8.4+. Ratios shift a few percent between installed minors.
