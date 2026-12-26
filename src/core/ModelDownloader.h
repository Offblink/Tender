#pragma once

#include <QList>
#include <QNetworkProxy>
#include <QObject>
#include <QString>
#include <QStringList>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class QTimer;

struct ModelFileExpectation
{
    /// Path relative to the model target directory.
    QString relativePath;
    /// File name inside the archive when the item is an archive; empty for direct files.
    QString archiveMember;
    qint64 size = -1;
    /// Lowercase SHA-256, empty to skip hashing.
    QString sha256;
};

struct ModelDownloadItem
{
    QString label;
    QString tempName;
    QStringList urls;
    bool archive = false;
    QList<ModelFileExpectation> files;

    qint64 weightBytes() const;
};

namespace ModelCatalog {
QString faceDir();
QString voiceDir();
QList<ModelDownloadItem> faceItems();
QList<ModelDownloadItem> voiceItems();
bool filePresent(const QString &dir, const ModelFileExpectation &file);
bool filesPresent(const QString &dir, const QList<ModelDownloadItem> &items,
                  QString *errorOut = nullptr);
QStringList mirrorUrls(const QStringList &originals);
QString formatBytes(qint64 bytes);
}

/// Resumable, mirror-fallback model downloader shared by the face and Win+H
/// voice models. Direct files and .tar.bz2 archives (extracted with Windows
/// tar.exe) are verified by size + SHA-256 before being installed.
class ModelDownloader : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)

public:
    ModelDownloader(const QString &targetDir, const QList<ModelDownloadItem> &items,
                    QObject *parent = nullptr);
    ~ModelDownloader() override;

    bool active() const;
    QString state() const { return m_state; }
    int progress() const { return m_progress; }
    QString statusText() const { return m_statusText; }
    QString errorText() const { return m_errorText; }
    bool isComplete() const;

    void start();
    void cancel();

signals:
    void stateChanged();
    void progressChanged();
    void finished(bool ok);

private:
    void startNextItem();
    void startItem(int index);
    void downloadCurrentUrl();
    void onReadyRead();
    void onReplyFinished();
    void retryOrNextUrl(const QString &reason);
    void advanceUrlOrFail(const QString &reason);
    void handleDownloadComplete();
    void startExtract();
    void onExtractFinished(int exitCode, int exitStatus);
    bool installDirectItem(QString *error);
    bool installArchiveItem(const QString &stagingDir, QString *error);
    bool verifyFile(const QString &path, const ModelFileExpectation &expect,
                    QString *error) const;
    bool itemComplete(const ModelDownloadItem &item) const;
    void completeCurrentItem();
    void setState(const QString &state, const QString &status = QString());
    void setError(const QString &message);
    void updateProgress();
    void updateDownloadStatus();
    void cleanupReply();
    void cleanupProcess();
    void configureProxy();
    QString downloadDir() const;
    QString partPath(const ModelDownloadItem &item) const;
    static QString findExtractedFile(const QString &root, const QString &name);
    static QString findTarExecutable();

    QString m_targetDir;
    QList<ModelDownloadItem> m_items;
    QNetworkAccessManager *m_nam = nullptr;
    QNetworkProxy m_proxy;
    QNetworkReply *m_reply = nullptr;
    QFile *m_file = nullptr;
    QProcess *m_process = nullptr;
    QTimer *m_retryTimer = nullptr;
    int m_itemIndex = -1;
    QStringList m_activeUrls;
    int m_urlIndex = 0;
    int m_retryCount = 0;
    qint64 m_resumeOffset = 0;
    qint64 m_baseOffset = 0;
    qint64 m_received = 0;
    qint64 m_currentTotal = -1;
    qint64 m_doneWeight = 0;
    qint64 m_totalWeight = 0;
    bool m_firstChunk = true;
    bool m_cancelled = false;
    QString m_state = QStringLiteral("idle");
    QString m_statusText;
    QString m_errorText;
    int m_progress = 0;
};
