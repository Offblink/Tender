#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

struct FileSearchEntry {
    QString name;
    QString parent;
    QString fullPath;
    bool isDir = false;
};

/// Whole-machine file/folder search backed by the running Everything client.
///
/// Speaks Everything's IPC protocol directly (QUERY2W -> WM_COPYDATA reply),
/// so there is no es.exe process spawn and no vendored DLL.  All Win32 IPC runs
/// on a worker thread with a bounded timeout; the UI thread never blocks.
class EverythingSearch : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList fileResults READ fileResults NOTIFY resultsChanged)
    Q_PROPERTY(bool fileSearchBusy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool fileSearchAvailable READ available NOTIFY stateChanged)
    Q_PROPERTY(QString fileSearchStatus READ status NOTIFY stateChanged)

public:
    enum class QueryStatus { Ok = 0, Busy = 1, Unavailable = 2 };

    explicit EverythingSearch(QObject *parent = nullptr);
    ~EverythingSearch() override;

    Q_INVOKABLE void searchFiles(const QString &query);

    QVariantList fileResults() const { return m_results; }
    bool busy() const { return m_busy; }
    bool available() const { return m_available; }
    QString status() const { return m_status; }

    /// Builds an EVERYTHING_IPC_QUERY2W packet (28-byte header + UTF-16 query).
    static QByteArray buildQueryPacket(quintptr replyHwnd, quint32 replyId,
                                       const QString &query, int maxResults);
    /// Parses an EVERYTHING_IPC_LIST2 reply (NAME + PATH request flags).
    static QVector<FileSearchEntry> parseList2(const QByteArray &buffer);
    /// Ranks file/folder hits with the same name-score rules used for apps.
    static QVector<FileSearchEntry> rankResults(const QVector<FileSearchEntry> &entries,
                                                const QString &query, int limit);

signals:
    void resultsChanged();
    void stateChanged();

private:
    struct WorkerRequest {
        quint64 id = 0;
        QString query;
    };
    struct ReplyContext;

    void workerMain();
    void runQuery(void *replyHwnd, ReplyContext &ctx, quint64 id, const QString &query);
    void submitResult(quint64 id, const QString &query,
                      const QVector<FileSearchEntry> &entries, QueryStatus status);
    void applyResult(quint64 id, const QString &query,
                     const QVector<FileSearchEntry> &entries, QueryStatus status);
    void dispatchPending();

    static LRESULT CALLBACK replyWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    class QTimer *m_debounce = nullptr;
    quint64 m_latestId = 0;
    QString m_pendingQuery;
    QVariantList m_results;
    bool m_busy = false;
    bool m_available = true;
    QString m_status;

    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_hasPending = false;
    WorkerRequest m_pending;
    std::atomic<bool> m_stop{false};
    std::thread m_worker;
    ULONGLONG m_lastLaunchTick = 0; // worker thread only
};
