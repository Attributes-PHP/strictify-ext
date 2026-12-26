<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Alias;
use Attributes\Strictify\Fields\Field;
use Attributes\Strictify\Fields\SkipSerialize;
use Attributes\Strictify\Fields\Sensitive;
use ReflectionClass;
use ReflectionMethod;

use function Attributes\Strictify\validate;

it('SkipSerialize is a valid PHP attribute for class properties', function () {
    $model = new class {
        #[SkipSerialize]
        public string $value;
    };

    $attributes = (new ReflectionClass($model))->getProperty('value')->getAttributes(SkipSerialize::class);

    expect($attributes)->toHaveCount(1);
    expect($attributes[0]->newInstance())->toBeInstanceOf(SkipSerialize::class);
    expect($attributes[0]->newInstance())->toBeInstanceOf(Field::class);
});

it('adds includeSkipped as the fifth toDict argument with a true default', function () {
    $parameters = (new ReflectionMethod(BaseModel::class, 'toDict'))->getParameters();

    expect($parameters[4]->getName())->toBe('includeSkipped');
    expect($parameters[4]->getDefaultValue())->toBeTrue();
});

it('omits skipped values by default and includes them when includeSkipped is false', function () {
    $model = new class extends BaseModel {
        public string $name;

        #[SkipSerialize]
        public string $internal;
    };

    validate(['name' => 'andre', 'internal' => 'value'], $model);

    expect($model->internal)->toBe('value');
    expect($model->toDict())->toBe(['name' => 'andre']);
    expect($model->toDict(includeSkipped: true))->toBe(['name' => 'andre']);
    expect($model->toDict(includeSkipped: false))->toBe(['name' => 'andre', 'internal' => 'value']);
    expect($model->toDict(false, false, 'json', true, false))->toBe(['name' => 'andre', 'internal' => 'value']);
});

it('composes skipped properties with aliases', function () {
    $value = str_repeat('k', 16);
    $model = new class extends BaseModel {
        #[Alias('public_id')]
        #[SkipSerialize]
        public string $apiKey;
    };

    validate(['public_id' => $value], $model);

    expect($model->toDict())->toBeEmpty();
    expect($model->toDict(includeSkipped: false))->toBe(['apiKey' => $value]);
    expect($model->toDict(includeSkipped: false, useAlias: true))->toBe(['public_id' => $value]);
});

it('propagates includeSkipped into nested models and arrays', function () {
    $inner = validate(['token' => 'token', 'label' => 'visible'], new SkipSerializeInnerModel);
    $model = new class extends BaseModel {
        public SkipSerializeInnerModel $inner;
        public array $items;
    };
    $model->inner = $inner;
    $model->items = [$inner];

    expect($model->toDict())->toBe([
        'inner' => ['label' => 'visible'],
        'items' => [['label' => 'visible']],
    ]);
    expect($model->toDict(includeSkipped: false))->toBe([
        'inner' => ['token' => 'token', 'label' => 'visible'],
        'items' => [['token' => 'token', 'label' => 'visible']],
    ]);
});

it('keeps skip-serialize and sensitive flags independent', function () {
    $value = str_repeat('x', 8);
    $model = new class extends BaseModel {
        #[SkipSerialize]
        #[Sensitive]
        public string $value;
    };
    $model->value = $value;

    expect($model->toDict(includeSkipped: false))->toBeEmpty();
    expect($model->toDict(includeSkipped: false, includeSensitive: true))->toBe(['value' => $value]);
});

class SkipSerializeInnerModel extends BaseModel
{
    #[SkipSerialize]
    public string $token;

    public string $label;
}
