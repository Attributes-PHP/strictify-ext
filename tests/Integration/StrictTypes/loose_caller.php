<?php

// Deliberately no declare(strict_types=1): these callers exercise call() and
// validate() from a file that omits it, the counterpart of the test file.

namespace Attributes\Strictify\Tests\Integration\StrictTypes;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\CallConfigs;
use Attributes\Strictify\ModelConfigs;

use function Attributes\Strictify\call;
use function Attributes\Strictify\validate;

// The engine's own call from this file coerces, so the tests can prove the
// fixture really omits strict_types
function direct_bool_flag(): bool
{
    // @mago-ignore lint:no-boolean-flag-parameter
    $flag = fn (bool $flag): bool => $flag;

    return $flag('yes');
}

// No #[CallConfigs] and no $strict: the file omits strict_types, so call()
// coerces like the engine does for a direct call from here
function call_bool_flag(): bool
{
    // @mago-ignore lint:no-boolean-flag-parameter
    return call(fn (bool $flag): bool => $flag, ['flag' => 'yes']);
}

// The $strict argument wins over the file
function call_strict_bool_flag(): bool
{
    // @mago-ignore lint:no-boolean-flag-parameter
    return call(fn (bool $flag): bool => $flag, ['flag' => 'yes'], strict: true);
}

function call_loose_bool_flag(): bool
{
    // @mago-ignore lint:no-boolean-flag-parameter
    return call(#[CallConfigs(strict: false)] fn (bool $flag): bool => $flag, ['flag' => 'yes']);
}

// A nested call stands on its own: this file omits strict_types, so the inner
// call coerces even though the run around it passes strict: true
function call_nested_bool_flag(): bool
{
    // @mago-ignore lint:no-boolean-flag-parameter
    $nested = fn (bool $flag): bool => $flag;

    return call(fn (): bool => call($nested, ['flag' => 'yes']), [], strict: true);
}

function call_loose_nested_bool_flag(): bool
{
    // @mago-ignore lint:no-boolean-flag-parameter
    $nested = fn (bool $flag): bool => $flag;

    return call(fn (): bool => call($nested, ['flag' => 'yes']), []);
}

function validate_bool_flag(BaseModel $model): bool
{
    return validate(['flag' => 'yes'], $model)->flag;
}

// validate() starts a run of its own, so it publishes the mode of the file it
// is called from instead of keeping the enclosing one
function validate_inside_call(BaseModel $model): bool
{
    return call(static fn (): bool => validate(['flag' => 'yes'], $model)->flag, [], strict: true);
}

// The models a call() hydrates follow the run: this file omits strict_types,
// so a model that declares no #[ModelConfigs] is loose here unless the call
// says otherwise
class LooseCallerOpenModel extends BaseModel
{
    public bool $flag;
}

#[ModelConfigs(strict: false)]
class LooseCallerLooseModel extends BaseModel
{
    public bool $flag;
}

#[ModelConfigs(strict: true)]
class LooseCallerStrictModel extends BaseModel
{
    public bool $flag;
}

function call_open_model(?bool $strict): bool
{
    return call(fn (LooseCallerOpenModel $model): bool => $model->flag, ['model' => ['flag' => 'yes']], strict: $strict);
}

function call_loose_model(?bool $strict): bool
{
    return call(fn (LooseCallerLooseModel $model): bool => $model->flag, ['model' => ['flag' => 'yes']], strict: $strict);
}

function call_strict_model(?bool $strict): bool
{
    return call(fn (LooseCallerStrictModel $model): bool => $model->flag, ['model' => ['flag' => 'yes']], strict: $strict);
}
