#pragma once

#include "core/Win32Util.h"
#include "shell/HotkeyState.h"

#include <QObject>
#include <QString>
#include <QVector>

#include <atomic>

class Settings;

/// Installs a WH_KEYBOARD_LL hook and turns key events into shell actions.
///
/// The hook callback itself only updates the pure state machine and posts the
/// result to the hook thread's message loop: no SendInput, no file IO and no
/// signal emission run inside keyboardProc, so Windows' LowLevelHooksTimeout
/// cannot drop the hook while a synthesized modifier is held down.
class HotkeyHook : public QObject
{
    Q_OBJECT

public:
    explicit HotkeyHook(Settings *settings, QObject *parent = nullptr);
    ~HotkeyHook() override;

    void install();
    void uninstall();
    bool isInstalled() const { return m_hook != nullptr; }
    void setProbeFile(const QString &path);
    /// Thread-safe: tells the hook whether the Tender file window owns the
    /// foreground, so Win+Arrow snaps it instead of being forwarded to the OS.
    void setWindowSnapEnabled(bool enabled);
    /// Thread-safe: enables Win+PgUp/PgDn and Win+1..9 desktop-page actions.
    void setDesktopPagingEnabled(bool enabled);
    void setDesktopActive(bool active);
    /// Thread-safe: true while dictation is active so Esc cancels it.
    void setVoiceActive(bool active);
    /// Thread-safe: lock-screen key filtering (swallow OS escape combos,
    /// keep ordinary typing). Clears latched modifiers when toggled.
    void setLocked(bool locked);
    /// Thread-safe: true while the hook holds Win down (for Win+wheel).
    bool winDown() const;
    /// Thread-safe: true while Win/Shift/L of the standby hotkey are held.
    bool standbyChordDown() const;
    /// Thread-safe: mark the current Win hold as a consumed combo.
    void markWinComboConsumed();
    /// Injects Win+Left/Right tagged as synthetic input so our own low-level
    /// hook passes it through and Windows applies native snapping to the
    /// current foreground window (used by Snap Assist for external windows).
    static bool synthesizeWinArrow(bool right);
    /// Injects Ctrl+V tagged as synthetic input (clipboard history paste).
    static bool synthesizeCtrlV();

signals:
    void startTapped();
    void clipboardTapped();
    void charmsTapped();
    void settingsTapped();
    void runTapped();
    void taskMgrTapped();
    void feelTapped();
    void standbyTapped();
    void lockScreenTapped();
    void notificationsTapped();
    void volumeUpTapped();
    void volumeDownTapped();
    void muteTapped();
    void magnifierCtrlDown();
    void magnifierCtrlUp();
    void magnifierCtrlCancel();
    void explorerTapped();
    void showDesktopTapped();
    void captureTapped(bool windowMode);
    void voiceTapped();
    void voiceCancelTapped();
    void windowSnapRequested(const QString &direction);
    void desktopPageRequested(const QString &command);
    void winTabShow();
    void altTabShow(bool backward);
    void altTabStep(int delta);
    void altTabCommit();
    void altTabCancel();

private:
    struct PostedEvent {
        int vk = 0;
        bool down = false;
        bool injected = false;
        HotkeyState::Result result;
    };

    struct PendingInject {
        int vk = 0;
        bool down = false;
        quint64 generation = 0;
        qint64 queuedAtMs = 0;
    };

    static LRESULT CALLBACK keyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static std::atomic<HotkeyHook *> s_instance;
    static std::atomic<void *> s_hook;
    static qint64 nowMs();

    void updateEnabled();
    void drainPosted();
    void processPosted(const PostedEvent &event);
    bool sendKey(int vk, bool down);
    void applyInjections(const QVector<HotkeyState::Inject> &injects);
    void flushPendingReleases();
    void checkWatchdog();
    void dispatchAction(const QString &action);
    void logProbe(int vk, bool down, bool injected, const HotkeyState::Result &result,
                  const QString &extra = QString());

    HotkeyState m_state; // guarded by g_stateMutex
    Settings *m_settings = nullptr;
    void *m_hook = nullptr;
    QString m_probeFile; // guarded by g_stateMutex
    QVector<PostedEvent> m_posted; // hook thread only
    QVector<PendingInject> m_pendingReleases; // guarded by g_injectMutex
    quint64 m_vkGeneration[256]{}; // guarded by g_injectMutex
    quint64 m_nextGeneration = 1; // guarded by g_injectMutex
    std::atomic<qint64> m_lastEventMs{0};
    std::atomic<bool> m_shuttingDown{false};
};
