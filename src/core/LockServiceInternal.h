#pragma once

#include "core/LockService.h"

#include <QString>

namespace lockservice {

inline constexpr const char *kMatrixQuestion =
    "矩阵乘法的指数 \u03c9 的下界是多少？（填分数，如 a/b）";
// Display name shown on the idle lock screen (user preference: "Blinvo").
inline constexpr const char *kLockScreenName = "Blinvo";
inline constexpr const char *kPresetQuestions[] = {
    "矩阵乘法的指数 \u03c9 的下界是多少？（填分数，如 a/b）",
    "我小学的名字是？",
    "我最喜欢的城市是？",
    "我母亲的生日是几月几日？（如 0312）",
    "我人生中第一部手机是什么品牌？",
};
inline constexpr const char *const kIgnoredShellProcesses[] = {
    "explorer.exe",
    "ShellExperienceHost.exe",
    "StartMenuExperienceHost.exe",
    "SearchHost.exe",
    "LockApp.exe",
    "LogonUI.exe",
    "TextInputHost.exe",
    "dwm.exe",
    "ApplicationFrameHost.exe",
    "conhost.exe",
    "taskhostw.exe",
    "svchost.exe",
    "RuntimeBroker.exe",
    "dllhost.exe",
    "ctfmon.exe",
};
inline constexpr const char *const kCriticalProcesses[] = {
    "system", "registry", "smss", "csrss", "wininit", "services", "lsass", "winlogon",
};

inline QString guardKeyForRule(const LockRule &rule)
{
    return QStringLiteral("rule:") + rule.id;
}

inline bool isAsciiAlnum(QChar c)
{
    return c.unicode() < 128 && c.isLetterOrNumber();
}

inline QString normalizePathKey(const QString &path)
{
    return LockService::normalizeMatchPath(path).toLower();
}

} // namespace lockservice
