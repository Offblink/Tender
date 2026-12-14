#include "core/WindowFilter.h"

#include <QStringList>

namespace {
const QStringList &excludedClasses()
{
    static const QStringList list = {
        QStringLiteral("Progman"),
        QStringLiteral("WorkerW"),
        QStringLiteral("Shell_TrayWnd"),
        QStringLiteral("Shell_SecondaryTrayWnd"),
        QStringLiteral("Windows.UI.Core.CoreWindow"),
        QStringLiteral("ApplicationFrameInputSinkWindow"),
        QStringLiteral("Shell_InputSwitchTopLevelWindow"),
        QStringLiteral("ForegroundStaging"),
    };
    return list;
}
} // namespace

bool isCandidateWindow(const WindowCandidate &w)
{
    if (w.ownProcess || !w.visible || w.cloaked)
        return false;
    if (w.title.trimmed().isEmpty())
        return false;
    if (w.width <= 0 || w.height <= 0)
        return false;
    if (excludedClasses().contains(w.className))
        return false;
    if (w.toolWindow && !w.appWindow)
        return false;
    if (w.hasOwner && !w.appWindow)
        return false;
    return true;
}
