#pragma once

#include <QAbstractNativeEventFilter>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

class QWindow;

/// Owns the Windows desktop icon layer host: locates explorer's
/// SHELLDLL_DefView, hides/restores it, parks Tender's own desktop layer window
/// at the bottom of the z-order owned by Progman, and keeps a 1s guard so
/// explorer restarts / Win+D never leave the desktop without icons.
///
/// Update immunity: no injection, no HKLM, no admin, no system file changes.
class DesktopShellHost : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT

public:
    struct DefViewInfo {
        bool found = false;
        void *hwnd = nullptr;
        void *parent = nullptr;
        bool visible = true;
    };

    explicit DesktopShellHost(QObject *parent = nullptr);
    ~DesktopShellHost() override;

    static DefViewInfo findDefView();
    static bool isDefViewHidden();
    static bool hideDefView();
    static bool restoreDefView();
    static QJsonObject probeJson();

    void setLayerWindow(QWindow *window);
    bool activate(QString *error = nullptr);
    void deactivate();
    bool active() const { return m_active; }
    void reapplyLayer();
    void detachLayer();
    bool nativeEventFilter(const QByteArray &eventType, void *message,
                           qintptr *result) override;

private:
    void guardTick();

    QTimer m_guardTimer;
    QWindow *m_layerWindow = nullptr;
    void *m_layerHwnd = nullptr;
    bool m_active = false;
    bool m_reapplying = false;
};
