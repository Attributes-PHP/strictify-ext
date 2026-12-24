<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration\Validate;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Sequence;
use Attributes\Strictify\ModelConfigs;
use Attributes\Strictify\Tests\Models\Enums\EnumStrTwoValues;
use Attributes\Strictify\Type;

use function Attributes\Strictify\validate;

describe('the payload of validate()', function () {
    it('leaves the array of the caller untouched by a coercion', function () {
        $model = new
            #[ModelConfigs(strict: false)]
            class extends BaseModel {
                public int $age;
            };

        $payload = ['age' => '30'];

        validate($payload, $model);
        expect($payload)->toBe(['age' => '30']);
    });

    it('leaves the array of the caller untouched by a normalization', function () {
        $model = new
            #[ModelConfigs(stripWhitespace: true)]
            class extends BaseModel {
                public string $name;
            };

        $payload = ['name' => '  Andre  '];

        validate($payload, $model);
        expect($payload)->toBe(['name' => '  Andre  ']);
    });

    it('leaves the array of the caller untouched by a bool coercion', function () {
        $model = new
            #[ModelConfigs(strict: false)]
            class extends BaseModel {
                public bool $active;
            };

        $payload = ['active' => 1];

        validate($payload, $model);
        expect($payload)->toBe(['active' => 1]);
    });

    it('leaves the array of the caller untouched by an enum coercion', function () {
        $model = new class extends BaseModel {
            public EnumStrTwoValues $status;
        };

        $payload = ['status' => 'one'];

        validate($payload, $model);
        expect($payload)->toBe(['status' => 'one']);
    });

    it('leaves the array of the caller untouched by a nested model hydration', function () {
        $model = new class extends BaseModel {
            public NestedAddress $address;
        };

        $payload = ['address' => ['city' => 'Lisbon']];

        validate($payload, $model);
        expect($payload)->toBe(['address' => ['city' => 'Lisbon']]);
    });

    it('leaves nested array elements untouched by a coercion', function () {
        $model = new
            #[ModelConfigs(strict: false)]
            class extends BaseModel {
                #[Sequence(Type::int)]
                public array $tags;
            };

        $payload = ['tags' => ['1', '2', '3']];

        validate($payload, $model);
        expect($payload)->toBe(['tags' => ['1', '2', '3']]);
    });

    it('leaves nested array elements untouched by a normalization', function () {
        $model = new
            #[ModelConfigs(stripWhitespace: true)]
            class extends BaseModel {
                #[Sequence(Type::string)]
                public array $names;
            };

        $payload = ['names' => ['  a  ', '  b  ']];

        validate($payload, $model);
        expect($payload)->toBe(['names' => ['  a  ', '  b  ']]);
    });

    it('keeps a shared array literal intact between two runs', function () {
        $literal = fn (): array => ['age' => '30'];

        $loose = new
            #[ModelConfigs(strict: false)]
            class extends BaseModel {
                public int $age;
            };

        validate($literal(), $loose);

        $strict = new class extends BaseModel {
            public int $age;
        };

        // The literal must still hold the string '30', so the strict run reports
        expect(fn () => validate($literal(), $strict))
            ->toThrow(\Attributes\Strictify\Exceptions\ValidationException::class);
    });
});

class NestedAddress extends BaseModel
{
    public string $city;
}
