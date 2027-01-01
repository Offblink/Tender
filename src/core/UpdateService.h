#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class QTimer;
class QFile;
class Settings;

/// GitHub release updater: periodic/auto check, one-click download + extract
/// and a self-contained apply step (--update-apply) that replaces the current
/// installation in place and restarts Tender.
class UpdateService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool autoCheck READ autoCheck WRITE setAutoCheck NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    Q_PROPERTY(bool downloading READ downloading NOTIFY changed)
    Q_PROPERTY(bool installing READ installing NOTIFY changed)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestTag READ latestTag NOTIFY changed)
    Q_PROPERTY(QString latestName READ latestName NOTIFY changed)
    Q_PROPERTY(QString releaseNotes READ releaseNotes NOTIFY changed)
    Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(QString assetName READ assetName NOTIFY changed)
    Q_PROPERTY(qint64 assetSize READ assetSize NOTIFY changed)

public:
    struct ReleaseInfo {
        QString tag;
        QString name;
        QString notes;
        QString htmlUrl;
        QString assetName;
        QString assetUrl;
        QString assetDigest;
        qint64 assetSize = 0;
    };

    explicit UpdateService(Settings *settings, QObject *parent = nullptr);
    ~UpdateService() override;

    bool autoCheck() const;
    void setAutoCheck(bool value);
    bool checking() const { return m_checking; }
    bool downloading() const { return m_downloading; }
    bool installing() const { return m_installing; }
    bool updateAvailable() const { return m_available; }
    QString currentVersion() const;
    QString latestTag() const { return m_latest.tag; }
    QString latestName() const { return m_latest.name; }
    QString releaseNotes() const { return m_latest.notes; }
    QString releaseUrl() const { return m_latest.htmlUrl; }
    QString statusText() const { return m_status; }
    QString error() const { return m_error; }
    int progress() const { return m_progress; }
    QString assetName() const { return m_latest.assetName; }
    qint64 assetSize() const { return m_latest.assetSize; }

    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void installUpdate();
    Q_INVOKABLE void cancelDownload();

    static int compareVersions(const QString &a, const QString &b);
    static bool pickRelease(const QByteArray &json, const QString &currentVersion,
                            ReleaseInfo *out, bool *updateAvailable, QString *error);
    static bool probeToFile(const QString &outFile);
    static int applyUpdate(const QString &sourceDir, const QString &targetDir, qint64 oldPid,
                           bool noRestart, QString *error);
    // Wait up to timeoutMs for pid to exit; after the timeout force-terminate
    // it only if its image path still matches expectedExe. Returns true when
    // it is safe to continue (process gone, pid reused, or terminated).
    static bool stopOldProcess(qint64 pid, const QString &expectedExe, int timeoutMs,
                               QString *error);
    static void cleanupStaleUpdateDirs(const QString &keepDir = QString());

signals:
    void changed();
    void restartRequested();

private:
    void maybeAutoCheck();
    void startCheckRequest(bool allowProxy);
    void onCheckFinished(QNetworkReply *reply);
    void startDownloadRequest(bool allowProxy);
    void onDownloadFinished(QNetworkReply *reply);
    bool ensureDownloadFile(QNetworkReply *reply);
    void scheduleDownloadRetry(bool allowProxy, int delayMs, const QString &status);
    void failDownload(const QString &message);
    void launchApply(const QString &sourceDir);

    Settings *m_settings = nullptr;
    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply *m_reply = nullptr;
    QProcess *m_extractProc = nullptr;
    QFile *m_file = nullptr;
    QTimer *m_autoTimer = nullptr;
    QTimer *m_retryTimer = nullptr;
    ReleaseInfo m_latest;
    QString m_status;
    QString m_error;
    QString m_zipPath;
    QString m_partPath;
    QString m_extractDir;
    bool m_checking = false;
    bool m_downloading = false;
    bool m_installing = false;
    bool m_available = false;
    bool m_cancelled = false;
    bool m_checkUsingProxy = false;
    bool m_checkRetriedDirect = false;
    bool m_downloadUsingProxy = false;
    bool m_pendingRetryProxy = false;
    bool m_directFallbackUsed = false;
    bool m_resumeInvalid = false;
    bool m_resumeRestartAttempted = false;
    bool m_fatalDownloadError = false;
    QString m_fatalDownloadMessage;
    int m_proxyRetryCount = 0;
    int m_directRetryCount = 0;
    qint64 m_requestedOffset = 0;
    qint64 m_remoteTotal = 0;
    QElapsedTimer m_attemptTimer;
    int m_progress = 0;
};
