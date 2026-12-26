<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Fields\Alias;
use Attributes\Strictify\Fields\NoSerialize;
use Attributes\Strictify\Fields\Sensitive;
use DateTimeImmutable;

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
