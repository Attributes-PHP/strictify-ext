---
title: "Changelog"
description: "Release notes for Strictify: new features, fixes and behavior changes, newest first."
---

# Changelog

All notable changes to Strictify are documented here, newest first. See the [installation section](https://github.com/Attributes-PHP/strictify-ext#installation) to install either flavor.

## Unreleased

### Added

- `Attributes\Strictify\ContainerInterface`: a new interface for dependency containers. `call()` now accepts any implementation in place of the built-in `Container`, which itself implements the interface — existing code keeps working unchanged.

- `Attributes\Strictify\TypeHintContainer`: a container that extends `Container` with the same definitions and, by default, resolves exactly like one — the definitions are looked up by id and the type hint is ignored. Its `get()` also receives a descriptor of the type arm being validated as an optional third argument `mixed $typeHint = null`, so a subclass can let the arm change which value is returned. The descriptor is a `Type` enum case for a builtin arm (`Type::int`, `Type::string`, `Type::array`, `Type::null`, ...) and the full-namespace class-name string for a class/interface/enum arm. For a `TypeHintContainer`, union hints are tried arm by arm in validation order: a simple type (`int $name`) is one call with `Type::int`; a union (`int|string $name`) calls `get($id, $reflection, Type::int)` first and `get($id, $reflection, Type::string)` when the first throws `NotFoundException`, the first arm served winning; an intersection (`A&B $name`) is a single call carrying an `Attributes\Strictify\Fields\Intersection` instance whose `->of` lists the member class names. The built-in `Container` and other `ContainerInterface` implementations keep the plain single-call behavior — the type-hint logic applies only to `TypeHintContainer` classes. A new `Type::array` case (private bit `1 << 29`, since `MAY_BE_ARRAY` is held by `Type::sequence`) serves as the plain-array descriptor.

  ```php
  use Attributes\Strictify\Type;
  use Attributes\Strictify\TypeHintContainer;

  $container = new class(['value' => 'default']) extends TypeHintContainer {
      public function get(string|int $id, \ReflectionParameter|\ReflectionProperty $reflection, mixed $typeHint = null): mixed
      {
          return match ($typeHint) {
              Type::int => 42,
              Type::string => 'hello',
              default => parent::get($id, $reflection, $typeHint),
          };
      }
  };

  call(fn (int $value): int => $value, [], $container);        // 42, one call with 'int'
  call(fn (int|string $v): int|string => $v, [], $container);  // 42, the 'int' arm is served first
  ```

- Dependency providers can throw `NotFoundException` from `resolve()` when they cannot provide a value. Strictify catches it and applies the declared default or required-value rule.

  ```php
  throw new NotFoundException('No value available');
  ```

- `#[NoSerialize]` omits a property from `toDict()` by default. The new fifth argument `includeNoSerialize` defaults to `false`. Pass `includeNoSerialize: true` to serialize marked properties, including in nested models and arrays.

  ```php
  $user->toDict();                     // marked properties are omitted
  $user->toDict(includeNoSerialize: true); // marked properties are included
  ```

- `BaseModel::toDict()` gains an `$includeUnset` parameter: `toDict(bool $includeSensitive = false, bool $useAlias = false, string $mode = 'json', bool $includeNulls = true, bool $includeNoSerialize = false, bool $includeUnset = true): array`. Set it to `false` to drop every property the payload omitted during `validate()` — those still holding their class default. The flag propagates into nested models. Dynamic properties from `extra: 'allow'` are always kept.

  ```php
  $user->toDict();                    // ['name' => 'John', 'nickname' => 'default']
  $user->toDict(includeUnset: false); // ['name' => 'John']
  ```

- `Attributes\Strictify\Fields\Dependency` lets an attribute provide a field value. `Constraint` is optional.

  ```php
  final class ResolvedValue implements Dependency {
      private string $fieldName;

      public function setFieldName(string $fieldName): void { $this->fieldName = $fieldName; }
      public function resolve(): mixed { return $this->fieldName; }
  }

  validate(['value' => 'payload'], $model); // payload wins, resolve() never runs
  validate([], $model);                     // resolve() provides the value
  ```

- `Dependency` requires `setFieldName(string $fieldName): void`. The engine calls it before `resolve()` with the resolved alias or field name.
- Implementations provide a public `resolve()` method returning `mixed`. Its signature is not declared, so required typed dependency parameters remain valid.
- The engine calls `resolve()` like a callable factory. Parameters resolve from the active dependencies as-is unless they are marked `#[Depends]`. The method's `#[CallConfigs]` controls argument validation.
- The payload always wins. `resolve()` runs only when the payload omits the key, exactly like a definition. The returned value still replaces the declared default. Native type validation runs on it. An attribute implementing both `Dependency` and `Constraint` runs `validate()` and `message()` against the field's value.

- `call()` takes a `$strict` argument that sets the strictness of the scalar parameters of the callable for one run. It defaults to `null`, which falls through to the next level. A `#[CallConfigs(strict:)]` of the callable always wins, so the argument only applies when the attribute leaves `strict` null or is absent. A `call()` nested in the run does not inherit the mode: it resolves its own, from its `$strict` argument, the `#[CallConfigs(strict:)]` of its callable and the `strict_types` of the file that writes it. Model parameters keep their own `#[ModelConfigs]` either way.

  ```php
  call(fn (int $amount): int => $amount, ['amount' => '100'], strict: false); // 100
  call(#[CallConfigs(strict: true)] fn (int $amount): int => $amount, ['amount' => '100'], strict: false); // ValidationException
  ```

- `#[Depends]` marks the parameter or `BaseModel` property that consumes a dependency. The definition it resolves must be a callable factory: `call()` invokes it and injects the result. A point without the marker takes the definition as it is, a closure included.

  ```php
  function ship(#[Depends] PDO $db) {}

  call('ship', [], ['db' => fn (): PDO => new PDO('pdo:sqlite::memory:')]); // $db = the PDO
  ```

  A marked property is built when the payload leaves the key out, and it reads its definition from a `Container` or from a definitions array. An unmarked property is only served by a `Container`, and the payload wins over both. The marker belongs to the consumer: `#[Depends]` on a function or method is a compile error. Only a public instance property is part of a model's schema, so a marker on a static, protected or private property does nothing.

- A factory declares the definitions it builds from as its parameters. Each parameter name is an id of the same `$dependencies`, so a service is wired without reaching into the container. An `#[Alias]` names the definition when the id is not a valid parameter name. A factory parameter receives its definition as it is unless it is marked `#[Depends]` as well, and a parameter the dependencies hold no definition for keeps its declared default.

  ```php
  $container = new Container([
      'dsn' => 'pdo:sqlite::memory:',
      'db' => fn (string $dsn): PDO => new PDO($dsn),
      'rows' => fn (#[Depends] PDO $db): array => $db->query('SELECT id FROM users')->fetchAll(),
  ]);

  call('ship', [], $container); // the 'rows' factory is handed the built PDO
  ```

  A required parameter without a definition is an `InvalidBaseModelException`, and a parameter taken by reference is rejected. The container is handed the `ReflectionParameter` of the factory parameter it resolves, so a subclass can route it with a marker of its own.

  A factory parameter declaring a `BaseModel` class hydrates an array definition into that model, through the same `validate()` flow a `call()` parameter goes through. Its errors carry the definition id as their prefix.

  ```php
  $definitions = [
      'post' => ['title' => 'Hello'],
      'name' => fn (Post $post): string => strtolower($post->title),
  ];

  call('slug', [], $definitions); // 'hello', from the hydrated Post
  ```

  Every other argument passes the type check of its parameter, under the `#[CallConfigs]` of the factory. Strict, the default, requires the declared type. Loose coerces a scalar. A mismatch is a `ValidationException` under the definition id, not an engine `TypeError`. A built value of a marked parameter is checked the same way.

  ```php
  $definitions = [
      'count' => '30',
      'double' => #[CallConfigs(strict: false)] fn (int $count): int => $count * 2,
  ];

  call('run', [], $definitions); // 60

  $strict = ['count' => '30', 'double' => fn (int $count): int => $count * 2];
  call('run', [], $strict); // ValidationException: ['count' => ['Must be integer']]
  ```

- `#[Depends]` takes a `useCache` flag, `false` by default. Every build files its value under the field name for the run, and a point carrying the flag reuses the filed value instead of calling the factory again. The flag belongs to the point, so an `#[Alias]` lets two consumers read one definition while only one of them caches it. A later top-level run builds again, since the value belongs to the run it was built in, and `Depends::cacheClear()` drops the filed values mid-run. A nested `call()` shares the file of the run it was called from, so a factory that calls `call()` itself still reads what its caller filed. `Depends::cacheScope(per: 'request')` widens the lifetime to the request: a later run reuses what an earlier one built, a model property included, until `cacheClear()` or the request end drops it. `per: 'run'` is the default, and an unknown value is a `ValueError`. Changing the scope drops the filed values, so the new lifetime starts from an empty file.

  ```php
  $container = new Container(['mailer' => fn (): Mailer => new Mailer()]);

  function ship(#[Depends(useCache: true)] Mailer $mailer) {}

  call('ship', [], $container);
  Depends::cacheClear(); // the next injection builds a new Mailer
  ```

- `Exceptions\InvalidDependencyException`: thrown when a point marked `#[Depends]` holds a definition it cannot build. The marker asks for a callable factory, so a plain value there is a wiring mistake. It extends `\Error` and implements `StrictifyThrowable`.

  ```php
  call('ship', [], ['mailer' => 'smtp']);
  // InvalidDependencyException: The #[Depends] parameter needs a callable factory for "mailer", string given.
  ```

- `Attributes\Strictify\Container`: the dependency source `call()` accepts in place of a plain array. It takes the definitions in its constructor, resolves a definition by field name or by position, hands it over as it is — the `#[Depends]` marker of the consumer asks for the build — and throws `NotFoundException` for a definition it does not have.

  ```php
  $container = new Container(['logger' => fn (): Logger => new Logger()]);

  call('ship', [], $container);
  ```

- `Container::get()` receives the declaration behind the id it resolves: a `ReflectionParameter` for a `call()` parameter, a `ReflectionProperty` for a model property. The signature is `get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed`. A subclass can read `$reflection->getAttributes()` and pick the definition from a marker such as `#[Inject('db')]` instead of the field name.

  ```php
  public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
  {
      foreach ($reflection->getAttributes(Inject::class) as $attribute) {
          $id = $attribute->newInstance()->id;
      }

      return parent::get($id, $reflection);
  }
  ```

- A model hydrated by `call()` resolves the properties its payload leaves empty from the `Container` of that call. The container is asked with the `ReflectionProperty` of the field, so a nested model or a service can hydrate without being part of the payload. The payload always wins, and the container applies for the whole run, nested models included.

  ```php
  class User extends BaseModel
  {
      public string $name;

      public Address $address;
  }

  call('register', ['user' => ['name' => 'Andre']], new Container(['address' => ['city' => 'Lisbon']]));
  // $user->address->city === 'Lisbon'
  ```

  `validate()` itself takes no container: the wiring belongs to the `call()` run.

- `Exceptions\NotFoundException`: a new exception class. `Container::get()` throws it when it holds no definition for the id. `call()` and `validate()` catch it to fall back to the declared default and then to their own `Field is required` / `Must be <class>` errors, so an absent definition never changes the shape of a payload. It extends `\Exception` and implements `StrictifyThrowable`.

### Changed

- **BC note:** `Container::has()` is removed. Missing lookups throw `NotFoundException`; Strictify catches it to apply defaults and required-value rules.

- **BC note:** `validate()` and `call()` no longer bypass PHP's readonly checks when writing model properties. A readonly property is initialized once, the way `unserialize()` hydrates, but a second write throws an `Error` instead of silently overwriting it.

  ```php
  class User extends BaseModel {
      public readonly int $id;
  }

  $user = new User();
  validate(['id' => 1], $user); // ok: initialized once
  validate(['id' => 2], $user); // Error: Cannot modify readonly property User::$id
  ```

- **BC note:** the `cache` flag of `#[Depends]` is renamed `useCache`, and the readonly property with it. A marker written `#[Depends(cache: true)]` no longer reads the filed values. A positional `#[Depends(true)]` is unaffected.

  ```php
  // before
  function ship(#[Depends(cache: true)] Mailer $mailer) {}
  // after
  function ship(#[Depends(useCache: true)] Mailer $mailer) {}
  ```

- `CallConfigs::isStrict()` and `ModelConfigs::isStrict()` always return a `bool`. An undeclared mode reports the one in force: the enclosing run, and the `strict_types` of the caller at the top, so a config-aware constraint never reads `null`.

- **BC note:** `call()` no longer writes a coerced or normalized value back into `$params`. The callable receives it, and the caller's array keeps what it passed. A literal with constant elements is a single array shared by every execution of the same expression, so writing into it handed the next call an already-coerced value.

  ```php
  $payload = ['age' => '30'];
  call(fn (int $age): int => $age, $payload, strict: false); // 30
  $payload; // ['age' => '30'], it used to become ['age' => 30]
  ```

- **BC note:** `validate()` no longer writes a coerced, normalized or hydrated value back into the payload array. The model receives it, and the caller's array keeps what it passed. This covers scalar coercions, string normalizations, enum and `DateTime` coercions, nested model hydration (the array entry used to be replaced by the model object) and element coercions inside `#[Sequence]` / `#[Dict]` arrays.

  ```php
  $payload = ['age' => '30', 'address' => ['city' => 'Lisbon']];
  validate($payload, $model); // loose mode
  $payload; // unchanged, it used to become ['age' => 30, 'address' => Address object]
  ```

- `ModelConfigs::$strict` is `?bool` and `null` by default. A model that declares nothing takes its mode from the run that validates it: the `$strict` argument of the `call()` that hydrates it when the model is a parameter of that call, then the `strict_types` of the file that started the run. `isStrict()` keeps reporting the mode in force.

  ```php
  class Draft extends BaseModel { public int $id; }

  #[ModelConfigs(strict: true)]
  class Post extends BaseModel { public int $id; }

  validate(['id' => '1'], new Post);                                        // ValidationException: the attribute wins
  validate(['id' => '1'], new Draft);                                       // follows the file's strict_types
  call(fn (Draft $draft) => $draft, ['draft' => ['id' => '1']], strict: true); // ValidationException: the call says so
  ```

  **BC note:** a model used to be strict whatever the file said. In a file without `declare(strict_types=1)` it now coerces where it used to report `Must be integer`. Declare `#[ModelConfigs(strict: true)]` to keep the rejection.

- A nullable model parameter of a `call()` target accepts a `null` payload instead of reporting `Must be <model class>`, and a model parameter with a declared default falls back to that default when no source fills it. A required model parameter with no source still reports `Must be <model class>`.

  ```php
  call(fn (?Post $post): ?Post => $post, ['post' => null]); // null
  call(fn (?Post $post = null): ?Post => $post, []);        // null, from the default
  call(fn (Post $post): ?Post => $post, ['post' => null]);  // ['post' => ['Must be Post']]
  ```

- **BC note:** `call()` no longer accepts an `ArrayAccess` as `$dependencies`; pass a `Container` instead. The third argument is now `array|Container`, so every array call keeps working. An `ArrayObject` or a custom `ArrayAccess` container throws a `TypeError`.

  ```php
  // before
  call('ship', [], new ArrayObject(['logger' => $logger]));

  // after
  call('ship', [], new Container(['logger' => $logger]));
  ```

  A container that used `offsetExists()`/`offsetGet()` implements `Container::get()`, which also receives the `ReflectionParameter` of the parameter being resolved.

- `BaseModel::toDict()` gains a `$includeNulls` parameter: `toDict(bool $includeSensitive = false, bool $useAlias = false, string $mode = 'json', bool $includeNulls = true): array`. Nulls are kept by default. Set it to `false` to drop every null field from the output. The flag propagates into nested models. Null array elements are always kept, so a list keeps its shape.

  ```php
  $user->toDict();                    // ['name' => 'John', 'nickname' => null]
  $user->toDict(includeNulls: false); // ['name' => 'John']
  ```

- `Attributes\Strictify\CallConfigs`: the options of a `call()` target, declared on the function, the method or the closure itself. It takes five options — `aliasGenerator`, `strToLower`, `strToUpper`, `stripWhitespace` and `strict`, the last one `?bool` and `null` by default — and applies each one to the parameters the way `ModelConfigs` applies it to the properties of a model: a parameter reads its key from the generated name, keeps its `#[Alias]` when it declares one, and hands over the normalized string. `extra` and `stopAtFirstError` describe a model payload as a whole and stay with `ModelConfigs`, so `#[CallConfigs(extra: 'forbid')]` reports `Unknown named parameter $extra`. `ModelConfigs` targets a class alone; a callable takes `CallConfigs`.

  ```php
  #[CallConfigs(stripWhitespace: true, strToLower: true)]
  function greet(string $name): string { return "Hello {$name}"; }

  call('greet', ['name' => '  ANDRE  ']); // Hello andre
  ```

- A scalar parameter of a `call()` target takes its mode from the first of three levels: the `#[CallConfigs(strict:)]` of the callable, the `$strict` argument of the call, then the `strict_types` of the file that calls `call()`. A `CallConfigs` that declares nothing leaves `strict` null, and the mode a level resolves to still reaches the config-aware constraints of a parameter through `isStrict()`.

  ```php
  #[CallConfigs(strict: false)]
  function withdraw(int $amount): int { return $amount; }

  call('withdraw', ['amount' => '100']); // 100, the attribute says so
  call('withdraw', ['amount' => '100'], strict: true); // 100, the attribute still wins
  ```

  A callable that declares no `strict` follows the argument, and then the file: a caller in a file with `declare(strict_types=1)` rejects `'100'` under `amount`, a caller without it coerces. **BC note:** a scalar parameter used to be strict by default whatever the file said, so a call from a file without `strict_types` now coerces where it used to report `Must be integer`. Pass `strict: true` to keep the rejection.

  ```php
  // in a file without declare(strict_types=1)
  call(fn (int $amount): int => $amount, ['amount' => '100']); // 100
  call(fn (int $amount): int => $amount, ['amount' => '100'], strict: true); // ValidationException
  ```

- `#[Sensitive]` is accepted on a parameter of a `call()` target, where it redacts like `#[\SensitiveParameter]`: `{value}` renders as `***` in a constraint message, and a missing value is reported positionally. Only `#[\SensitiveParameter]` reaches the stack trace, since the engine alone substitutes a `SensitiveParameterValue`.

  ```php
  function login(#[Sensitive] string $password): void {}

  call('login', [], []);
  // CallException: No value provided for parameter 1 of login().
  ```

- `call()` applies the constraint attributes declared on a parameter: built-in and userland constraints alike run on the value the parameter receives. A failure reports under the parameter's field name, the `#[Alias]` name included. The constraints reach every source of the value, and each leftover entry of a variadic parameter.

  ```php
  function withdraw(#[Positive] int $amount): int { return $amount; }

  call('withdraw', ['amount' => -5]);
  // ValidationException: ['amount' => ['Must be a positive number']]
  ```

- A constraint argument on a parameter that can never be satisfied throws `InvalidBaseModelException` naming the callable and the parameter, like the property of a model: `Attribute "..." on parameter $amount of withdraw(): ...`. A `#[\SensitiveParameter]` value renders as `***` in a constraint message.

- A union, intersection or DNF type hint reports every class arm that does not exist. The parameter fails before the callable runs, instead of passing the raw payload and letting the engine raise a `TypeError` on a library line. A nullable hint still accepts `null` and reports the missing class only for a non-null value.

  ```php
  function contact(UnknownA|UnknownB $contactUsData): void {}

  call('contact', [['email' => 'andre@example.com']]);
  // ValidationException: ['contactUsData' => [
  //     'The type hint class UnknownA of parameter $contactUsData of contact() does not exist.',
  //     'The type hint class UnknownB of parameter $contactUsData of contact() does not exist.',
  // ]]
  ```

- A union type hint with exactly one `BaseModel` arm hydrates it: an array payload fills that model, like a plain model parameter. A payload that belongs to another arm is passed through untouched.

  ```php
  function contact(Contact|Unknown $contactUsData): string { return $contactUsData->email; }

  call('contact', [['email' => 'andre@example.com']]); // andre@example.com
  ```

- `call()` resolves every parameter from `$params` first: the entry named after the parameter, then the positional entries in declaration order. A parameter with no `$params` entry takes a dependency named after it, then the next positional dependency. **BC note:** a `BaseModel` parameter used to hydrate from the whole `$params` array; it now reads the entry named after it or the next positional entry. A flat payload must be keyed by the parameter name, or wrapped in a list.

  ```php
  call('registerUser', ['user' => ['age' => 30, 'name' => 'Andre']]); // named
  call('registerUser', [['age' => 30, 'name' => 'Andre']]);          // positional
  ```

- A `BaseModel` parameter with no source at all reports the same type error as a source that is not an array: the parameter name maps to `Must be <model class>`.

  ```php
  call('registerUser', [], ['id' => 20]);
  // ValidationException: ['user' => ['Must be Attributes\Strictify\Tests\Integration\User']]
  ```

- A declared default fills a skipped parameter, and the arguments after it are passed by name. A variadic target receives the leftover positional entries of `$params` first, then those of `$dependencies`.
- `call()` honours `#[Alias]` on a parameter. The parameter reads its `$params` entry under the alias name. Its errors are reported under the alias too, for models and dependencies alike. **BC note:** an aliased parameter no longer answers to its own name. Model errors carry their field name as a prefix again, so `{"age": [...]}` becomes `{"user.age": [...]}`.

  ```php
  call('contact', ['form' => ['email' => 'andre@example.com']]);   // #[Alias('form')] Contact $contactUsData
  // ValidationException: ['form.email' => ['Must be ...']]
  ```

- A parameter whose type hint names a class that does not exist is reported as a field error. Such a hint can never be satisfied. The engine used to fail inside the call, on a library line.

  ```php
  call('contact', ['form' => ['email' => 'andre@example.com']]);
  // ValidationException: ['form' => ['The type hint class Unknown of parameter $contactUsData of contact() does not exist.']]
  ```

- `call()` hydrates a model parameter whose class the run has not loaded yet. The hint resolves with autoloading, so a model reached only through the classmap still fills in.
- `BaseConstraint` roots the two constraint kinds. `Constraint` extends it for a class the engine runs through `validate()`/`message()`, and `NativeConstraint` extends it for a built-in the extension implements in C. Both extend `Field`. `$constraint instanceof BaseConstraint` accepts every constraint; `NativeConstraint` alone narrows to the built-ins, so a userland class never matches it.

  ```php
  new Min(5) instanceof NativeConstraint; // true
  new Min(5) instanceof BaseConstraint;   // true
  ```

- `new ModelConfigs(...)` accepts the same seven options as the attribute, normalizes the two string options and rejects an unknown one with a `ValueError`. The getters return the normalized spelling, so `'SNAKE'` reports as `'snake'`.

- A native intersection hint now renders as `A&B` in an error message, with every member fully qualified in declaration order. A DNF hint renders as `null or A&B`; it used to say `mixed`.

- `toDict()` json mode returns a structure `json_encode()` accepts. A `JsonSerializable` value is asked for its own form and recursed, a `Stringable` becomes its string, and any other object is recursed through its public properties. `php` mode leaves all three untouched.

- `toDict()` json mode rejects `NAN`, `INF`, resources and closures with a `ValueError`, and both modes stop a cyclic object graph with `MaxDepthException` instead of exhausting the stack.

- `toDict()` includes the dynamic properties stored by `#[ModelConfigs(extra: 'allow')]`, under their own name and never through an alias or a `#[Sensitive]` mask. The dates of a list use the property's `#[DateTime]` format and timezone, and an immutable `DateTime` takes the declared timezone without the model's object being mutated.

- A class arm of a type hint resolves with autoloading, so a scalar coerces to an enum case even when no earlier code loaded that enum.

- A malformed declaration keeps the engine `TypeError`/`ValueError` it wraps as the previous exception of `InvalidBaseModelException`.

- `toDict()` gains a `$mode` argument: `'json'` (default) serializes `DateTimeInterface` values as strings and enums as their own value (backing value for backed enums, case name for pure enums); `'php'` returns both as-is. Any other value throws a `ValueError`. **BC note:** enum properties previously serialized as case objects; with the default `'json'` mode they now serialize as scalars — pass `mode: 'php'` to keep the old shape. The mode propagates into nested models and arrays.

  ```php
  $task->toDict();            // ['level' => 'high', 'due' => '2026-12-01T09:00:00+00:00']
  $task->toDict(mode: 'php'); // ['level' => Level::High, 'due' => DateTime ...]
  ```

- Enum-typed properties now coerce a scalar to the matching case in both strict and loose mode: the backing value for backed enums, the case name for pure enums. The same coercion applies to enum class arms inside `Sequence`, `Dict` and `Union` specs. A value with no matching case still fails with the allowed-cases error.

  ```php
  enum Level
  {
      case Low;
      case High;
  }

  class Task extends BaseModel
  {
      public Level $level;
  }

  $task = validate(['level' => 'Low'], new Task()); // Level::Low, strict or loose
  ```

- `CallException`: a new exception class. `call()` throws it when a required parameter has no dependency. It extends `\ArgumentCountError` and implements `StrictifyThrowable`. The message is `No value provided for parameter $x of f().` It replaces the previous plain `Error`, so `catch (StrictifyThrowable $e)` now covers the whole call path. Errors thrown inside the callable or inside a dependency container still propagate unwrapped.

  ```php
  function hello(string $name): string { return "Hi $name"; }

  try {
      call('hello', []);
  } catch (CallException $e) {
      // No value provided for parameter $name of hello().
  }
  ```

- New built-in constraints ported from Respect/Validation: `Email`, `Url`, `Domain`, `Ip` (optional `v4`/`v6`), `Iban`, `Isbn`, `CreditCard` (Luhn), `Version` (semver), `MacAddress`, `Alnum`/`Alpha` (optional extra characters), `Digit`, `Xdigit`, `Slug`, `Base64`, `Json`, `HexRgbColor`, `Even`, `Odd`, `Positive`, `Negative`, `PrimeNumber`, `ContainsAny`. Each has its own default message and translation key.

  ```php
  #[Email] public string $email;
  #[Ip(version: 'v4')] public string $ip;
  #[ContainsAny('admin', 'owner')] public array $roles;
  ```

- `#[Url(...)]` gains `$protocol` and `$domain` (`string|array|null`, default `null`). Both restrict the accepted URLs. Comparison is full and case-insensitive, with ports and userinfo ignored. `https:`, `https://` and `https` count as the same protocol. Rejections use two new keys: `urlProtocol` (`Must be a URL using an allowed protocol: {expected}`) and `urlDomain` (`Must be a URL on an allowed domain: {expected}`).

  ```php
  #[Url(protocol: 'https', domain: ['example.com', 'example.org'])]
  public string $homepage; // 'ftp://example.com' and 'https://evil.test' both fail
  ```

- `#[Email(...)]` gains `$domain` (`string|array|null`, default `null`). It restricts the part after the `@`, compared in full and case-insensitively. A rejection reports the new `emailDomain` key (`Must be an email address on an allowed domain: {expected}`).

  ```php
  #[Email(domain: 'example.com')] public string $email; // 'a@other.test' fails
  ```

- `#[Sequence(sorted: ...)]` gains `$sorted`. `'asc'`/`'ASC'` or `'desc'`/`'DESC'` sorts the validated values and renumbers the keys `0, 1, 2, ...`. The default `null` keeps the input order. It replaces the `Sorted` constraint, which is dropped.

  ```php
  #[Sequence(of: T_INT, sorted: 'asc')] public array $scores;
  // [3, 1, 2] -> [0 => 1, 1 => 2, 2 => 3]
  ```

- `#[Sequence(...)]` and `#[Dict(...)]` now enforce `$uniqueValues` (default `false`). With `uniqueValues: true`, a repeated element is rejected on the array property with the new `uniqueValues` key (`Must contain only unique values`). `Dict::__construct()` takes the flag as its third argument.

  ```php
  #[Sequence(of: T_STRING, uniqueValues: true)] public array $tags;
  // ['a', 'b'] passes, ['a', 'a'] fails
  ```

- New `Type::null` case and `T_NULL` constant (`MAY_BE_NULL`). It works as a `Union` arm, and is required when a nullable hint declares `#[Union(...)]`. It also works as a `Dict` key spec.
- `Dict` key specs now accept every PHP-castable key type: integer, string, float, boolean, null. Per [language.types.array](https://www.php.net/manual/en/language.types.array.php) the engine casts float and bool keys to int and null to `""`. Those arms therefore match the post-cast key.

  ```php
  #[Dict(key: T_INT | T_STRING | T_NULL, of: T_STRING)] public array $meta;
  // [2.0 => 'a'] becomes key 2, [null => 'a'] becomes key ""
  ```

- `BaseModel::toDict()` gains a `$useAlias` parameter: `toDict(bool $includeSensitive = false, bool $useAlias = false): array`. Output is keyed by the raw property names by default. Pass `useAlias: true` to key it by the resolved field names (`#[Alias]` and `aliasGenerator`, each nested model using its own generator). That output round-trips through `validate()`.

  ```php
  $user->toDict();               // ['name' => 'John']
  $user->toDict(useAlias: true); // ['user_name' => 'John']
  ```

- `#[ErrorMessage]` accepts every key of the default error catalog as a named argument: `required`, `type`, `alphaDash`, `between`, `min`, `max`, `sequenceKeys`, and so on. Each defaults to that key's message, so any per-property template can be overridden, constraint errors included. The `extra` key is discarded: extra inputs have no owning property and keep the translator or default message.

  ```php
  #[ErrorMessage(required: 'Name is mandatory', min: 'At least {expected}')]
  public string $name;
  ```

- Constraint attribute arguments are validated once per field compile. An argument that makes a constraint unsatisfiable or a no-op throws an `InvalidBaseModelException` naming the attribute, the model and the property. Covered: inverted or `NAN` numeric bounds, a negative or inverted `Size` range, an empty `In`/`StartsWith`/`EndsWith` list, an empty prefix or suffix, an empty `Email`/`Url` domain or protocol restriction, and a `Regex` pattern that does not compile (previously a PHP warning on every call).

  ```php
  #[Between(10, 5)] public int $age; // InvalidBaseModelException: inverted bounds
  ```

- Two alias mistakes now throw `InvalidBaseModelException`: an empty `#[Alias('')]`, and two properties resolving to the same input key. The second covers `#[Alias('id')]` on two properties, or a generator collapsing `$aB` and `$a_b` onto `a_b`. Each used to produce a field that could never be satisfied, or two fields that silently shadowed each other.

  ```php
  #[Alias('id')] public int $a;
  #[Alias('id')] public int $b; // InvalidBaseModelException
  ```

- New nesting depth guard. A payload nesting models more than 512 levels deep throws a catchable `MaxDepthException` (a new `\Error` subclass) instead of exhausting the C stack. Siblings do not add depth. The counter unwinds on every exit path, including a failing deep run.
- `validate()` and `call()` accept an `int $maxDepth` argument (default `512`) to override the nesting limit for one run. Raise it for legitimately deep payloads, or lower it to reject deep nesting earlier. A value below 1 throws a `ValueError`. The exception message reports the limit that fired.

  ```php
  validate($payload, new Tree(), maxDepth: 32);
  ```

- **BC note:** `ConfigAwareConstraint::setConfigs()` declares `ModelConfigs|CallConfigs $configs`. An implementation typed `ModelConfigs` alone no longer satisfies the interface.

- `ConfigAwareConstraint::setConfigs()` receives the configs of what the constraint is declared on: the `ModelConfigs` of the model for a property, and the `CallConfigs` of the callable for a `call()` parameter, so both paths read the options the same way.

- **BC note:** a scalar parameter of a `call()` target is strict by default, like a model: `'30'` no longer reaches an `int` parameter as `30`. Declare `#[CallConfigs(strict: false)]` on the callable to keep the coercion. The check covers `bool`, `int`, `float` and `string` hints, their unions included, and any payload the corresponding property could not take either.

  ```php
  call(fn (int $age) => $age, ['age' => '30']);
  // ValidationException: ['age' => ['Must be integer']]
  ```

- **BC note:** a parameter of a `call()` target left without a value is a field error, not a `CallException`. `call()` throws a `ValidationException` carrying the parameter under its field name, so one handler and one response shape cover a parameter whichever way it fails. The error uses the `required` catalogue key, so an `ErrorTranslator` translates it like every other error. A parameter with a declared default keeps its default. A `#[\SensitiveParameter]` keeps the `CallException` with its positionally worded message (`No value provided for parameter 2 of f().`), since a field name would disclose the parameter.

  ```php
  call(fn (int $id) => $id, []);
  // ValidationException: ['id' => ['Field is required']]
  ```

- **BC note:** a constraint now applies only to the type hints whose values it can check, else the model throws an `InvalidBaseModelException`: a pair that cannot overlap fails every input. String constraints take `string`, numeric constraints take `int`/`float`, `PrimeNumber` takes `int`, `Size`/`Contains`/`ContainsAny` take `string`/`array`, `DateTime` takes `string`/`array`/`object`, and `#[In(...)]` takes the types of its declared values. A hint only has to be able to produce an accepted type, so a union stays legal; `mixed`, untyped properties and userland constraints stay unchecked.

  ```php
  #[Uuid] public int $id;             // InvalidBaseModelException: can only be declared on string properties
  #[Max(10)] public string|int $code; // valid
  #[In(1, 2)] public float $ratio;    // InvalidBaseModelException: 1.0 !== 1
  ```

- **BC note:** an `#[Intersection(...)]` attribute now declares at least two classes or interfaces, else the model throws an `InvalidBaseModelException`: one member constrains nothing its own type does not. The rule covers the nested form too (`Sequence(of: new Intersection(...))`, `Dict(of: new Intersection(...))`) and reports the same `at least two types are required` reason as `#[Union(...)]`. The element spec is built once per property and cached, so the check costs nothing per element. Constructing the attribute in userland is unchanged.

  ```php
  #[Intersection(Countable::class)] public array $items;                     // InvalidBaseModelException
  #[Sequence(of: new Intersection(Countable::class))] public array $items;   // InvalidBaseModelException
  #[Intersection(Countable::class, Traversable::class)] public array $items; // valid
  ```

- **BC note:** a `#[Union(...)]` attribute now declares at least two types, else the model throws an `InvalidBaseModelException`. A bitmask arm counts one type per bit, so `T_BOOL | T_INT` is valid while a lone `T_INT` is not. Constructing the attribute in userland is unchanged.

  ```php
  #[Union(Type::int)] public mixed $value;      // InvalidBaseModelException
  #[Union(T_BOOL | T_INT)] public mixed $value; // valid
  ```

- **BC note:** a `#[Union(...)]` attribute declared directly on a property now coerces in loose mode, arm by arm in the order it declares, once no arm matches the value as it is. It used to accept exact matches only, so a loose model could reject a value an arm was able to take.

  ```php
  #[ModelConfigs(strict: false)]
  class Flag extends BaseModel
  {
      #[Union(Type::bool, Type::int)]
      public mixed $value;
  }

  validate(['value' => 1.5], new Flag())->value; // 1, used to fail
  ```

- **BC note:** a union of basic types coerces in the loose-mode order `int` → `float` → `string` → `bool`, so a numeric string is no longer taken by the boolean arm: `bool|int` reads `'1'` as `int(1)` instead of `bool(true)`. The same order picks the arms of a `#[Union]` bitmask argument and of a `Sequence`/`Dict` element spec. A `new Union(...)` argument list still follows the order it declares.

  ```php
  #[ModelConfigs(strict: false)]
  class Code extends BaseModel
  {
      public bool|int $code;
  }

  validate(['code' => '1'], new Code())->code;    // 1, was true
  validate(['code' => 'true'], new Code())->code; // true, unchanged
  ```

- **BC note:** a failed union hint lists its types in the loose-mode coercion order, `integer, float, string, boolean`, instead of `boolean` first. A `#[Union]` attribute keeps the arm order it declares. The `{expected}` placeholder carries either order, so a translator still applies.

  ```php
  public string|int|bool $value; // 'Must be integer, string or boolean'
  ```

- **BC note:** a coerced boolean or null becomes the string it stands for: `true` → `'true'`, `false` → `'false'`, `null` → `''`. Loose mode used to follow the engine, write `'1'` and `''`, and reject the null. A nullable hint keeps its null. The rule covers string elements of `Sequence`, `Dict` and `Union` specs too. An arm that also accepts an integer or a float still prefers the number for a boolean, so `int|string` reads `true` as `int(1)`.

  ```php
  #[ModelConfigs(strict: false)]
  class Flag extends BaseModel
  {
      public string $label;
  }

  validate(['label' => true], new Flag())->label;  // 'true', was '1'
  validate(['label' => null], new Flag())->label;  // '', used to fail
  ```

- `#[Ip('v4')]` and `#[Ip('v6')]` name the family in the error: `Must be a valid IPv4 address` and `Must be a valid IPv6 address`. A bare `#[Ip]` keeps `Must be a valid IP address`. The `ip` catalog key is unchanged: its template is now `Must be a valid {expected} address` and `{expected}` carries the family, so a translator or an `#[ErrorMessage(ip: ...)]` override still applies. **BC note:** code matching the old message on a versioned `Ip` must match the new one.

  ```php
  #[Ip('v4')] public string $address; // 'Must be a valid IPv4 address'
  ```

- Argument messages now render a boolean argument as `true`/`false` instead of `bool`, and a rejected `string|array|null` argument in PHP's canonical type order (`array|string|null`).
- **BC note:** the array type attribute errors name `Attributes\Strictify` where they used to say `Strictify`. The messages are now identical to the pure-PHP implementation's.
- **BC note:** the minimum PHP version is now 8.3. PHP 8.2 reached end of life on December 31, 2026, so `composer.json` requires `"php": "^8.3"` and the build checks in `config.m4` and `config.w32` reject older versions. Development dependencies were upgraded to the latest releases supporting PHP 8.3: `pestphp/pest` 4.7.8 (PHPUnit 12.5.33), `illuminate/validation` and `illuminate/translation` 13.44.1, `carthage-software/mago` 1.61.0, `phpbench/phpbench` 1.7.1 and the symfony 7.4.x patches.

  ```json
  "require": {
      "php": "^8.3"
  }
  ```

- **BC note:** the exception hierarchy now follows PHP's split between data and programming errors. `ValidationException` extends `\Exception`. `InvalidBaseModelException` and `MaxDepthException` extend `\Error`. `CallException` extends `\ArgumentCountError`. `BaseException` is removed. `Attributes\Strictify\Exceptions\StrictifyThrowable` is the new marker interface all four implement, so `catch (StrictifyThrowable $e)` replaces `catch (BaseException $e)`. A `catch (\Exception $e)` no longer swallows a malformed model.

  ```php
  use Attributes\Strictify\Exceptions\StrictifyThrowable;

  try {
      validate($payload, new User());
  } catch (StrictifyThrowable $e) {
      // ValidationException, InvalidBaseModelException, MaxDepthException or CallException
  }
  ```

- **BC note:** two run-time errors move from `ValueError` to `TypeError`, where PHP reports a wrong type or a wrong return value: an `ErrorTranslator` callable that returns something other than `?string`, and a non-string `#[ErrorMessage]` argument. `ErrorTranslator::set()` now uses the engine's wording for a non-callable argument.

  ```php
  ErrorTranslator::set('nope');
  // TypeError: Attributes\Strictify\ErrorTranslator::set(): Argument #1 ($translator)
  //   must be a valid callback, function "nope" not found or invalid function name
  ```

- The build declares `ext/date` as a dependency in `config.m4` and `config.w32`. The extension no longer checks for it at startup.

- **BC note:** error catalog keys are camelCase everywhere: the `#[ErrorMessage]` arguments and properties, and the key handed to `ErrorTranslator::set()` (`alphaDash`, `sequenceKeys`, `urlProtocol`, `uniqueValues`, ...). A translator registered under a snake_case key (`'sequence_keys'`) no longer matches.

  ```php
  ErrorTranslator::set(fn (?string $key, string $message): ?string => $key === 'sequenceKeys' ? 'Bad order' : null);
  ```

- **BC note:** a malformed model declaration now always throws `InvalidBaseModelException`, never a `ValueError` or `TypeError`. Covered: arguments rejected by a constructor signature (`#[Union(1.5)]`, `#[Min('fifteen')]`), unresolvable class arms, unsupported `Type` values, unsupported `Dict` key types, empty `Sequence`/`Dict` arguments, an invalid `Sequence(sorted:)`, a `DateTime` timezone argument, and the constraint argument rules above. Messages are unchanged; the rule just moved onto the extension's exception hierarchy, so `catch (StrictifyThrowable $e)` covers every malformed model. `ValueError` and `TypeError` remain for call arguments (`$maxDepth` below 1, the translator, `call()` dependencies) and for constructing an attribute object directly in userland.

  ```php
  #[Min('fifteen')] public int $age; // InvalidBaseModelException, not TypeError
  ```

- **BC note:** the `Attributes\Strictify` type constants are renamed with a `T_` prefix, so they no longer collide with PHP's reserved type-hint keywords: `T_BOOL`, `T_INT`, `T_FLOAT`, `T_STRING`, `T_SEQUENCE`, `T_DICT`, `T_OBJECT` (previously `bool`, `int`, `float`, `string`, `sequence`, `dict`, `object`). Update `use const` imports and attribute arguments.

  ```php
  #[Union(T_INT, T_STRING)] // was #[Union(int, string)]
  ```

- **BC note:** the `ErrorTranslator::set()` translator is now called as `fn (?string $key, string $message): ?string`. The first parameter is the stable key, `null` for custom `#[ErrorMessage]` values (whose text arrives as `$message`). The second is the default message template. Declare the first parameter nullable.
- **BC note:** `#[Union(...)]` on a union-typed property (e.g. `int|float`) must now repeat the native hint's type-hints exactly. A subset or an extra arm throws `InvalidBaseModelException` instead of narrowing or widening the accepted values. A nullable hint counts `null` as a type-hint, so a `?string` property with `#[Union(...)]` must include `T_NULL`.

  ```php
  #[Union(T_STRING, T_NULL)] public ?string $name; // ok
  #[Union(T_STRING)] public ?string $name;         // InvalidBaseModelException
  ```

- **BC note:** the default error-message translator moved off `ModelConfigs` onto the new final class `Attributes\Strictify\ErrorTranslator`: `ErrorTranslator::set(callable $translator): void` and `ErrorTranslator::get(): ?callable`. `ModelConfigs::setDefaultErrorMessages()`, `ModelConfigs::getDefaultErrorMessages()` and the static `$defaultErrorMessages` property were removed.
- **BC note:** plain `toDict()` on models that use `#[Alias]` or `aliasGenerator` now returns property-name keys, not alias keys. Pass `useAlias: true` for the previous behavior.

  ```php
  $user->toDict();               // ['name' => 'John']
  $user->toDict(useAlias: true); // ['user_name' => 'John']
  ```

- **BC note:** `#[ModelConfigs]` is now inherited **only via the class hierarchy** (parent classes). A nested model no longer inherits the enclosing model's configs: `aliasGenerator`, `strict`, `extra`, the string normalizations and `stopAtFirstError` each resolve per model class. This changes the expected input keys of nested models, and their keys in `toDict(useAlias: true)` output.

  ```php
  #[ModelConfigs(aliasGenerator: 'snake')]
  class Order extends BaseModel
  {
      public Customer $customer; // Customer keeps raw names unless it declares its own generator
  }
  ```

- **BC note:** `#[Sequence]` arrays now require **integer keys**. A string key reports `Must be integer` under that key's path. They are also **sequential by default**: keys must run `0, 1, 2, ...` in order, otherwise a `sequenceKeys` error is reported. Pass `sequential: false` to allow any integer keys, gaps included. String keys stay rejected.

  ```php
  #[Sequence(of: T_STRING)] public array $tags;
  // ['a', 'b']             ok
  // [1 => 'b', 0 => 'a']  sequenceKeys error
  // ['x' => 'a']          Must be integer

  #[Sequence(of: T_STRING, sequential: false)] public array $sparse;
  // [1 => 'b', 5 => 'a'] ok
  ```

- `ModelConfigs` option values are type-checked instead of cast. A `bool` option accepts only `true`/`false`; a `?string` option accepts only a string (at most 127 chars) or `null`. So `strict: 1` or `strToLower: 'yes'` throws `InvalidBaseModelException` instead of flipping a flag.

  ```php
  #[ModelConfigs(strict: 1)] // InvalidBaseModelException
  ```

- `#[Sequence(sorted: ...)]` rejects a value outside `'asc'`/`'desc'`/`null` (case-insensitive) with an `InvalidBaseModelException`, instead of silently leaving the array unsorted.

  ```php
  #[Sequence(of: T_INT, sorted: 'up')] // InvalidBaseModelException
  ```

- `#[Sequence]`/`#[Dict]`/`#[Intersection]` on a non-array-like property now throws `InvalidBaseModelException`. That covers `string`, `int` and `object` hints, and an intersection type without `array`. Previously the rule missed those hints and the attribute was ignored.

  ```php
  #[Sequence(of: T_INT)] public string $ids; // InvalidBaseModelException
  ```

- Validator fixes:
  - `MultipleOf(0.0)` accepts `0.0`, not only the integer `0`.
  - `DateTime` rejects a date that does not exist (`1994-02-30`, `2023-02-29`) instead of accepting the rolled-over date.
  - `Iban` accepts either letter case.
  - `Ulid` requires a first character in `0`-`7` (the 128-bit range).
  - `Email` requires a top-level domain of at least two characters, like `Domain`.
  - A `Regex` pattern containing a NUL byte is stored and matched in full.
- Constraints are skipped for an explicit `null`, exactly like a missing key.

  ```php
  #[Regex('/^\w+$/')] public ?string $name = null;
  validate(['name' => null], new User()); // passes
  ```

- Error messages render floats at full round-trip precision (`0.30000000000000004`, not `0.3`).
- `call()` names the parameter of an internal function in its `No value provided` messages.

## Recent history

### Changed

- `#[Sensitive]` properties are masked as `***` in debug output: `var_dump()`, `print_r()`, `debug_zval_dump()`, and models inside exception traces. Property access, `json_encode()`, `serialize()` etc. keep the real values.
- **BC note:** `ModelConfigs` `extra` now defaults to `null` and resolves per class. `'allow'` stores unknown keys as dynamic properties.
- **BC note:** a `null` `ModelConfigs` `extra` now resolves per nested model class at validation time.

### Added

- `call()` respects `#[\SensitiveParameter]` on target parameters. Missing dependencies are reported positionally, and stack traces redact the argument.
- New `#[Sensitive]` field attribute. `toDict()` omits it unless `includeSensitive: true`. The `{value}` error placeholder is redacted to `***`.
- New `ModelConfigs::getDefaultErrorMessages()` static getter.

See the [GitHub releases and pull requests](https://github.com/Attributes-PHP/strictify-ext/pulls?q=is%3Apr+is%3Amered) for the full history.
