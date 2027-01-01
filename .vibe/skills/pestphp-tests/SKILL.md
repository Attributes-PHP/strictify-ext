---
name: pestphp-tests
description: Write or review Pest tests in this repository. Load when adding tests, refactoring test structure, or when test code feels hard to review. The goal is tests that are easy and fast to review: short, self-contained bodies with inline anonymous models, dataset-driven inputs via ->with(), exact error assertions, and helpers only when they make review easier rather than hiding the logic under test.
---

# PestPHP tests

The goal of this skill is to create tests that are easy and fast to review.
The perfect test is short and contains all the context the reviewer needs —
no constant scrolling up and down, no shifting between files to chase helper
logic. Perfection is not always possible, but it is the end goal: strive for
tests that are easy to review.

This does **not** mean helpers are banned. A helper earns its place when it
makes the test easier to review: short, obvious at a glance, and extracting
logic that is not relevant to what the test verifies. Judge every helper by
one question: does reading this test require opening that helper, and is
what's inside worth the trip?

## Project conventions

- Integration tests live in `tests/Integration/`, namespaced
  `Attributes\Strictify\Tests\Integration\...` mirroring the directory;
  subdirectories (`Constraints/`, `Validate/`, `Fields/`, ...) group a feature
  area.
- File layout: `<?php`, `declare(strict_types=1);`, namespace, explicit
  imports (`use function Attributes\Strictify\validate;`).
- `tests/Integration/Pest.php` tags everything in `Integration/` with the
  `integration` group and defines `TESTS_RUNNING` — no per-file setup needed.
- Tests run against the compiled C extension. `task test:integration`
  rebuilds, then runs Pest over `tests/Integration` and `tests/Docs`. To run
  one file:
  `php -d extension=$PWD/modules/attributes_strictify.so vendor/bin/pest tests/Integration/Constraints/IpTest.php`
  — rebuild with `task build` first when C sources changed.
- Lint and format the PHP tests with mago: `task test:lint`, `task format`.
  Always run both, plus the tests, before committing.
- Shared datasets live in `tests/Integration/Datasets/*.php`
  (`dataset('valid ipv4', [...])`), consumed with `->with('valid ipv4')`.
  Shared fixture models live in `tests/Integration/Models/` — only for models
  several files genuinely share.
- `tests/Docs/DocExamplesTest.php` executes the `// doctest: run` and
  `// doctest: expect-throw` blocks of `docs/`: documentation examples are
  tests too, keep them self-contained.
- C unit tests (Ceedling) live in `tests/Unit/`, run with `task test:unit` —
  a separate suite, not Pest.

## Core principles

### 1. Self-contained tests: inline models, no shared fixtures

Each test declares its own minimal model — an anonymous class with the one
property under test — directly in the test body:

```php
it('accepts valid IPv4 boundary values', function (string $value) {
    $model = new class extends BaseModel {
        #[Ip]
        public mixed $value;
    };

    expect(validate(['value' => $value], $model)->value)->toBe($value);
})->with('valid ipv4');
```

Never build a giant shared fixture class with dozens of properties: it
couples unrelated tests, and the attribute under test ends up far away from
the code that exercises it. `tests/Integration/Models/` is for models several
files genuinely share (the enum fixtures), not a dumping ground.

### 2. Assert the exact error, not just the throw

A `ValidationException` carries the contract: field => messages. Assert the
whole array, so a wording or field change fails the test deliberately:

```php
try {
    validate(['value' => $value], $model);
    expect(false)->toBeTrue('expected a ValidationException');
} catch (ValidationException $e) {
    expect($e->getErrors())->toBe(['value' => ['Must be a valid IP address']]);
}
```

For construction-time errors, `->throws(ValueError::class, '...')` states the
expectation in one line.

### 3. Dataset-driven inputs with `->with()`

One test per input, named by the dataset value. Inline datasets carry a
comment per input explaining why it belongs (boundary, invalid, regression):

```php
})->with([
    '1.2.3.a', // non-digit in the last part
    'hello',
    42,
]);
```

Move a dataset to `tests/Integration/Datasets/` when several files use it.
Cover both sides: valid, invalid, and boundary values (empty string, min/max
edges, case variations).

**Array inputs need double wrapping** so Pest passes the array as one
argument instead of spreading it:

```php
->with([[['x']], [['x', 'y']], [[]]])   // each entry: [ <the array input> ]
```

A single-input test needs no dataset — don't wrap one value in `->with()`
just for uniformity.

### 4. Check the premise before the behavior

When a test relies on engine semantics — strict_types coercion, a loose
caller file — assert the premise first, so a failure says which side broke:

```php
// The premise: a direct call from this file is strict
expect(fn () => $strict('yes'))->toThrow(TypeError::class);

expect(call($loose, ['flag' => 'yes']))->toBeTrue();
```

### 5. Extract boilerplate, never logic

