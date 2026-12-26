<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Alias;
use Attributes\Strictify\Fields\Field;
use Attributes\Strictify\Fields\NoSerialize;
use Attributes\Strictify\Fields\Sensitive;
use ReflectionClass;
use ReflectionMethod;

use function Attributes\Strictify\validate;

it('NoSerialize is a valid PHP attribute for class properties', function () {
    $model = new class {
        #[NoSerialize]
        public string $value;
    };

    $attributes = (new ReflectionClass($model))->getProperty('value')->getAttributes(NoSerialize::class);

    expect($attributes)->toHaveCount(1);
    expect($attributes[0]->newInstance())->toBeInstanceOf(NoSerialize::class);
    expect($attributes[0]->newInstance())->toBeInstanceOf(Field::class);
});

it('adds includeNoSerialize as the fifth toDict argument with a false default', function () {
    $parameters = (new ReflectionMethod(BaseModel::class, 'toDict'))->getParameters();

    expect($parameters[4]->getName())->toBe('includeNoSerialize');
    expect($parameters[4]->getDefaultValue())->toBeFalse();
});

it('omits NoSerialize values by default and includes them when includeNoSerialize is true', function () {
    $model = new class extends BaseModel {
        public string $name;

        #[NoSerialize]
        public string $internal;
    };

    validate(['name' => 'andre', 'internal' => 'value'], $model);

    expect($model->internal)->toBe('value');
    expect($model->toDict())->toBe(['name' => 'andre']);
    expect($model->toDict(includeNoSerialize: false))->toBe(['name' => 'andre']);
    expect($model->toDict(includeNoSerialize: true))->toBe(['name' => 'andre', 'internal' => 'value']);
    expect($model->toDict(false, false, 'json', true, true))->toBe(['name' => 'andre', 'internal' => 'value']);
});

it('composes NoSerialize properties with aliases', function () {
    $value = str_repeat('k', 16);
    $model = new class extends BaseModel {
        #[Alias('public_id')]
        #[NoSerialize]
        public string $apiKey;
    };

    validate(['public_id' => $value], $model);

    expect($model->toDict())->toBeEmpty();
    expect($model->toDict(includeNoSerialize: true))->toBe(['apiKey' => $value]);
    expect($model->toDict(includeNoSerialize: true, useAlias: true))->toBe(['public_id' => $value]);
});

it('propagates includeNoSerialize into nested models and arrays', function () {
    $token = str_repeat('t', 8);
    $inner = validate(['token' => $token, 'label' => 'visible'], new NoSerializeInnerModel);
    $model = new class extends BaseModel {
        public NoSerializeInnerModel $inner;
        public array $items;
    };
    $model->inner = $inner;
    $model->items = [$inner];

    expect($model->toDict())->toBe([
        'inner' => ['label' => 'visible'],
        'items' => [['label' => 'visible']],
    ]);
    expect($model->toDict(includeNoSerialize: true))->toBe([
        'inner' => ['token' => $token, 'label' => 'visible'],
        'items' => [['token' => $token, 'label' => 'visible']],
    ]);
});

it('keeps no-serialize and sensitive flags independent', function () {
    $value = str_repeat('x', 8);
    $model = new class extends BaseModel {
        #[NoSerialize]
        #[Sensitive]
        public string $value;
    };
    $model->value = $value;

    expect($model->toDict(includeSensitive: true))->toBeEmpty();
    expect($model->toDict(includeNoSerialize: true))->toBeEmpty();
    expect($model->toDict(includeNoSerialize: true, includeSensitive: true))->toBe(['value' => $value]);
});

class NoSerializeInnerModel extends BaseModel
{
    #[NoSerialize]
    public string $token;

    public string $label;
}
