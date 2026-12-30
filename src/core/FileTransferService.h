#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>

class Settings;

/// Tender's own file transfer queue: copy / move / delete / rename / new folder
/// / empty recycle bin with byte-level progress, cancel, speed/ETA and Tender
/// conflict/error dialogs. Never shows Shell progress, conflict or error UI.
/// Two single-threaded lanes: light (rename/newFolder) and heavy (byte-moving
/// and shell operations). One active task per lane; UI updates are throttled.
class FileTransferService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY tasksChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY tasksChanged)
    Q_PROPERTY(QVariantMap conflictInfo READ conflictInfo NOTIFY promptChanged)
    Q_PROPERTY(QVariantMap errorInfo READ errorInfo NOTIFY promptChanged)
    Q_PROPERTY(QString summaryText READ summaryText NOTIFY tasksChanged)

public:
    explicit FileTransferService(Settings *settings = nullptr, QObject *parent = nullptr);
    ~FileTransferService() override;

    // Pure decision helpers (unit-testable).
    static QString classifyConflict(const QString &kind, int errorCode);
    static bool isBusyError(int code);
    static bool isNameConflictError(int code);
    static QString unlockHintFor(const QString &kind, int errorCode);
    static QString keepBothName(const QString &dir, const QString &name);
    static QString duplicateName(const QString &dir, const QString &name, bool isDir);
    static bool isDescendantOrSelf(const QString &candidate, const QString &ancestor);
    static bool isRecycleItemPath(const QString &path);
    static QString formatSpeed(double bytesPerSec);
    static QString formatEta(qint64 ms);
    static QString actionLabel(const QString &kind);
    static QString batchResultSummary(const QVariantList &tasks);
    static bool isLightKind(const QString &kind);

    // CLI probes (headless, no dialogs).
    static bool probeTransferToFile(const QString &specFile);
    static bool probeConflictToFile(const QString &specFile, const QString &outFile);
    static QVariantMap classifyCase(const QVariantMap &c);

    QVariantList tasks() const { return m_tasks; }
    bool busy() const;
    QVariantMap conflictInfo() const { return m_conflictInfo; }
    QVariantMap errorInfo() const { return m_errorInfo; }
    QString summaryText() const;

    /// While enabled, a closed/hidden transfer window keeps its finished,
    /// failed and cancelled results instead of auto-clearing/auto-closing.
    void setKeepFinished(bool keep);
    bool keepFinished() const { return m_keepFinished; }

    Q_INVOKABLE int enqueueCopy(const QStringList &sources, const QString &destDir);
    Q_INVOKABLE int enqueueMove(const QStringList &sources, const QString &destDir);
    Q_INVOKABLE int enqueueDelete(const QStringList &sources, bool permanent);
    Q_INVOKABLE int enqueueRestore(const QStringList &sources);
    Q_INVOKABLE int enqueueRename(const QString &path, const QString &newName);
    Q_INVOKABLE int enqueueNewFolder(const QString &dir, const QString &name = QString());
    Q_INVOKABLE int enqueueEmptyRecycle();
    Q_INVOKABLE void cancelTask(int id);
    Q_INVOKABLE void cancelAll();
    Q_INVOKABLE bool moveTransferTask(int id, int delta);
    Q_INVOKABLE bool pinTransferTask(int id);
    Q_INVOKABLE void retryTask(int id);
    Q_INVOKABLE void retryFailed();
    Q_INVOKABLE void clearFinished();
    Q_INVOKABLE void resolveConflict(const QString &policy);
    Q_INVOKABLE void resolveError(const QString &choice);
    Q_INVOKABLE void handleUnlockResult(const QString &path, bool ok);
    Q_INVOKABLE void seedDemo();

    int enqueueFromFileManager(const QString &kind, const QStringList &sources,
                               const QString &destDir, bool permanent,
                               const QStringList &selectNames, bool clearClipboardAfter);
    /// Ctrl+Z execution: marks the task as undo-originated so it is never
    /// recorded as a new undo entry.
    int enqueueUndo(const QString &kind, const QStringList &sources, const QString &destDir,
                    const QString &newName, bool permanent);

signals:
    void tasksChanged();
    void promptChanged();
    void windowRequested();
    void closeWindowRequested();
    void unlockRequested(const QString &path, const QString &hint, const QString &dest);
    void transferFinished(const QStringList &selectNames, bool clearCut, bool wasDelete);
    void taskFinished(int id, bool ok, const QStringList &producedNames);
    void taskCompleted(int taskId, bool ok, const QString &kind, const QStringList &sources,
                       const QString &destDir, const QString &newName, bool permanent,
                       const QStringList &producedNames, const QStringList &producedPaths,
                       bool undoOrigin);

private:
    struct ExecutionState;
    enum Lane { LightLane = 0, HeavyLane = 1 };

    int enqueueTask(const QString &kind, const QStringList &sources, const QString &destDir,
                    const QString &newName, bool permanent, const QStringList &selectNames,
                    bool clearClipboardAfter, const QVariantMap &probeOptions = {},
                    bool undoOrigin = false);
    void pumpQueue();
    void pumpLane(Lane lane);
    void startLaneTask(int index, Lane lane);
    int laneTaskId(Lane lane) const;
    void setLaneTaskId(Lane lane, int id);
    void runTaskWorker(int taskId, QVariantMap task, std::shared_ptr<ExecutionState> exec);
    void onWorkerPrompt(int taskId);
    void promptNextPending();
    void clearPromptUi();
    void postProgressFromWorker(int taskId, qint64 bytesDone, int itemsDone, qint64 bytesTotal,
                                const QString &message);
    void onWorkerProgress(int taskId, qint64 bytesDone, int itemsDone, qint64 bytesTotal,
                          const QString &message);
    void postFinishedFromWorker(int taskId, const QString &state, const QString &error,
                                int errorCode, const QStringList &produced,
                                const QStringList &producedPaths, const QStringList &failed);
    void onWorkerFinished(int taskId, const QString &state, const QString &error, int errorCode,
                          const QStringList &produced, const QStringList &producedPaths,
                          const QStringList &failed);
    int indexOfTask(int id) const;
    void decorateTask(QVariantMap &task) const;
    void notifyTasksChanged();
    void maybeCloseWhenIdle();
    void appendDecision(int taskId, const QString &type, const QString &path,
                        const QString &target, int errorCode, const QString &hint,
                        const QString &answer);

    QVariantList m_tasks;
    QVariantMap m_conflictInfo;
    QVariantMap m_errorInfo;
    bool m_keepFinished = false;
    QThreadPool m_lightPool;
    QThreadPool m_heavyPool;
    QHash<int, std::shared_ptr<ExecutionState>> m_active;
    int m_lightTaskId = 0;
    int m_heavyTaskId = 0;
    int m_nextTaskId = 1;
    int m_completionGeneration = 0;
    int m_promptTaskId = 0;
    QString m_promptType;
    bool m_suppressPromptNext = false;
    std::atomic<bool> m_destroying{false};
    Settings *m_settings = nullptr;
};
