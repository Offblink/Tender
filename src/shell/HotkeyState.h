#pragma once

#include <QSet>
#include <QString>
#include <QVector>

/// Pure key state machine for Win / Win+C / Win+Tab / Alt+Tab.
///
/// The hook swallows Win and Alt entirely (so the OS never gets stuck
/// modifiers or opens its own Start menu) and synthesizes combinations via
/// injected input when the key is not one we handle ourselves.
class HotkeyState
{
public:
    static constexpr int KeyTab = 0x09;
    static constexpr int KeyEscape = 0x1B;
    static constexpr int KeyPageUp = 0x21;
    static constexpr int KeyPageDown = 0x22;
    static constexpr int KeyLeft = 0x25;
    static constexpr int KeyUp = 0x26;
    static constexpr int KeyRight = 0x27;
    static constexpr int KeyDown = 0x28;
    static constexpr int KeyC = 0x43;
    static constexpr int KeyD = 0x44;
    static constexpr int KeyE = 0x45;
    static constexpr int KeyF = 0x46;
    static constexpr int KeyL = 0x4C;
    static constexpr int KeyS = 0x53;
    static constexpr int KeyR = 0x52;
    static constexpr int KeyT = 0x54;
    static constexpr int KeyV = 0x56;
    static constexpr int KeyN = 0x4E;
    static constexpr int KeyH = 0x48;
    static constexpr int KeyP = 0x50;
    static constexpr int KeySnapshot = 0x2C;
    static constexpr int KeyVolumeMute = 0xAD;
    static constexpr int KeyVolumeDown = 0xAE;
    static constexpr int KeyVolumeUp = 0xAF;
    static constexpr int KeyLWin = 0x5B;
    static constexpr int KeyRWin = 0x5C;
    static constexpr int KeyShift = 0x10;
    static constexpr int KeyLShift = 0xA0;
    static constexpr int KeyRShift = 0xA1;
    static constexpr int KeyControl = 0x11;
    static constexpr int KeyLControl = 0xA2;
    static constexpr int KeyRControl = 0xA3;
    static constexpr int KeyMenu = 0x12;
    static constexpr int KeyLMenu = 0xA4;
    static constexpr int KeyRMenu = 0xA5;

    struct Inject {
        int vk = 0;
        bool down = false;
    };

    struct Result {
        bool swallow = false;
        bool cancelMagnifier = false;
        QString action;
        QVector<Inject> inject;
    };

    void setEnabled(bool start, bool charms, bool winTab, bool altTab, bool runEnabled = false,
                    bool taskMgrEnabled = false, bool settingsEnabled = false,
                    bool notificationsEnabled = false, bool mediaKeysEnabled = true,
                    bool explorerEnabled = false, bool captureEnabled = true,
                    bool voiceEnabled = false, bool clipboardEnabled = false);
    /// True while Tender's voice HUD is listening: Esc cancels dictation.
    void setVoiceActive(bool active) { m_voiceActive = active; }
    /// True while a Tender lock surface (app lock overlay / idle lock screen)
    /// is active: swallow OS escape routes (Win combos, Alt+Tab, Alt+F4,
    /// Ctrl+Esc) but pass ordinary typing through to the lock window.
    void setLocked(bool locked) { m_locked = locked; }
    bool locked() const { return m_locked; }
    /// When true, Win+Arrow is handled as Tender file-window snap actions
    /// (left/right half, maximize, restore/minimize) instead of being
    /// forwarded to the OS.
    void setWindowSnapEnabled(bool enabled) { m_windowSnapEnabled = enabled; }
    /// When true, Win+PgUp/PgDn drive Tender desktop pages (global).
    void setDesktopPagingEnabled(bool enabled) { m_desktopPagingEnabled = enabled; }
    /// When true, Win+1..9 jump to desktop pages (only while the desktop is active).
    void setDesktopActive(bool active) { m_desktopActive = active; }
    Result onKey(int vk, bool down, bool injected);
    /// Note that a non-key input (e.g. Win+wheel) consumed the Win combo,
    /// so releasing Win must not count as a plain Win tap (open Start).
    void markWinCombo() { if (m_winDown) m_winCombo = true; }
    /// Release every synthesized key still held and clear tracked state
    /// (hook uninstall, hotkey feature disabled).
    Result reset();
    /// Clears stale Shift/Ctrl latches after a missed key-up (secure desktop,
    /// UAC, Windows lock screen). Shift and Ctrl are passed through untouched,
    /// so the hook can compare against the physical state from
    /// GetAsyncKeyState. Returns "magnifierCtrlUp" when a latched Ctrl-peek
    /// was healed.
    Result reconcileModifiers(bool shiftPhysicallyDown, bool ctrlPhysicallyDown);

    bool winDown() const { return m_winDown; }
    bool winInjected() const { return m_winInjected; }
    bool altDown() const { return m_altDown; }
    bool altTabActive() const { return m_altTabActive; }
    bool ctrlDown() const { return m_ctrlDown; }
    bool shiftDown() const { return m_shiftDown; }
    /// True while any key of the Win+Shift+L standby chord is still held
    /// (including swallowed L key-down tracked in m_swallowUps).
    bool standbyChordDown() const
    {
        return m_winDown || m_shiftDown || m_swallowUps.contains(KeyL);
    }
    bool hasLatchedKeys() const;

    static bool isWinKey(int vk);
    static bool isAltKey(int vk);
    static bool isShiftKey(int vk);
    static bool isCtrlKey(int vk);
    /// Extended keys need KEYEVENTF_EXTENDEDKEY (E0 scan prefix) when injected.
    static bool isExtendedKey(int vk);

private:
    bool m_startEnabled = true;
    bool m_charmsEnabled = true;
    bool m_winTabEnabled = true;
    bool m_altTabEnabled = true;
    bool m_runEnabled = false;
    bool m_taskMgrEnabled = false;
    bool m_settingsEnabled = false;
    bool m_notificationsEnabled = false;
    bool m_mediaKeysEnabled = true;
    bool m_explorerEnabled = false;
    bool m_captureEnabled = true;
    bool m_voiceEnabled = false;
    bool m_clipboardEnabled = false;
    bool m_voiceActive = false;
    bool m_locked = false;
    bool m_windowSnapEnabled = false;
    bool m_desktopPagingEnabled = false;
    bool m_desktopActive = false;

    bool m_winDown = false;
    bool m_winCombo = false;
    bool m_winInjected = false;
    bool m_winTabEngaged = false;
    bool m_charmsKeyDown = false;
    bool m_explorerKeyDown = false;
    bool m_settingsKeyDown = false;
    bool m_runKeyDown = false;
    bool m_clipboardKeyDown = false;
    bool m_notificationsKeyDown = false;
    bool m_showDesktopKeyDown = false;
    bool m_snapshotKeyDown = false;
    bool m_voiceKeyDown = false;

    bool m_altDown = false;
    bool m_altCombo = false;
    bool m_altInjected = false;
    bool m_altTabActive = false;

    bool m_shiftDown = false;
    bool m_ctrlDown = false;
    // Ctrl-hold magnifier peek: transitions only (never auto-repeat).
    QSet<int> m_ctrlKeys;
    bool m_ctrlPeekOn = false;

    QSet<int> m_forwardedKeys;
    QSet<int> m_swallowUps;
};
