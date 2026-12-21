#pragma once

#include <QPoint>
#include <QRect>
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
    static QVector<CaptureWindowInfo> enumerate();
    static QVariantList toVariantList(const QVector<CaptureWindowInfo> &list);
    static int indexAt(const QVector<CaptureWindowInfo> &list, const QPoint &physicalPoint);
    static int indexOfHwnd(const QVector<CaptureWindowInfo> &list, quintptr hwnd);
};
