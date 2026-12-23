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
#include <QSet>
#include <QString>

#include <functional>

/// M4: watches for new Explorer (CabinetWClass) windows and redirects them
/// into Tender's own file window. Explorer is never injected; the window is
/// hidden, its folder path is resolved through IShellWindows/IShellBrowser/
/// IFolderView, handed to a redirect handler (Tender opens its FileWindow)
/// and then closed. Windows launched by Tender's "在资源管理器中显示" escape
/// hatch are suppressed by path and left alone.
class FileShellWatcher : public QObject
{
    Q_OBJECT
public:
    using RedirectHandler = std::function<bool(const QString &path, const QString &select)>;

    explicit FileShellWatcher(QObject *parent = nullptr);
    ~FileShellWatcher() override;

    void setRedirectHandler(RedirectHandler handler) { m_handler = std::move(handler); }
    void start();
    void stop();
    bool isActive() const { return m_hook != nullptr; }

    /// Suppress Explorer windows for this folder (and parent dirs of files)
    /// for the given time window, e.g. the "open in Explorer" escape hatch.
    void suppressPath(const QString &path, int ms = 8000);
    bool isSuppressed(const QString &path) const;
    /// Close Explorer windows spawned after start() (probe timeout cleanup).
    void closeNewExplorerWindows();

    static bool isExplorerWindowClass(const QString &className);
    /// Resolves the folder shown by an Explorer window; when `selectedOut` is
    /// non-null, fills it with the file name of the single selected item
    /// (Explorer /select,<file> jumps into the folder with the file selected).
    static QString resolveExplorerWindowPath(HWND hwnd, QString *selectedOut = nullptr);
    static QString normalizePathKey(const QString &path);
    static QString recycleBinPath();

signals:
    void redirected(const QString &path, quintptr hwnd);
    void redirectFailed(quintptr hwnd, const QString &reason);

private:
    static void CALLBACK winEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG idObject,
                                      LONG idChild, DWORD thread, DWORD time);
    void onWinEvent(HWND hwnd);
    void handleCandidate(HWND hwnd, int attempt);

    static FileShellWatcher *s_active;

    HWINEVENTHOOK m_hook = nullptr;
    QSet<quintptr> m_initialWindows;
    QSet<quintptr> m_known;
    QHash<QString, qint64> m_suppressedUntil;
    RedirectHandler m_handler;
};
