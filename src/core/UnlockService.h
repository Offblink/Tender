#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>

class Settings;

/// Unlock integration: scan file/folder holders and force delete / move / rename.
class UnlockService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString note READ note NOTIFY changed)
    Q_PROPERTY(bool scanTimedOut READ scanTimedOut NOTIFY changed)
    Q_PROPERTY(QVariantList holders READ holders NOTIFY changed)
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY changed)
    Q_PROPERTY(bool lastOk READ lastOk NOTIFY changed)
    Q_PROPERTY(QString scannedPath READ scannedPath NOTIFY changed)
    Q_PROPERTY(bool scannedIsDir READ scannedIsDir NOTIFY changed)
    Q_PROPERTY(bool contextMenuEnabled READ contextMenuEnabled NOTIFY contextMenuChanged)
    Q_PROPERTY(QString contextMenuError READ contextMenuError NOTIFY contextMenuChanged)
    Q_PROPERTY(QString contextPath READ contextPath NOTIFY changed)
    Q_PROPERTY(QString contextActionHint READ contextActionHint NOTIFY changed)

public:
    explicit UnlockService(Settings *settings = nullptr, QObject *parent = nullptr);

    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    QString error() const { return m_error; }
    QString note() const { return m_note; }
    bool scanTimedOut() const { return m_scanTimedOut; }
    QVariantList holders() const { return m_holders; }
    QString lastMessage() const { return m_lastMessage; }
    bool lastOk() const { return m_lastOk; }
    QString scannedPath() const { return m_scannedPath; }
    bool scannedIsDir() const { return m_scannedIsDir; }
    bool contextMenuEnabled() const { return m_contextMenuEnabled; }
    QString contextMenuError() const { return m_contextMenuError; }
    QString contextPath() const { return m_contextPath; }
    QString contextActionHint() const { return m_contextActionHint; }

    Q_INVOKABLE void pickFile();
    Q_INVOKABLE void pickFolder();
    Q_INVOKABLE void scan(const QString &path);
    Q_INVOKABLE void execute(const QString &action, const QString &path,
                             const QString &dest, bool allowSystem = false);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearResult();
    Q_INVOKABLE bool setContextMenuEnabled(bool enabled);
    void setContextPath(const QString &path, const QString &actionHint = QString());

    static bool validateName(const QString &name, QString *error = nullptr);
    static QVariantMap scanSync(const QString &path, int timeoutMs = 6000);
    static int runSync(const QString &action, const QString &path, const QString &dest,
                       bool allowSystem, QString *message);
    static int runScheduleSync(const QString &manifestPath, const QString &logPath,
                               QString *error);

signals:
    void changed();
    void contextMenuChanged();
    void pickerRequested(const QString &mode, const QString &filter, const QString &startDir,
                         const QString &requester);

private:
    Settings *m_settings = nullptr;
    bool m_contextMenuEnabled = false;
    QString m_contextMenuError;
    QString m_contextPath;
    QString m_contextActionHint;
    bool m_busy = false;
    QString m_status;
    QString m_error;
    QString m_note;
    bool m_scanTimedOut = false;
    QVariantList m_holders;
    QString m_lastMessage;
    bool m_lastOk = false;
    QString m_scannedPath;
    bool m_scannedIsDir = false;
    std::atomic_bool m_cancel{false};
};
