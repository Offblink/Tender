#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <memory>

class Settings;
class QQuickWindow;
class QPropertyAnimation;
class ModelDownloader;

/// Offline Win+H dictation: WASAPI mic capture -> Silero VAD -> SenseVoice
/// offline ASR -> CT-Transformer punctuation -> SendInput unicode injection.
class VoiceService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString displayText READ displayText NOTIFY textChanged)
    Q_PROPERTY(bool speaking READ speaking NOTIFY speakingChanged)
    Q_PROPERTY(bool modelReady READ modelReady NOTIFY modelStatusChanged)
    Q_PROPERTY(bool modelDownloading READ modelDownloading NOTIFY modelStatusChanged)
    Q_PROPERTY(int modelProgress READ modelProgress NOTIFY modelStatusChanged)
    Q_PROPERTY(QString modelStatusText READ modelStatusText NOTIFY modelStatusChanged)
    Q_PROPERTY(QString modelDir READ modelDir NOTIFY modelStatusChanged)
    Q_PROPERTY(bool winHijackEnabled READ winHijackEnabled WRITE setWinHijackEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool autoPunctuationEnabled READ autoPunctuationEnabled WRITE setAutoPunctuationEnabled NOTIFY settingsChanged)

public:
    explicit VoiceService(Settings *settings, QObject *parent = nullptr);
    ~VoiceService() override;

    static QString resolveModelDir();
    static bool modelFilesPresent(const QString &dir, QString *errorOut = nullptr);
    static QVariantMap transcribeWavForProbe(const QString &wavPath, bool autoPunctuation,
                                             QString *errorOut = nullptr);
    static bool injectTextProbe(const QString &text, QString *errorOut = nullptr);

    bool active() const;
    QString state() const { return m_state; }
    QString statusText() const { return m_statusText; }
    QString displayText() const { return m_displayText; }
    bool speaking() const { return m_speaking; }
    bool modelReady() const { return m_modelReady; }
    bool modelDownloading() const;
    int modelProgress() const;
    QString modelStatusText() const { return m_modelStatusText; }
    QString modelDir() const { return m_modelDir; }

    bool winHijackEnabled() const;
    void setWinHijackEnabled(bool value);
    bool autoPunctuationEnabled() const;
    void setAutoPunctuationEnabled(bool value);

    Q_INVOKABLE void toggle();
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void downloadModels();
    Q_INVOKABLE void cancelModelDownload();
    /// Probe-only: run a session from a WAV file instead of the microphone.
    void startWithWavForProbe(const QString &wavPath);

    void setHudWindow(QQuickWindow *window);
    QQuickWindow *hudWindow() const { return m_hudWindow; }

signals:
    void stateChanged();
    void statusChanged();
    void textChanged();
    void speakingChanged();
    void modelStatusChanged();
    void settingsChanged();

private:
    friend struct VoiceServiceImpl;

    void beginSession();
    void finishSession();
    void applyResult(quint64 session, const QString &rawText, const QString &finalText,
                     int eraseBackspaces = 0);
    void applyError(quint64 session, const QString &message);
    void applyFinished(quint64 session);
    void setState(const QString &state, const QString &status = QString());
    void setStatus(const QString &status);
    void setSpeaking(bool speaking);
    void updateHud();
    void injectCommitted(const QString &text);
    void refreshModelStatus();
    static QString unicodeInject(const QString &text, QString *errorOut);
    static QString backspaceInject(int count, QString *errorOut);

    Settings *m_settings = nullptr;
    std::unique_ptr<VoiceServiceImpl> d;
    ModelDownloader *m_modelDownloader = nullptr;
    bool m_pendingStart = false;
    QQuickWindow *m_hudWindow = nullptr;
    QPropertyAnimation *m_hudAnim = nullptr;
    QString m_state = QStringLiteral("idle");
    QString m_statusText;
    QString m_displayText;
    bool m_speaking = false;
    bool m_modelReady = false;
    QString m_modelStatusText;
    QString m_modelDir;
    quint64 m_session = 0;
    QString m_lastInjected;
    bool m_sessionInjected = false;
    int m_pendingDone = 0;
    int m_pendingError = 0;
};