A helper is good when reviewing it is trivial and the test body stays focused
on the verification. `all_case_combinations()` in `tests/Integration/helpers.php`
is the model example: pure input generation, same in every test, obvious at a
glance. Helpers that encapsulate the **verification logic** fail the bar:
they force the reviewer to trust code they cannot see, and reviewing them
means leaving the test.

### 6. Name tests for the reviewer

The test name is the first thing read in a failure report. State the
behavior: `rejects invalid IPv4 values` beats `test ip`. Dataset keys add the
input context, so a failure reads like a bug report: `rejects invalid IPv4
values with ("1.2.3.04")`.

## Examples

### Plain test: no helpers needed

Not every test needs a dataset or a helper. When the body is already short
and complete, add nothing:

```php
it('toDict returns public properties as array', function () {
    $model = new class extends BaseModel {
        public string $name;
        public int $age;
    };

    validate(['name' => 'John', 'age' => 30], $model);
    expect($model->toDict())->toBe(['name' => 'John', 'age' => 30]);
});
```

Arrange, act, assert — all visible in four lines. This is the minimal end of
the spectrum; the principles above scale up from here only when needed.

### Before / after: refactoring for reviewability

**Before — hard to review:**

```php
class ConstraintFixture extends BaseModel   // shared fixture, 15 properties
{
    #[Ip] public mixed $value;
    #[Email] public mixed $email;
    // ... 13 more
}

function assertRejects(BaseModel $model, array $payload): void
{
    // hides the try/catch and the exact error expectation
}

it('constraints', function () {
    assertRejects(new ConstraintFixture(), ['value' => '999.1.1.1']);
    // ... several unrelated constraints in one test
});
```

Why it fails the prime directive:

- The attribute under test lives in a shared fixture, far from the assertion.
- `assertRejects()` hides both the input and the expected error; reviewing it
  means leaving the test.
- One test covers several unrelated constraints, so a failure doesn't say
  which constraint broke.

**After — easy to review:**

```php
it('rejects invalid IPv4 values', function (string $value) {
    $model = new class extends BaseModel {
        #[Ip]
        public mixed $value;
    };

    try {
        validate(['value' => $value], $model);
        expect(false)->toBeTrue('expected a ValidationException');
    } catch (ValidationException $e) {
        expect($e->getErrors())->toBe(['value' => ['Must be a valid IP address']]);
    }
})->with('invalid ipv4');
```

Every principle is visible in a few lines: the model is declared inline
(principle 1), the exact error is asserted (2), each input is its own named
case (3), and the name states the behavior (6).

## Review checklist

Before submitting a test, verify:

- [ ] The body shows **what** is verified, not just **that** something is
- [ ] The model under test is declared inline, next to the assertion
- [ ] Errors are asserted exactly (`getErrors()` array or `->throws()`)
- [ ] Inputs cover valid, invalid, and boundary values
- [ ] Every helper is short enough to review at a glance — or inline it
- [ ] The test name states the behavior, so a failure reads like a bug report
- [ ] `task test:integration`, `task test:lint` and `task format` all pass

## Gotchas

- **Stale extension**: the tests exercise the compiled `.so`/`.dll`. After
  changing C sources, rebuild (`task build`) before running Pest by hand —
  `task test:integration` does it for you. A stale build tests old behavior.
- **Loose-mode callers**: a test file declares `strict_types=1`, so loose
  coercion cannot be tested inline. Put the caller in a file without the
  declaration (see `tests/Integration/StrictTypes/loose_caller.php`) and
  `require_once` it.
- **Error messages are the contract**: exact `getErrors()` assertions break
  when wording changes. That is intended — update the test together with the
  behavior change, never weaken the assertion to make it pass.
- **Docs doctests**: `// doctest: run` blocks execute in their own PHP process
  with the extension loaded; keep them self-contained. Blocks without a
  marker are illustrative fragments and skipped.
- **Shared state**: avoid static properties or singletons that leak between
  tests.

## Constraint test template

The standard shape for a constraint test in this repo:

```php
describe('Ip constraint', function () {
    it('accepts valid values', function (string $value) {
        $model = new class extends BaseModel {
            #[Ip]
            public mixed $value;
        };

        expect(validate(['value' => $value], $model)->value)->toBe($value);
    })->with('valid ipv4');

    it('rejects invalid values with the exact error', function (string $value) {
        $model = new class extends BaseModel {
            #[Ip]
            public mixed $value;
        };

        try {
            validate(['value' => $value], $model);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe(['value' => ['Must be a valid IP address']]);
        }
    })->with('invalid ipv4');
});
```

Reference implementations: `tests/Integration/Constraints/IpTest.php`
(datasets, exact errors), `tests/Integration/StrictTypesTest.php` (premise
checks, loose-caller file), `tests/Integration/Datasets/Constraints.php`
(named datasets).
