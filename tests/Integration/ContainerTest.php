<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Container;
use Attributes\Strictify\ContainerInterface;
use Attributes\Strictify\Type;
use Attributes\Strictify\TypeHintContainer;
use Attributes\Strictify\Fields\Intersection;
use Attributes\Strictify\Exceptions\NotFoundException;
use Attributes\Strictify\Exceptions\ValidationException;
use ReflectionParameter;
use ReflectionProperty;
use stdClass;

use function Attributes\Strictify\call;

class ContainerAddress extends BaseModel
{
    public string $city;
}

class ContainerUser extends BaseModel
{
    public string $name;

    public string $role;

    public ContainerAddress $address;
}

function container_user(ContainerUser $user): ContainerUser
{
    return $user;
}

class ContainerUnionModel extends BaseModel
{
    public int|string $value;
}

function container_union_model(ContainerUnionModel $model): ContainerUnionModel
{
    return $model;
}

class ContainerPlainType
{
    public string $city = 'Lisbon';
}

class RecordingTypeHintContainer extends TypeHintContainer
{
    public array $calls = [];

    public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection, mixed $typeHint = null): mixed
    {
        $this->calls[] = $typeHint;

        return parent::get($id, $reflection, $typeHint);
    }
}

describe('container lookup', function () {
    it('resolves a definition by name', function () {
        $parameter = new ReflectionParameter(fn (string $value) => $value, 0);
        $container = new Container(['value' => 'from-container']);

        expect($container->get('value', $parameter))->toBe('from-container');
    });

    it('resolves a definition by position', function () {
        $parameter = new ReflectionParameter(fn (string $value) => $value, 0);
        $container = new Container([7]);

        expect($container->get(0, $parameter))->toBe(7);
    });

    it('hands a factory definition over as it is', function () {
        $parameter = new ReflectionParameter(fn (int $value) => $value, 0);
        $factory = fn (): int => 20;
        $container = new Container(['value' => $factory]);

        // The #[Depends] marker of the consumer asks for the build, not get()
        expect($container->get('value', $parameter))->toBe($factory);
    });

    it('hands over an untagged closure as the value itself', function () {
        $parameter = new ReflectionParameter(fn (stdClass $value) => $value, 0);
        $factory = fn (): int => 20;
        $container = new Container(['value' => $factory]);

        expect($container->get('value', $parameter))->toBe($factory);
    });

    it('returns a null definition as a value', function () {
        $parameter = new ReflectionParameter(fn (?string $value) => $value, 0);
        $container = new Container(['value' => null]);

        expect($container->get('value', $parameter))->toBeNull();
    });

    it('does not expose a has method', function () {
        expect(method_exists(Container::class, 'has'))->toBeFalse();
    });

    it('throws NotFoundException for a definition it does not hold', function () {
        $parameter = new ReflectionParameter(fn (string $value) => $value, 0);

        expect(fn () => (new Container)->get('value', $parameter))
            ->toThrow(NotFoundException::class, 'No definition for "value".');
    });

    it('throws NotFoundException for a missing position', function () {
        $parameter = new ReflectionParameter(fn (string $value) => $value, 0);

        expect(fn () => (new Container([7]))->get(1, $parameter))
            ->toThrow(NotFoundException::class, 'No definition for dependency 1.');
    });
});

describe('container as call() dependencies', function () {
    it('hands the parameter declaration to the container', function () {
        $container = new class(['id' => 7]) extends Container {
            public ?ReflectionParameter $seen = null;

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
            {
                if ($reflection instanceof ReflectionParameter) {
                    $this->seen = $reflection;
                }

                return parent::get($id, $reflection);
            }
        };

        $result = call(fn (int $id): int => $id, [], $container);

        expect($result)->toBe(7);
        expect($container->seen?->getName())->toBe('id');
    });

    it('falls back to the declared default when the container has no definition', function () {
        $result = call(fn (int $id = 99): int => $id, [], new Container);

        expect($result)->toBe(99);
    });

    it('uses the declared default when get throws NotFoundException', function () {
        $container = new class extends Container {
            public int $getCalls = 0;

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
            {
                $this->getCalls++;

                throw new NotFoundException('missing');
            }
        };

        $result = call(fn (int $id = 99): int => $id, [], $container);

        expect($result)->toBe(99)
            ->and($container->getCalls)->toBeGreaterThan(0);
    });

    it('reports a required parameter the container cannot resolve', function () {
        expect(fn () => call(fn (int $id): int => $id, [], new Container))
            ->toThrow(ValidationException::class, 'Invalid data');
    });
});

