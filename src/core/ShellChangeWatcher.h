#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>

/// Receives shell filesystem rename/delete notifications through a hidden
/// window. SHChangeNotifyRegister does not keep a handle open on any watched
/// user folder, so open FileWindows never block ancestor moves/renames/deletes.
class ShellChangeWatcher : public QObject
{
    Q_OBJECT
public:
    explicit ShellChangeWatcher(QObject *parent = nullptr);
    ~ShellChangeWatcher() override;

    void start();
    void stop();
    bool isActive() const { return m_hwnd != nullptr && m_reg != 0; }

    /// Pure parser exposed for tests: event id + array of PIDL pointers.
    static QString pidlToPath(const void *pidl);
    static void parseNotification(quintptr event, const void *pidlArray,
                                  QString *oldPath, QString *newPath, bool *removed);

signals:
    void pathRenamed(const QString &oldPath, const QString &newPath);
    void pathRemoved(const QString &path);

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void flushPendingRemoved();

    HWND m_hwnd = nullptr;
    ULONG m_reg = 0;
    UINT m_msg = 0;
    QHash<QString, QString> m_pendingRemoved; // lowercase key -> original path
    QTimer m_removeTimer;
};
