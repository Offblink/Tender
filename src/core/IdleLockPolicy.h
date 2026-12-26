#pragma once

#include <QtGlobal>

/// Pure decision helper shared by ShellController's idle timers and the tests.
/// Active -> (idle >= standbyTimeout) -> Standby -> (idle >= idleLockTimeout)
/// -> IdleLock; when idleLock is disabled or shorter than standby the idle
/// lock is entered directly without passing through Standby.
enum class IdleLockAction
{
    None,
    EnterStandby,
    EnterIdleLock,
};

struct IdleLockInputs
{
    qint64 idleMs = 0;
    qint64 standbyTimeoutMs = 180000;
    bool standbyEnabled = true;
    qint64 idleLockTimeoutMs = 600000;
    bool idleLockEnabled = true;
    bool configured = true;
    bool standbyActive = false;
    bool idleLockActive = false;
    bool skip = false; // fullscreen foreground, capture overlay, Away, app lock overlay, safe desktop
};

inline IdleLockAction decideIdleAction(const IdleLockInputs &in)
{
    if (in.idleLockActive)
        return IdleLockAction::None;
    if (in.configured && in.idleLockEnabled && !in.skip && in.idleMs >= in.idleLockTimeoutMs)
        return IdleLockAction::EnterIdleLock;
    if (in.standbyActive)
        return IdleLockAction::None;
    if (!in.standbyEnabled || in.skip)
        return IdleLockAction::None;
    if (in.idleMs >= in.standbyTimeoutMs)
        return IdleLockAction::EnterStandby;
    return IdleLockAction::None;
}
