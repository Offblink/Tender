#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QStringList>

class QLocalServer;

/// One explicit picker request from another same-user process (Breezer).
/// Wire protocol: newline-delimited JSON over QLocalSocket.
struct PickerIpcRequest {
    QString id;
    QString mode; // normalized: open | save | folder
    QString title;
    QString filter;
    QString startDir;
    QString suggestedName;
    QString defaultExt;
    QString requester;
    bool multi = false;
    quintptr ownerHwnd = 0;
    QRect ownerRect;
};

Q_DECLARE_METATYPE(PickerIpcRequest)

/// Request/response file-picker RPC endpoint for other processes.
/// One request at a time; the client socket stays open until finish() sends
/// the result. A client disconnect before finish emits clientDisconnected().
class PickerIpcService : public QObject
{
    Q_OBJECT
public:
    static constexpr int MaxMultiPaths = 100;

    explicit PickerIpcService(QObject *parent = nullptr);
    ~PickerIpcService() override;

    bool listen(const QString &name, QString *error = nullptr);
    void close();
    QString serverName() const { return m_name; }
    bool hasActiveRequest() const { return !!m_active; }

    void finish(const QString &result, const QStringList &paths,
                const QString &error = QString());

    /// Validates a request JSON object. Returns false with a user-facing error
    /// for malformed/unsupported requests (version, id, mode, multi, limits).
    static bool parseRequest(const QJsonObject &obj, PickerIpcRequest *out,
                             QString *error);
    static QJsonObject makeResponse(const QString &id, const QString &result,
                                    const QStringList &paths, const QString &error);

signals:
    void pickRequested(const PickerIpcRequest &request);
    void clientDisconnected();

private:
    void onNewConnection();
    void onReadyRead(QLocalSocket *socket);
    void onDisconnected(QLocalSocket *socket);
    void sendAndClose(QLocalSocket *socket, const QJsonObject &response);

    QLocalServer *m_server = nullptr;
    QPointer<QLocalSocket> m_active;
    QString m_activeId;
    QString m_name;
    QHash<QLocalSocket *, QByteArray> m_buffers;
};
