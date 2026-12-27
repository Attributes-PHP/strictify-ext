<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration\Validate;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\Exceptions\ValidationException;
use Attributes\Strictify\Fields\Alias;
use Attributes\Strictify\Fields\Constraints\Size;
use Attributes\Strictify\Fields\Sequence;
use Attributes\Strictify\ModelConfigs;
use Attributes\Strictify\Type;
use RuntimeException;

use function Attributes\Strictify\validate;

describe('field preprocessing hooks', function () {
    it('splits a string before array type validation without mutating the payload', function () {
        $model = new class extends BaseModel {
            #[Sequence(Type::string)]
            public array $tags;

            protected function preprocessTags(mixed $value): mixed
            {
                return is_string($value) ? explode(',', $value) : $value;
            }
        };

        $payload = ['tags' => 'php,attributes,hooks'];
        $result = validate($payload, $model);

        expect($result->tags)->toBe(['php', 'attributes', 'hooks'])
            ->and($payload)
            ->toBe(['tags' => 'php,attributes,hooks']);
    });

    it('uses the PascalCase property name instead of the alias', function () {
        $model = new class extends BaseModel {
            #[Alias('labels')]
            public array $tag_list;

            protected function preprocessTagList(mixed $value): mixed
            {
                return is_string($value) ? explode(',', $value) : $value;
            }
        };

        $result = validate(['labels' => 'php,attributes'], $model);

        expect($result->tag_list)->toBe(['php', 'attributes']);
    });

    it('validates the transformed value and its array elements', function () {
        $model = new class extends BaseModel {
            #[Sequence(Type::int)]
            public array $values;

            protected function preprocessValues(mixed $value): mixed
            {
                return ['1', 2];
            }
        };

        try {
            validate(['values' => '1,2'], $model);
            expect(false)->toBeTrue('ValidationException expected');
        } catch (ValidationException $e) {
            expect($e->getErrors())->toHaveKey('values.0');
        }
    });

    it('runs constraints on the transformed value', function () {
        $model = new class extends BaseModel {
            #[Size(min: 3)]
            public string|array $tags;

            protected function preprocessTags(mixed $value): mixed
            {
                return is_string($value) ? explode(',', $value) : $value;
            }
        };

        expect(fn () => validate(['tags' => 'a,b'], $model))
            ->toThrow(ValidationException::class);
    });

    it('does not invoke the hook for a missing value with a default', function () {
        $model = new class extends BaseModel {
            public array $tags = ['default'];
            public bool $called = false;

            protected function preprocessTags(mixed $value): mixed
            {
                $this->called = true;

                return $value;
            }
        };

        $result = validate([], $model);

        expect($result->called)->toBeFalse()->and($result->tags)->toBe(['default']);
    });

    it('runs after string normalization', function () {
        $model = new
            #[ModelConfigs(stripWhitespace: true)]
            class extends BaseModel {
                public string $name;
                private ?string $received = null;

                protected function preprocessName(mixed $value): mixed
                {
                    $this->received = $value;

                    return $value;
                }

                public function received(): ?string
                {
                    return $this->received;
                }
            };

        validate(['name' => '  Andre  '], $model);

        expect($model->received())->toBe('Andre');
    });

    it('propagates exceptions from the hook', function () {
        $model = new class extends BaseModel {
            public array $tags;

            protected function preprocessTags(mixed $value): mixed
            {
                throw new RuntimeException('Preprocessing failed');
            }
        };

        expect(fn () => validate(['tags' => 'php,attributes'], $model))
            ->toThrow(RuntimeException::class, 'Preprocessing failed');
    });
});
