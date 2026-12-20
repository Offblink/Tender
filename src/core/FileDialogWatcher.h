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
#include <QTimer>

/// Watches classic Win32 #32770 file dialogs opened by other processes and
/// lets ShellController cover them with Tender's own picker (open file /
/// folder only). No injection and no hiding of the native dialog: the dialog
/// stays alive underneath a topmost Tender shield and is driven with plain
/// Win32 messages (WM_SETTEXT on its filename edit + OK / cancel), so the
/// calling application receives its normal result.
class FileDialogWatcher : public QObject
{
    Q_OBJECT
public:
    explicit FileDialogWatcher(QObject *parent = nullptr);
    ~FileDialogWatcher() override;

    void start();
    void stop();
    bool isActive() const { return m_hook != nullptr; }

    /// Stop watching a dialog (refused, aborted, or finished).
    void ignore(quintptr hwnd);
    /// Fill the dialog's filename edit and confirm it.
    bool acceptDialog(quintptr hwnd, const QString &path);
    /// Cancel the dialog.
    bool cancelDialog(quintptr hwnd);
    bool isDialogAlive(quintptr hwnd) const;

    /// "文本文件 (*.txt)" -> "*.txt"; all-files specs -> empty (no filter).
    static QString parseFilterSpec(const QString &comboText);

signals:
    /// A classic file dialog was identified while still hidden (before SHOW).
    void dialogDetected(quintptr hwnd, quint32 pid, const QString &kind);
    /// The native dialog actually showed (now covered by the Tender shield).
    void dialogShown(quintptr hwnd, const QString &filter);
    /// The watched dialog was destroyed.
    void dialogGone(quintptr hwnd);

private:
    struct Candidate {
        quintptr hwnd = 0;
        quint32 pid = 0;
        qint64 createdAt = 0;
    };
    struct DialogParts {
        bool shellView = false;
        int editId = 0;
        HWND edit = nullptr;
        HWND ok = nullptr;
        HWND cancel = nullptr;
        HWND filterCombo = nullptr;
        QString kind;
        QString filter;
    };

    static void CALLBACK winEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG idObject,
                                      LONG idChild, DWORD thread, DWORD time);
    void onWinEvent(DWORD event, HWND hwnd);
    void addCandidate(HWND hwnd);
    bool classify(quintptr key);
    void pollPending();
    void onDialogShown(quintptr key);
    void ensurePollTimer();

    static bool inspectDialog(HWND dlg, DialogParts &out, bool readFilter);
    static QString readControlText(HWND hwnd, UINT timeoutMs = 80);
    static bool processAccessible(DWORD pid);

    static FileDialogWatcher *s_active;

    HWINEVENTHOOK m_hook = nullptr;
    QTimer m_pollTimer;
    QHash<quintptr, Candidate> m_pending;
    QSet<quintptr> m_tracked;
    QSet<quintptr> m_ignored;
};
