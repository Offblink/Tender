#pragma once

#include "core/Win32Util.h"
#include "shell/HotkeyState.h"

#include <QObject>
#include <QString>
#include <QVector>

class QTimer;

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
    void settingsTapped();
    void runTapped();
    void taskMgrTapped();
    void notificationsTapped();
    void volumeUpTapped();
    void volumeDownTapped();
    void muteTapped();
    void explorerTapped();
    void winTabShow();
    void altTabShow(bool backward);
    void altTabStep(int delta);
    void altTabCommit();
    void altTabCancel();

private:
    static LRESULT CALLBACK keyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static HotkeyHook *s_instance;

    void updateEnabled();
    bool sendKey(int vk, bool down);
    void applyInjections(const QVector<HotkeyState::Inject> &injects);
    void flushPendingReleases();
    void dispatchAction(const QString &action);
    void logProbe(int vk, bool down, bool injected, const HotkeyState::Result &result);

    HotkeyState m_state;
    Settings *m_settings = nullptr;
    void *m_hook = nullptr;
    QString m_probeFile;
    QTimer *m_retryTimer = nullptr;
    QVector<HotkeyState::Inject> m_pendingReleases;
};
