<?php

// Deliberately no declare(strict_types=1): these callers exercise call() and
// validate() from a file that omits it, the counterpart of the test file.

namespace Attributes\Strictify\Tests\Integration\StrictTypes;

use Attributes\Strictify\BaseModel;
use Attributes\Strictify\CallConfigs;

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

// The $strict argument of a run reaches the calls nested in it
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
