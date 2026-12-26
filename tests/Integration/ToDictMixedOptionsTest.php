<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Alias;
use Attributes\Strictify\Fields\NoSerialize;
use Attributes\Strictify\Fields\Sensitive;
use DateTimeImmutable;

use function Attributes\Strictify\validate;

it('composes includeNulls with includeNoSerialize', function () {
    $model = new class extends BaseModel {
        public string $name = 'John';
        public ?string $nickname = null;

        #[NoSerialize]
        public ?string $internal = null;

        #[NoSerialize]
        public ?string $code = 'internal';
    };

    expect($model->toDict())->toBe(['name' => 'John', 'nickname' => null]);
    expect($model->toDict(includeNulls: false))->toBe(['name' => 'John']);
    expect($model->toDict(includeNoSerialize: true))->toBe([
        'name' => 'John',
        'nickname' => null,
        'internal' => null,
        'code' => 'internal',
    ]);
    expect($model->toDict(includeNulls: false, includeNoSerialize: true))->toBe([
        'name' => 'John',
        'code' => 'internal',
    ]);
});

it('composes all toDict options and preserves positional argument order', function () {
    $secret = str_repeat('x', 8);
    $model = new class extends BaseModel {
        #[Alias('display_name')]
        public string $name = 'John';

        #[Alias('internal_code')]
        #[NoSerialize]
        public string $internal = 'value';

        #[Alias('secret_value')]
        #[Sensitive]
        public string $secret;

        #[NoSerialize]
        public DateTimeImmutable $date;

        public ?string $nickname = null;
    };
    $model->secret = $secret;
    $model->date = new DateTimeImmutable('2024-01-02T03:04:05+00:00');

    $expected = [
        'display_name' => 'John',
        'internal_code' => 'value',
        'secret_value' => $secret,
        'date' => $model->date,
    ];

    expect($model->toDict(
        includeSensitive: true,
        useAlias: true,
        mode: 'php',
        includeNulls: false,
        includeNoSerialize: true,
    ))->toBe($expected);
    expect($model->toDict(true, true, 'php', false, true))->toBe($expected);
    expect($model->toDict(includeNoSerialize: true, mode: 'json'))->toBe([
        'name' => 'John',
        'internal' => 'value',
        'date' => '2024-01-02T03:04:05+00:00',
        'nickname' => null,
    ]);
});

it('propagates mixed options through nested models and arrays', function () {
    $inner = new MixedOptionsInnerModel;
    $model = new class extends BaseModel {
        public MixedOptionsInnerModel $inner;
        public array $items;
        public array $values = [null, 'x'];
        public ?string $nickname = null;
    };
    $model->inner = $inner;
    $model->items = [$inner];

    expect($model->toDict(includeNulls: false, includeNoSerialize: true, useAlias: true))->toBe([
        'inner' => ['display_label' => 'visible'],
        'items' => [['display_label' => 'visible']],
        'values' => [null, 'x'],
    ]);
    expect($model->toDict(includeNulls: true, includeNoSerialize: true, useAlias: true))->toBe([
        'inner' => ['display_label' => 'visible', 'note' => null, 'internal' => null],
        'items' => [['display_label' => 'visible', 'note' => null, 'internal' => null]],
        'values' => [null, 'x'],
        'nickname' => null,
    ]);
});

class MixedOptionsInnerModel extends BaseModel
{
    #[Alias('display_label')]
    public string $label = 'visible';

    public ?string $note = null;

    #[NoSerialize]
    public ?string $internal = null;
}

it('composes includeUnset with includeNoSerialize', function () {
    $model = new class extends BaseModel {
        public string $name = 'default';
        public string $city = 'unknown';

        #[NoSerialize]
        public string $internal = 'secret';
    };

    validate(['name' => 'John', 'internal' => 'value'], $model);

    // name was in the payload, city kept its default, internal is NoSerialize
    expect($model->toDict())->toBe(['name' => 'John', 'city' => 'unknown']);
    expect($model->toDict(includeUnset: false))->toBe(['name' => 'John']);
    expect($model->toDict(includeNoSerialize: true))->toBe([
        'name' => 'John',
        'city' => 'unknown',
        'internal' => 'value',
    ]);
    expect($model->toDict(includeUnset: false, includeNoSerialize: true))->toBe([
        'name' => 'John',
        'internal' => 'value',
    ]);
});