describe('container for nested model properties', function () {
    it('hydrates a nested model the payload leaves empty', function () {
        $container = new Container(['address' => ['city' => 'Lisbon']]);

        $user = call(container_user(...), [
            'user' => ['name' => 'Andre', 'role' => 'admin'],
        ], $container);

        expect($user->address->city)->toBe('Lisbon');
    });

    it('fills a scalar property the payload leaves empty', function () {
        $container = new Container(['role' => 'admin']);

        $user = call(container_user(...), [
            'user' => ['name' => 'Andre', 'address' => ['city' => 'Lisbon']],
        ], $container);

        expect($user->role)->toBe('admin');
    });

    it('keeps the payload value over the container definition', function () {
        $container = new Container([
            'role' => 'admin',
            'address' => ['city' => 'Porto'],
        ]);

        $user = call(container_user(...), [
            'user' => [
                'name' => 'Andre',
                'role' => 'member',
                'address' => ['city' => 'Lisbon'],
            ],
        ], $container);

        expect($user->role)->toBe('member');
        expect($user->address->city)->toBe('Lisbon');
    });

    it('hands the property declaration to the container', function () {
        $container = new class(['address' => ['city' => 'Lisbon']]) extends Container {
            public ?ReflectionProperty $seen = null;

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
            {
                if ($reflection instanceof ReflectionProperty) {
                    $this->seen = $reflection;
                }

                return parent::get($id, $reflection);
            }
        };

        call(container_user(...), [
            'user' => ['name' => 'Andre', 'role' => 'admin'],
        ], $container);

        expect($container->seen?->getName())->toBe('address');
        expect($container->seen?->getDeclaringClass()->getName())->toBe(ContainerUser::class);
    });

    it('reports a property the container cannot resolve', function () {
        try {
            call(container_user(...), [
                'user' => ['name' => 'Andre', 'address' => ['city' => 'Lisbon']],
            ], new Container);
            expect(false)->toBeTrue('expected a ValidationException');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toBe([
                'user.role' => ['Field is required'],
            ]);
        }
    });

    it('leaves validate() without a container argument', function () {
        expect((new \ReflectionFunction('Attributes\\Strictify\\validate'))->getNumberOfParameters())->toBe(3);
    });
});

