#pragma once

#include "core/IntendProtocol.h"
#include "core/IntendStore.h"
#include "core/IntendUploads.h"

#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QQuickImageProvider>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <functional>
#include <memory>

class Settings;
class AwayService;
class LockService;

/// InTend phone bridge (docs/SPEC-INTEND.md): HTTP/1.1 server on the fixed
/// LAN port 47658. Owns its worker/connection threads; QML binds to the
/// properties below and calls start/stop/resetToken/applyFirewall.
class IntendHttpServer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool listening READ listening NOTIFY changed)
    Q_PROPERTY(QString token READ token NOTIFY changed)
    Q_PROPERTY(int port READ port NOTIFY changed)
    Q_PROPERTY(QString primaryUrl READ primaryUrl NOTIFY changed)
    Q_PROPERTY(QStringList urls READ urls NOTIFY changed)
    Q_PROPERTY(QVariantList addresses READ addresses NOTIFY changed)
    Q_PROPERTY(QString qrSource READ qrSource NOTIFY changed)
    Q_PROPERTY(QString firewallState READ firewallState NOTIFY changed)
    Q_PROPERTY(bool firewallBusy READ firewallBusy NOTIFY changed)
    Q_PROPERTY(QString lastPhoneSeen READ lastPhoneSeen NOTIFY changed)
    Q_PROPERTY(QString lastPhoneName READ lastPhoneName NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString permissionNotice READ permissionNotice CONSTANT)

public:
    /// `lock` + `lockNow` back the 铜雀 app-lock bridge (GET /lock/state and
    /// the POST /lock* mutations). `lockNow` runs on the GUI thread and is
    /// ShellController::lockNow() in the app; both default to null so CLI
    /// probes and legacy tests get 500 `unavailable` on /lock* routes.
    explicit IntendHttpServer(Settings *settings = nullptr, AwayService *away = nullptr,
                              LockService *lock = nullptr,
                              std::function<void()> lockNow = {},
                              QObject *parent = nullptr);
    ~IntendHttpServer() override;

    bool enabled() const;
    void setEnabled(bool value);
    bool listening() const;
    int port() const;
    /// Test/CLI override (--intend-port); 0 = use inten.json port / 47658.
    void setPortOverride(int port);
    QString token() const;
    QString primaryUrl() const;
    QStringList urls() const;
    QVariantList addresses() const;
    QString qrSource() const;
    QString firewallState() const;
    bool firewallBusy() const;
    QString lastPhoneSeen() const;
    QString lastPhoneName() const;
    QString error() const;
    QString permissionNotice() const;

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void resetToken();
    Q_INVOKABLE void applyFirewall();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void clearError();

    bool isRunning() const;
    quint16 activePort() const;
    QJsonObject probeJson() const;
    void setStaticAssetRoot(const QString &dir);
    /// Test seam: require the token even on loopback connections.
    void setRequireTokenForTests(bool require);

signals:
    void changed();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

/// Serves the pairing QR as image://intendqr/qr?... from the server's
/// current primary URL (QrCodec, ECC level M).
class IntendQrProvider : public QQuickImageProvider
{
public:
    explicit IntendQrProvider(IntendHttpServer *server);
    QImage requestImage(const QString &id, QSize *size,
                        const QSize &requestedSize) override;

private:
    IntendHttpServer *m_server = nullptr;
};