it('composes includeUnset with includeSensitive', function () {
    $secret = str_repeat('x', 8);
    $model = new class extends BaseModel {
        public string $name = 'default';
        public string $city = 'unknown';

        #[Sensitive]
        public string $password = 'changeme';
    };

    validate(['name' => 'John', 'password' => $secret], $model);

    expect($model->toDict())->toBe(['name' => 'John', 'city' => 'unknown']);
    expect($model->toDict(includeUnset: false))->toBe(['name' => 'John']);
    expect($model->toDict(includeSensitive: true))->toBe([
        'name' => 'John',
        'city' => 'unknown',
        'password' => $secret,
    ]);
    expect($model->toDict(includeUnset: false, includeSensitive: true))->toBe([
        'name' => 'John',
        'password' => $secret,
    ]);
});

it('composes all six toDict options together', function () {
    $secret = str_repeat('x', 8);
    $model = new class extends BaseModel {
        #[Alias('display_name')]
        public string $name = 'default';

        public string $city = 'unknown';

        #[Alias('secret_value')]
        #[Sensitive]
        public string $password = 'changeme';

        #[NoSerialize]
        public string $internal = 'secret';

        public ?string $nickname = null;
    };

    validate([
        'display_name' => 'John',
        'secret_value' => $secret,
        'internal' => 'value',
        'nickname' => null,
    ], $model);

    // Everything set except $city, which kept its default
    expect($model->toDict(
        includeSensitive: true,
        useAlias: true,
        mode: 'php',
        includeNulls: false,
        includeNoSerialize: true,
        includeUnset: false,
    ))->toBe([
        'display_name' => 'John',
        'secret_value' => $secret,
        'internal' => 'value',
    ]);

    // Same but includeUnset: true brings back the defaulted $city
    expect($model->toDict(
        includeSensitive: true,
        useAlias: true,
        mode: 'php',
        includeNulls: false,
        includeNoSerialize: true,
        includeUnset: true,
    ))->toBe([
        'display_name' => 'John',
        'city' => 'unknown',
        'secret_value' => $secret,
        'internal' => 'value',
    ]);

    // Positional order: sensitive, useAlias, mode, includeNulls, includeNoSerialize, includeUnset
    expect($model->toDict(true, true, 'php', false, true, false))->toBe([
        'display_name' => 'John',
        'secret_value' => $secret,
        'internal' => 'value',
    ]);
});

it('propagates includeUnset through nested models alongside other options', function () {
    $model = new class extends BaseModel {
        public MixedOptionsUnsetInner $inner;
        public string $name = 'default';
        public string $city = 'unknown';
    };

    validate(['inner' => ['display_label' => 'x'], 'name' => 'John'], $model);

    // Inner: label was set (via its alias), note kept its null default, internal is NoSerialize
    // Outer: name was set, city kept its default
    expect($model->toDict(includeUnset: false))->toBe([
        'inner' => ['label' => 'x'],
        'name' => 'John',
    ]);
    expect($model->toDict(includeUnset: false, includeNulls: false, includeNoSerialize: true, useAlias: true))->toBe([
        'inner' => ['display_label' => 'x'],
        'name' => 'John',
    ]);
    expect($model->toDict(includeUnset: true, includeNoSerialize: true))->toBe([
        'inner' => ['label' => 'x', 'note' => null, 'internal' => null],
        'name' => 'John',
        'city' => 'unknown',
    ]);
});

class MixedOptionsUnsetInner extends BaseModel
{
    #[Alias('display_label')]
    public string $label = 'default';

    public ?string $note = null;

    #[NoSerialize]
    public ?string $internal = null;
}