describe('ContainerInterface', function () {
    it('is implemented by the built-in Container', function () {
        expect(new Container)->toBeInstanceOf(ContainerInterface::class);
    });

    it('accepts a custom ContainerInterface implementation in call()', function () {
        $container = new class implements ContainerInterface {
            public array $calls = [];

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
            {
                $this->calls[] = $id;

                return match ($id) {
                    'name' => 'from-custom-container',
                    default => throw new NotFoundException("No definition for \"{$id}\"."),
                };
            }
        };

        $result = call(fn (string $name): string => $name, [], $container);

        expect($result)->toBe('from-custom-container')
            ->and($container->calls)->toBe(['name']);
    });

    it('accepts a custom ContainerInterface implementation for model properties', function () {
        $container = new class implements ContainerInterface {
            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
            {
                return match ($id) {
                    'role' => 'admin',
                    'address' => ['city' => 'Lisbon'],
                    default => throw new NotFoundException("No definition for \"{$id}\"."),
                };
            }
        };

        $user = call(container_user(...), [
            'user' => ['name' => 'Andre'],
        ], $container);

        expect($user->role)->toBe('admin')
            ->and($user->address->city)->toBe('Lisbon');
    });

    it('rejects a value that is neither an array nor a ContainerInterface', function () {
        expect(fn () => call(fn (string $name): string => $name, [], new stdClass))
            ->toThrow(\TypeError::class, 'must be of type array|Attributes\Strictify\ContainerInterface');
    });

    it('resolves like the Container by default, looking up by id', function () {
        $container = new TypeHintContainer(['value' => 42]);

        $result = call(fn (int $value): int => $value, [], $container);

        expect($result)->toBe(42);
    });

    it('is a Container and a ContainerInterface', function () {
        expect(new TypeHintContainer)->toBeInstanceOf(Container::class)
            ->and(new TypeHintContainer)->toBeInstanceOf(ContainerInterface::class);
    });

    it('hands the Type case of the arm to a subclass as the third get() argument', function () {
        $container = new RecordingTypeHintContainer(['value' => 42]);

        $result = call(fn (int $value): int => $value, [], $container);

        expect($result)->toBe(42)
            ->and($container->calls)->toBe([Type::int]);
    });

    it('hands the full class name for a single class type-hint', function () {
        $container = new RecordingTypeHintContainer(['value' => new ContainerPlainType]);

        $result = call(fn (ContainerPlainType $value): string => $value->city, [], $container);

        expect($result)->toBe('Lisbon')
            ->and($container->calls)->toBe([ContainerPlainType::class]);
    });

    it('hands Type::array for a plain array type-hint', function () {
        $container = new RecordingTypeHintContainer(['value' => [1, 2]]);

        $result = call(fn (array $value): int => count($value), [], $container);

        expect($result)->toBe(2)
            ->and($container->calls)->toBe([Type::array]);
    });

    it('hands Type::null for the null arm of a nullable type-hint', function () {
        $container = new class(['value' => null]) extends TypeHintContainer {
            public array $calls = [];

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection, mixed $typeHint = null): mixed
            {
                $this->calls[] = $typeHint;

                if ($typeHint === Type::int) {
                    throw new NotFoundException('No int definition.');
                }

                return parent::get($id, $reflection, $typeHint);
            }
        };

        $result = call(fn (?int $value = 99): ?int => $value, [], $container);

        expect($result)->toBeNull()
            ->and($container->calls)->toBe([Type::int, Type::null]);
    });

    it('lets a subclass serve a different value per arm of a union', function () {
        $container = new class extends TypeHintContainer {
            public array $calls = [];

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection, mixed $typeHint = null): mixed
            {
                $this->calls[] = $typeHint;

                return match ($typeHint) {
                    Type::int => 42,
                    Type::string => 'hello',
                    default => parent::get($id, $reflection, $typeHint),
                };
            }
        };

        $result = call(fn (int|string $value): int|string => $value, [], $container);

        expect($result)->toBe(42)
            ->and($container->calls)->toBe([Type::int]);
    });

    it('tries the next arm when a subclass cannot serve the current one', function () {
        $container = new class(['value' => 'from-string-arm']) extends TypeHintContainer {
            public array $calls = [];

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection, mixed $typeHint = null): mixed
            {
                $this->calls[] = $typeHint;

                if ($typeHint === Type::int) {
                    throw new NotFoundException('No int definition.');
                }

                return parent::get($id, $reflection, $typeHint);
            }
        };

        $result = call(fn (int|string $value): string => (string) $value, [], $container);

        expect($result)->toBe('from-string-arm')
            ->and($container->calls)->toBe([Type::int, Type::string]);
    });

    it('calls a TypeHintContainer once with an Intersection instance for an intersection', function () {
        $container = new RecordingTypeHintContainer([
            'value' => new class implements \Countable, \IteratorAggregate {
                public function count(): int
                {
                    return 0;
                }

                public function getIterator(): \Traversable
                {
                    return new \ArrayIterator([]);
                }
            },
        ]);

        $result = call(fn (\Countable&\IteratorAggregate $value): int => $value->count(), [], $container);

        expect($result)->toBe(0)
            ->and($container->calls)->toHaveCount(1)
            ->and($container->calls[0])->toBeInstanceOf(Intersection::class)
            ->and($container->calls[0]->of)->toBe([\Countable::class, \IteratorAggregate::class]);
    });

    it('tries each arm of a union for a model property', function () {
        $container = new class(['value' => 'from-string-arm']) extends TypeHintContainer {
            public array $calls = [];

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection, mixed $typeHint = null): mixed
            {
                $this->calls[] = $typeHint;

                if ($typeHint === Type::int) {
                    throw new NotFoundException('No int definition.');
                }

                return parent::get($id, $reflection, $typeHint);
            }
        };

        $model = call(container_union_model(...), ['model' => []], $container);

        expect($model->value)->toBe('from-string-arm')
            ->and($container->calls)->toBe([Type::int, Type::string]);
    });

    it('keeps a plain Container on a single call for a union, without type context', function () {
        $container = new class(['value' => 'plain']) extends Container {
            public int $calls = 0;

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
            {
                $this->calls++;

                return parent::get($id, $reflection);
            }
        };

        $result = call(fn (int|string $value): string => (string) $value, [], $container);

        expect($result)->toBe('plain')
            ->and($container->calls)->toBe(1);
    });

    it('keeps a two-parameter ContainerInterface implementation on a single plain call for a union', function () {
        $container = new class implements ContainerInterface {
            public int $calls = 0;

            public function get(string|int $id, ReflectionParameter|ReflectionProperty $reflection): mixed
            {
                $this->calls++;

                return 'plain';
            }
        };

        $result = call(fn (int|string $value): string => (string) $value, [], $container);

        expect($result)->toBe('plain')
            ->and($container->calls)->toBe(1);
    });

    it('falls back to the field-error rule when a TypeHintContainer lacks the id', function () {
        expect(fn () => call(fn (int $value): int => $value, [], new TypeHintContainer))
            ->toThrow(ValidationException::class, 'Invalid data');
    });
});
