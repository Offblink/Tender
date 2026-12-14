#pragma once

#include "core/Win32Util.h"
#include "shell/HotkeyState.h"

#include <QObject>
#include <QString>

class Settings;

/// Installs a WH_KEYBOARD_LL hook and turns key events into shell actions.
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

signals:
    void startTapped();
    void charmsTapped();
    void winTabShow();
    void winTabStep(int delta);
    void winTabCommit();
    void altTabShow(bool backward);
    void altTabStep(int delta);
    void altTabCommit();
    void altTabCancel();

private:
    static LRESULT CALLBACK keyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static HotkeyHook *s_instance;

    void updateEnabled();
    void sendKey(int vk, bool down);
    void dispatchAction(const QString &action);
    void logProbe(int vk, bool down, bool injected, const HotkeyState::Result &result);

    HotkeyState m_state;
    Settings *m_settings = nullptr;
    void *m_hook = nullptr;
    QString m_probeFile;
};
