#pragma once

#include "core/TerminalEmulator.h"

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QQuickImageProvider>
#include <QString>
#include <QVariantMap>

#include <atomic>
#include <thread>

/// Embedded ConPTY terminal service: spawns a real cmd.exe inside a Windows
/// pseudoconsole (CreatePseudoConsole), feeds output into TerminalEmulator and
/// renders the screen to a QImage for QML. Exposed to QML as `Terminal`.
class TerminalService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int columns READ columns NOTIFY sizeChanged)
    Q_PROPERTY(int rows READ rows NOTIFY sizeChanged)
    Q_PROPERTY(qreal cellWidth READ cellWidth CONSTANT)
    Q_PROPERTY(qreal cellHeight READ cellHeight CONSTANT)
    Q_PROPERTY(int revision READ revision NOTIFY screenChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool exited READ exited NOTIFY runningChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString launchName READ launchName NOTIFY titleChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(int scrollOffset READ scrollOffset NOTIFY scrollChanged)
    Q_PROPERTY(int scrollbackCount READ scrollbackCount NOTIFY scrollChanged)
    Q_PROPERTY(qreal dpr READ dpr WRITE setDpr NOTIFY metricsChanged)

public:
    explicit TerminalService(QObject *parent = nullptr);
    ~TerminalService() override;

    int columns() const;
    int rows() const;
    qreal cellWidth() const { return m_cellWidth; }
    qreal cellHeight() const { return m_cellHeight; }
    int revision() const { return m_revision; }
    bool running() const { return m_running; }
    bool exited() const { return m_exited; }
    QString title() const;
    QString launchName() const { return m_launchName; }
    QString error() const { return m_error; }
    int scrollOffset() const;
    int scrollbackCount() const;
    qreal dpr() const { return m_dpr; }
    void setDpr(qreal dpr);

    Q_INVOKABLE void start(const QString &directory = QString(),
                           const QString &command = QString());
    Q_INVOKABLE void startWithEnv(const QString &directory, const QString &command,
                                  const QVariantMap &env);
    Q_INVOKABLE void restart();
    Q_INVOKABLE void fail(const QString &message);
    /// Attach to an inbound Windows default-terminal PTY handoff (duplex pipe
    /// server end + signal pipe + reference/server/client handles).
    Q_INVOKABLE void attachHandoff(quintptr pipeHandle, quintptr signalHandle,
                                   quintptr referenceHandle, quintptr serverProcess,
                                   quintptr clientProcess, const QString &startupTitle);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void resize(int cols, int rows);
    Q_INVOKABLE bool handleKey(int key, int modifiers, const QString &text);
    Q_INVOKABLE void pasteClipboard();
    Q_INVOKABLE void copyScreenText();
    Q_INVOKABLE void scrollBy(int lines);
    Q_INVOKABLE void scrollToBottom();
    Q_INVOKABLE void sendText(const QString &text);

    Q_INVOKABLE QString screenText() const;

    /// Render the current viewport at `dpr` device pixels per logical pixel.
    QImage renderImage(qreal dpr) const;

    /// Headless integration probe: spawn ConPTY, optionally type input, wait
    /// for the process to exit or timeout, write a JSON capture.
    static bool probeToFile(const QString &outFile, const QString &command,
                            const QString &input, int timeoutMs, QString *errorOut = nullptr);

signals:
    void sizeChanged();
    void metricsChanged();
    void screenChanged();
    void runningChanged();
    void titleChanged();
    void errorChanged();
    void scrollChanged();

private:
    void startInternal(const QString &directory, const QString &command, const QVariantMap &env);
    void setError(const QString &message);
    void onPtyData(int sessionId, const QByteArray &data);
    void onReaderEnded(int sessionId);
    void onProcessExited(int sessionId, quint32 exitCode);
    void maybeFinish();
    void flushScreen();
    void writeInput(const QByteArray &bytes);
    void closeSessionHandles(bool terminate);

    mutable QMutex m_mutex;
    TerminalEmulator m_emulator;
    QString m_title;
    QString m_error;
    int m_revision = 0;
    qreal m_cellWidth = 8.0;
    qreal m_cellHeight = 17.0;
    qreal m_dpr = 1.0;

    void *m_hpc = nullptr;
    void *m_process = nullptr;
    void *m_hInWrite = nullptr;
    void *m_hOutRead = nullptr;
    bool m_handoff = false;
    void *m_handoffPipe = nullptr;
    void *m_signalPipe = nullptr;
    void *m_refHandle = nullptr;
    void *m_serverProcess = nullptr;
    QString m_launchName;
    QString m_lastDirectory;
    QString m_lastCommand;
    QVariantMap m_lastEnv;
    std::thread m_readerThread;
    std::thread m_watcherThread;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_exited{false};
    bool m_readerEnded = true;
    bool m_processExited = true;
    int m_sessionId = 0;
    bool m_dirty = false;
    bool m_flushScheduled = false;
    bool m_pendingTitle = false;
    bool m_pendingScroll = false;
};

class TerminalImageProvider : public QQuickImageProvider
{
public:
    explicit TerminalImageProvider(TerminalService *service);

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    TerminalService *m_service = nullptr;
};
