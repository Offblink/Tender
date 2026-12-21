#pragma once

#include <QPoint>
#include <QRect>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QVector>

struct CaptureWindowInfo {
    quintptr hwnd = 0;
    QString title;
    QString process;
    QString className;
    QRect rect; // DWM extended frame bounds (physical pixels)
    int zorder = 0;
    quint32 pid = 0;
    bool dialog = false;
};

/// Enumerates capturable top-level windows on the current virtual desktop.
/// Deliberately independent from WindowTracker (taskbar filtering would hide
/// dialogs and tool windows we do want to capture).
class CaptureWindowList
{
public:
    /// Pure filter predicate (unit-testable without real windows).
    static bool isCandidate(bool isVisible, bool cloaked, bool minimized, bool ownProcess,
                            bool toolWindow, int width, int height, const QString &className,
                            const QString &title, bool hasOwner);
    /// Enumerates capturable top-level windows. Own-process windows whose
    /// HWND is in `excludedOwnHwnds` are skipped; own windows not listed there
    /// (Tender's real app windows: file window, settings page, picker, ...)
    /// stay capturable. With no set supplied every own window is excluded.
    static QVector<CaptureWindowInfo> enumerate(const QSet<quintptr> &excludedOwnHwnds = {});
    static QVariantList toVariantList(const QVector<CaptureWindowInfo> &list);
    static int indexAt(const QVector<CaptureWindowInfo> &list, const QPoint &physicalPoint);
    static int indexOfHwnd(const QVector<CaptureWindowInfo> &list, quintptr hwnd);
};
