#include "shell/HotkeyState.h"

bool HotkeyState::isWinKey(int vk)
{
    return vk == KeyLWin || vk == KeyRWin;
}

bool HotkeyState::isAltKey(int vk)
{
    return vk == KeyLMenu || vk == KeyRMenu || vk == KeyMenu;
}

bool HotkeyState::isShiftKey(int vk)
{
    return vk == KeyLShift || vk == KeyRShift || vk == KeyShift;
}

bool HotkeyState::isCtrlKey(int vk)
{
    return vk == KeyLControl || vk == KeyRControl || vk == KeyControl;
}

bool HotkeyState::isExtendedKey(int vk)
{
    switch (vk) {
    case KeyLWin:
    case KeyRWin:
    case KeyRControl:
    case KeyRMenu:
    case 0x21: // PageUp
    case 0x22: // PageDown
    case 0x23: // End
    case 0x24: // Home
    case 0x25: // Left
    case 0x26: // Up
    case 0x27: // Right
    case 0x28: // Down
    case 0x2C: // PrintScreen
    case 0x2D: // Insert
    case 0x2E: // Delete
    case 0x5D: // Apps
    case 0x6F: // Numpad divide
    case 0x90: // NumLock
        return true;
    default:
        return false;
    }
}

bool HotkeyState::hasLatchedKeys() const
{
    return m_winDown || m_winInjected || m_altDown || m_altInjected || m_altTabActive
        || !m_forwardedKeys.isEmpty();
}

HotkeyState::Result HotkeyState::reset()
{
    Result r;
    for (int vk : m_forwardedKeys)
        r.inject.push_back({vk, false});
    if (m_winInjected)
        r.inject.push_back({KeyLWin, false});
    if (m_altInjected)
        r.inject.push_back({KeyLMenu, false});
    m_winDown = false;
    m_winCombo = false;
    m_winInjected = false;
    m_winTabEngaged = false;
    m_charmsKeyDown = false;
    m_explorerKeyDown = false;
    m_settingsKeyDown = false;
    m_runKeyDown = false;
    m_clipboardKeyDown = false;
    m_notificationsKeyDown = false;
    m_showDesktopKeyDown = false;
    m_snapshotKeyDown = false;
    m_voiceKeyDown = false;
    m_altDown = false;
    m_altCombo = false;
    m_altInjected = false;
    m_altTabActive = false;
    m_shiftDown = false;
    m_ctrlDown = false;
    m_ctrlKeys.clear();
    if (m_ctrlPeekOn) {
        m_ctrlPeekOn = false;
        r.action = QStringLiteral("magnifierCtrlUp");
    }
    m_forwardedKeys.clear();
    m_swallowUps.clear();
    return r;
}

HotkeyState::Result HotkeyState::reconcileModifiers(bool shiftPhysicallyDown,
                                                    bool ctrlPhysicallyDown)
{
    Result r;
    if (m_shiftDown && !shiftPhysicallyDown)
        m_shiftDown = false;
    if ((m_ctrlDown || !m_ctrlKeys.isEmpty()) && !ctrlPhysicallyDown) {
        m_ctrlDown = false;
        m_ctrlKeys.clear();
        if (m_ctrlPeekOn) {
            m_ctrlPeekOn = false;
            r.action = QStringLiteral("magnifierCtrlUp");
        }
    }
    return r;
}

void HotkeyState::setEnabled(bool start, bool charms, bool winTab, bool altTab, bool runEnabled,
                             bool taskMgrEnabled, bool settingsEnabled, bool notificationsEnabled,
                             bool mediaKeysEnabled, bool explorerEnabled, bool captureEnabled,
                             bool voiceEnabled, bool clipboardEnabled)
{
    m_startEnabled = start;
    m_charmsEnabled = charms;
    m_winTabEnabled = winTab;
    m_altTabEnabled = altTab;
    m_runEnabled = runEnabled;
    m_taskMgrEnabled = taskMgrEnabled;
    m_settingsEnabled = settingsEnabled;
    m_notificationsEnabled = notificationsEnabled;
    m_mediaKeysEnabled = mediaKeysEnabled;
    m_explorerEnabled = explorerEnabled;
    m_captureEnabled = captureEnabled;
    m_voiceEnabled = voiceEnabled;
    m_clipboardEnabled = clipboardEnabled;
}

