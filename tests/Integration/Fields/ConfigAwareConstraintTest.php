<?php

declare(strict_types=1);

namespace Attributes\Strictify\Tests\Integration\Fields;

use Attributes\Strictify\Configs;
use Attributes\Strictify\Fields\ConfigAwareConstraint;
use Attributes\Strictify\Fields\Constraint;
use ReflectionClass;
use ReflectionMethod;
use TypeError;

describe('ConfigAwareConstraint interface', function () {
    it('is registered and extends Constraint', function () {
        expect(interface_exists(ConfigAwareConstraint::class))->toBeTrue();

        $reflection = new ReflectionClass(ConfigAwareConstraint::class);
        expect($reflection->isInterface())->toBeTrue();
        expect(is_subclass_of(ConfigAwareConstraint::class, Constraint::class))->toBeTrue();
    });

    it('declares setConfigs(Configs): void', function () {
        $method = new ReflectionMethod(ConfigAwareConstraint::class, 'setConfigs');

        expect($method->isPublic())->toBeTrue();
        expect($method->getReturnType()->__toString())->toBe('void');
        expect($method->getNumberOfParameters())->toBe(1);
        expect($method->getNumberOfRequiredParameters())->toBe(1);

        $parameter = $method->getParameters()[0];
        expect($parameter->getName())->toBe('configs');
        expect($parameter->getType()->__toString())->toBe(Configs::class);
    });

    it('forces implementing classes to define all contract methods', function () {
        $class = new class implements ConfigAwareConstraint {
            public function setConfigs(Configs $configs): void {}

            public function validate(mixed $value): bool
            {
                return true;
            }

            public function message(): string
            {
                return 'no error';
            }
        };

        expect($class)->toBeInstanceOf(ConfigAwareConstraint::class);
        expect($class)->toBeInstanceOf(Constraint::class);

        $class->setConfigs(new Configs);
        expect($class->validate(null))->toBeTrue();
    });

    it('rejects a non-Configs argument to setConfigs', function () {
        $class = new class implements ConfigAwareConstraint {
            public function setConfigs(Configs $configs): void {}

            public function validate(mixed $value): bool
            {
                return true;
            }

            public function message(): string
            {
                return 'no error';
            }
        };

        expect(fn () => $class->setConfigs('not configs'))->toThrow(TypeError::class);
    });
});