HotkeyState::Result HotkeyState::onKey(int vk, bool down, bool injected)
{
    Result r;
    if (injected)
        return r;

    if (m_locked) {
        // Lock screen: swallow escape routes while keeping ordinary typing
        // (PIN / security answers / recovery codes) flowing to the lock window.
        if (isShiftKey(vk)) {
            m_shiftDown = down;
            return r;
        }
        if (isCtrlKey(vk)) {
            if (down)
                m_ctrlKeys.insert(vk);
            else
                m_ctrlKeys.remove(vk);
            m_ctrlDown = !m_ctrlKeys.isEmpty();
            return r;
        }
        if (isWinKey(vk)) {
            r.swallow = true;
            m_winDown = down;
            if (down)
                m_winCombo = true;
            return r;
        }
        if (isAltKey(vk)) {
            r.swallow = true;
            m_altDown = down;
            if (down)
                m_altCombo = true;
            return r;
        }
        if (m_winDown || m_altDown) {
            r.swallow = true;
            return r;
        }
        if (m_ctrlDown) {
            if (vk == KeyEscape || vk == KeyTab)
                r.swallow = true;
            return r;
        }
        return r;
    }

    // Esc cancels an active dictation session before overlays see it.
    if (vk == KeyEscape && down && m_voiceActive) {
        r.swallow = true;
        r.action = QStringLiteral("voiceCancel");
        return r;
    }

    // Hardware volume / mute keys: swallow so the shell never shows its own
    // OSD or changes the endpoint behind our back; the controller applies the
    // step itself.
    if (vk == KeyVolumeMute || vk == KeyVolumeDown || vk == KeyVolumeUp) {
        if (!m_mediaKeysEnabled)
            return r;
        r.swallow = true;
        if (down) {
            if (vk == KeyVolumeUp)
                r.action = QStringLiteral("volumeUp");
            else if (vk == KeyVolumeDown)
                r.action = QStringLiteral("volumeDown");
            else
                r.action = QStringLiteral("mute");
        }
        return r;
    }

    const bool winFeature = m_startEnabled || m_charmsEnabled || m_winTabEnabled || m_settingsEnabled
        || m_notificationsEnabled || m_explorerEnabled || m_voiceEnabled || m_clipboardEnabled;

    // PrtSc / Alt+PrtSc -> Tender Capture overlay. Win+Shift+S and Win+PrtSc
    // keep the native Windows behavior; Win/Ctrl/Shift combos fall through.
    if (vk == KeySnapshot && m_captureEnabled && !m_winDown && !m_ctrlDown && !m_shiftDown) {
        r.swallow = true;
        if (down) {
            if (!m_snapshotKeyDown) {
                m_snapshotKeyDown = true;
                r.action = m_altDown ? QStringLiteral("captureWindow")
                                     : QStringLiteral("capture");
            }
        } else {
            m_snapshotKeyDown = false;
        }
        return r;
    }

    // Holding Ctrl alone is the magnifier peek gesture. Any other key while
    // Ctrl is held cancels it so Ctrl+scroll / Ctrl+click / shortcuts never
    // keep the lens up.
    if (down && m_ctrlPeekOn && !isCtrlKey(vk)) {
        m_ctrlPeekOn = false;
        r.cancelMagnifier = true;
    }

    // Shift and Ctrl are passed through untouched; only tracked for modifiers.
    if (isShiftKey(vk)) {
        m_shiftDown = down;
        return r;
    }
    if (isCtrlKey(vk)) {
        if (down) {
            if (!m_ctrlKeys.contains(vk)) {
                if (m_ctrlKeys.isEmpty() && !m_winDown && !m_altDown && !m_shiftDown) {
                    m_ctrlPeekOn = true;
                    r.action = QStringLiteral("magnifierCtrlDown");
                }
                m_ctrlKeys.insert(vk);
            }
        } else {
            m_ctrlKeys.remove(vk);
            if (m_ctrlKeys.isEmpty() && m_ctrlPeekOn) {
                m_ctrlPeekOn = false;
                r.action = QStringLiteral("magnifierCtrlUp");
            }
        }
        m_ctrlDown = !m_ctrlKeys.isEmpty();
        return r;
    }

    // ---------------- Win key ----------------
    if (isWinKey(vk)) {
        if (!winFeature)
            return r; // pass through untouched
        r.swallow = true;
        if (down) {
            // Auto-repeat while Win is held must not wipe the combo /
            // injection state; otherwise a synthesized Win-down leaks and
            // never gets its matching Win-up (stuck Win modifier).
            if (m_winDown)
                return r;
            m_winDown = true;
            m_winCombo = false;
            m_winInjected = false;
            m_winTabEngaged = false;
            m_charmsKeyDown = false;
            m_explorerKeyDown = false;
            m_settingsKeyDown = false;
            m_runKeyDown = false;
            m_clipboardKeyDown = false;
            m_notificationsKeyDown = false;
            m_showDesktopKeyDown = false;
            m_snapshotKeyDown = false;
            m_voiceKeyDown = false;
            m_forwardedKeys.clear();
            m_swallowUps.clear();
        } else {
            if (m_winInjected)
                r.inject.push_back({KeyLWin, false});
            if (!m_winCombo) {
                if (m_startEnabled) {
                    r.action = QStringLiteral("start");
                } else {
                    r.inject.push_back({KeyLWin, true});
                    r.inject.push_back({KeyLWin, false});
                }
            }
            m_winDown = false;
            m_winCombo = false;
            m_winInjected = false;
            m_winTabEngaged = false;
            m_charmsKeyDown = false;
            m_explorerKeyDown = false;
            m_settingsKeyDown = false;
            m_runKeyDown = false;
            m_clipboardKeyDown = false;
            m_notificationsKeyDown = false;
            m_showDesktopKeyDown = false;
            m_snapshotKeyDown = false;
            m_voiceKeyDown = false;
        }
        return r;
    }

    // ---------------- Alt key ----------------
    if (isAltKey(vk)) {
        if (!m_altTabEnabled)
            return r; // pass through untouched
        // Pass Alt through to the system: apps and OLE drag-drop (Ctrl copy /
        // Alt shortcut) need the real modifier state. Only Alt+Tab is
        // intercepted below.
        if (down) {
            if (m_altDown)
                return r; // auto-repeat: keep combo state
            m_altDown = true;
            m_altCombo = false;
            m_altInjected = false;
            m_altTabActive = false;
        } else {
            if (m_altTabActive) {
                m_altTabActive = false;
                r.action = QStringLiteral("altTabCommit");
                m_altCombo = true;
            }
            m_altDown = false;
            m_altCombo = false;
            m_altInjected = false;
            m_altTabActive = false;
        }
        return r;
    }

    // ---------------- Non-modifier keys ----------------

    // Key-up for a handled key that must be swallowed even after its
    // modifier was released.
    if (!down && m_swallowUps.contains(vk)) {
        m_swallowUps.remove(vk);
        // Handled combos (Win+C / Win+R) keep their key-up swallowed here,
        // so their key-down latch must be cleared before the dedicated
        // branch below is reached; otherwise a second press while Win is
        // still held never fires.
        if (vk == KeyC)
            m_charmsKeyDown = false;
        else if (vk == KeyE)
            m_explorerKeyDown = false;
        else if (vk == KeyS)
            m_settingsKeyDown = false;
        else if (vk == KeyR)
            m_runKeyDown = false;
        else if (vk == KeyV)
            m_clipboardKeyDown = false;
        else if (vk == KeyN)
            m_notificationsKeyDown = false;
        else if (vk == KeyH)
            m_voiceKeyDown = false;
        r.swallow = true;
        return r;
    }

    // Key-up for a key we forwarded as a synthesized combo.
    if (!down && m_forwardedKeys.contains(vk)) {
        m_forwardedKeys.remove(vk);
        r.swallow = true;
        r.inject.push_back({vk, false});
        return r;
    }

    // While the Alt+Tab switcher is up.
    if (m_altTabActive) {
        r.swallow = true;
        if (down)
            m_swallowUps.insert(vk);
        if (vk == KeyTab && down)
            r.action = m_shiftDown ? QStringLiteral("altTabPrev") : QStringLiteral("altTabNext");
        else if (vk == KeyEscape && down) {
            r.action = QStringLiteral("altTabCancel");
            m_altTabActive = false;
        }
        return r;
    }

    // Alt+Tab start (plain Alt, no Ctrl/Win).
    if (m_altDown && !m_winDown && vk == KeyTab && down && !m_ctrlDown) {
        m_altTabActive = true;
        m_altCombo = true;
        m_swallowUps.insert(KeyTab);
        r.swallow = true;
        r.action = m_shiftDown ? QStringLiteral("altTabShowBack")
                               : QStringLiteral("altTabShowFwd");
        return r;
    }

    // Win+PageUp/PageDown (global while paging enabled) and Win+1..9 (only
    // while the desktop layer is active; otherwise pass through to the OS).
    if (m_winDown && !m_altDown && m_desktopPagingEnabled && down) {
        if (vk == KeyPageDown || vk == KeyPageUp) {
            r.swallow = true;
            if (!m_swallowUps.contains(vk)) {
                m_swallowUps.insert(vk);
                m_winCombo = true;
                r.action = vk == KeyPageDown ? QStringLiteral("desktopPageNext")
                                             : QStringLiteral("desktopPagePrev");
            }
            return r;
        }
        if (m_desktopActive && vk >= 0x31 && vk <= 0x39) {
            r.swallow = true;
            if (!m_swallowUps.contains(vk)) {
                m_swallowUps.insert(vk);
                m_winCombo = true;
                r.action = QStringLiteral("desktopPage:%1").arg(vk - 0x31);
            }
            return r;
        }
    }

    const bool swallowedModifier = m_winDown || m_altDown;
    if (!swallowedModifier)
        return r; // ordinary key, pass through

    // Win+D -> Tender show desktop toggle (handled here, not forwarded: the
    // OS Show Desktop skips Tender's topmost tool windows, leaving them on top).
    if (m_winDown && !m_altDown && !m_ctrlDown && !m_shiftDown && vk == KeyD) {
        r.swallow = true;
        if (down) {
            if (!m_showDesktopKeyDown) {
                m_showDesktopKeyDown = true;
                m_winCombo = true;
                r.action = QStringLiteral("showDesktop");
            }
        } else {
            m_showDesktopKeyDown = false;
        }
        return r;
    }

    // Win+Tab
    if (m_winDown && vk == KeyTab) {
        r.swallow = true;
        if (down) {
            if (m_winTabEnabled) {
                m_swallowUps.insert(KeyTab);
                if (!m_winTabEngaged) {
                    m_winTabEngaged = true;
                    m_winCombo = true;
                    r.action = QStringLiteral("winTabShow");
                }
            } else {
                // Forward the native Win+Tab to the shell.
                m_winCombo = true;
                if (!m_winInjected) {
                    r.inject.push_back({KeyLWin, true});
                    m_winInjected = true;
                }
                if (!m_forwardedKeys.contains(vk)) {
                    m_forwardedKeys.insert(vk);
                    r.inject.push_back({vk, true});
                }
            }
        }
        return r;
    }

    // Win+Tab session: let Esc reach the focused switcher window.
    if (m_winDown && vk == KeyEscape && m_winTabEngaged) {
        r.swallow = false;
        return r;
    }

    // TEMP: Win+F opens Feel (temporary test entry).
    if (m_winDown && !m_shiftDown && !m_altDown && !m_ctrlDown && vk == KeyF) {
        r.swallow = true;
        if (down && !m_swallowUps.contains(KeyF)) {
            m_swallowUps.insert(KeyF);
            m_winCombo = true;
            r.action = QStringLiteral("feel");
        }
        return r;
    }

    // Win+Shift+L -> Tender standby toggle (handled, not forwarded).
    if (m_winDown && m_shiftDown && !m_altDown && !m_ctrlDown && vk == KeyL) {
        r.swallow = true;
        if (down && !m_swallowUps.contains(KeyL)) {
            m_swallowUps.insert(KeyL);
            m_winCombo = true;
            r.action = QStringLiteral("standby");
        }
        return r;
    }

    // Win+Shift+P -> Tender lock screen now (handled, not forwarded).
    // Win+L stays Windows' kernel-reserved workstation lock; this is Tender's
    // own idle-lock surface (needs a configured master PIN).
    if (m_winDown && m_shiftDown && !m_altDown && !m_ctrlDown && vk == KeyP) {
        r.swallow = true;
        if (down && !m_swallowUps.contains(KeyP)) {
            m_swallowUps.insert(KeyP);
            m_winCombo = true;
            r.action = QStringLiteral("lockScreen");
        }
        return r;
    }

    // Win+Arrow -> Tender file window snap (only while the file window is
    // active; otherwise the generic forwarding below injects Win+Arrow so
    // other applications keep their native snap behavior).
    if (m_winDown && !m_altDown && !m_ctrlDown && !m_shiftDown && m_windowSnapEnabled
        && (vk == KeyLeft || vk == KeyRight || vk == KeyUp || vk == KeyDown)) {
        r.swallow = true;
        if (down) {
            m_winCombo = true;
            if (!m_swallowUps.contains(vk)) {
                m_swallowUps.insert(vk);
                if (vk == KeyLeft)
                    r.action = QStringLiteral("winSnapLeft");
                else if (vk == KeyRight)
                    r.action = QStringLiteral("winSnapRight");
                else if (vk == KeyUp)
                    r.action = QStringLiteral("winSnapUp");
                else
                    r.action = QStringLiteral("winSnapDown");
            }
        }
        return r;
    }

    // Win+H -> Tender offline voice typing (handled, not forwarded).
    if (m_winDown && !m_altDown && !m_ctrlDown && !m_shiftDown && vk == KeyH
        && m_voiceEnabled) {
        r.swallow = true;
        if (down) {
            m_swallowUps.insert(KeyH);
            if (!m_voiceKeyDown) {
                m_voiceKeyDown = true;
                m_winCombo = true;
                r.action = QStringLiteral("voice");
            }
        } else {
            m_voiceKeyDown = false;
        }
        return r;
    }

    // Win+E -> Tender file window (handled, not forwarded).
    if (m_winDown && !m_altDown && !m_ctrlDown && !m_shiftDown && vk == KeyE
        && m_explorerEnabled) {
        r.swallow = true;
        if (down) {
            m_swallowUps.insert(KeyE);
            if (!m_explorerKeyDown) {
                m_explorerKeyDown = true;
                m_winCombo = true;
                r.action = QStringLiteral("explorer");
            }
        } else {
            m_explorerKeyDown = false;
        }
        return r;
    }

    // Win+V -> Tender clipboard history (handled, not forwarded).
    if (m_winDown && !m_altDown && !m_ctrlDown && !m_shiftDown && vk == KeyV
        && m_clipboardEnabled) {
        r.swallow = true;
        if (down) {
            m_swallowUps.insert(KeyV);
            if (!m_clipboardKeyDown) {
                m_clipboardKeyDown = true;
                m_winCombo = true;
                r.action = QStringLiteral("clipboard");
            }
        } else {
            m_clipboardKeyDown = false;
        }
        return r;
    }

    // Win+C -> charms (handled, not forwarded).
    if (m_winDown && !m_altDown && vk == KeyC && m_charmsEnabled) {
        r.swallow = true;
        if (down) {
            m_swallowUps.insert(KeyC);
            if (!m_charmsKeyDown) {
                m_charmsKeyDown = true;
                m_winCombo = true;
                r.action = QStringLiteral("charms");
            }
        } else {
            m_charmsKeyDown = false;
        }
        return r;
    }

    // Win+S -> Tender settings (handled, not forwarded).
    if (m_winDown && !m_altDown && vk == KeyS && m_settingsEnabled) {
        r.swallow = true;
        if (down) {
            m_swallowUps.insert(KeyS);
            if (!m_settingsKeyDown) {
                m_settingsKeyDown = true;
                m_winCombo = true;
                r.action = QStringLiteral("settings");
            }
        } else {
            m_settingsKeyDown = false;
        }
        return r;
    }

    // Win+R -> Tender Run box (handled, not forwarded).
    if (m_winDown && !m_altDown && vk == KeyR && m_runEnabled) {
        r.swallow = true;
        if (down) {
            m_swallowUps.insert(KeyR);
            if (!m_runKeyDown) {
                m_runKeyDown = true;
                m_winCombo = true;
                r.action = QStringLiteral("run");
            }
        } else {
            m_runKeyDown = false;
        }
        return r;
    }

    // Win+N -> notification history (handled, not forwarded).
    if (m_winDown && !m_altDown && vk == KeyN && m_notificationsEnabled) {
        r.swallow = true;
        if (down) {
            m_swallowUps.insert(KeyN);
            if (!m_notificationsKeyDown) {
                m_notificationsKeyDown = true;
                m_winCombo = true;
                r.action = QStringLiteral("notifications");
            }
        } else {
            m_notificationsKeyDown = false;
        }
        return r;
    }

    // Win+T -> Tender task manager (handled, not forwarded).
    if (m_winDown && !m_altDown && vk == KeyT && m_taskMgrEnabled) {
        r.swallow = true;
        if (down) {
            if (!m_swallowUps.contains(KeyT)) {
                m_swallowUps.insert(KeyT);
                m_winCombo = true;
                r.action = QStringLiteral("taskMgr");
            }
        }
        return r;
    }

    // Generic combo forwarding (Win+X, Win+Alt+X, Ctrl+Alt+Tab ...).
    if (down) {
        if (m_winDown) {
            m_winCombo = true;
            if (!m_winInjected) {
                r.inject.push_back({KeyLWin, true});
                m_winInjected = true;
            }
            if (!m_forwardedKeys.contains(vk)) {
                m_forwardedKeys.insert(vk);
                r.inject.push_back({vk, true});
            }
            r.swallow = true;
            return r;
        }
        // Alt itself is passed through natively, so Alt+key needs no
        // synthesized modifier or key injection.
        if (m_altDown) {
            m_altCombo = true;
            return r;
        }
        r.swallow = true;
        return r;
    }

    // Modifier is held but this key-up was not forwarded: swallow only when
    // the combo was synthesized (Win held); Alt-only combos pass through.
    r.swallow = m_winDown;
    return r;
}
