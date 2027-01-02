#pragma once

#include "core/FaceTemplates.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <optional>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

class QQuickWindow;
class QKeyEvent;
class FaceService;
class FingerprintService;
class ModelDownloader;

struct LockPinRecord
{
    QString algo = QStringLiteral("PBKDF2-SHA256");
    int iterations = 200000;
    QByteArray salt;
    QByteArray hash;

    bool isValid() const { return !salt.isEmpty() && !hash.isEmpty(); }
};

struct LockSecurityQuestion
{
    QString question;
    bool custom = false;
    int iterations = 200000;
    QByteArray salt;
    QByteArray hash;

    bool isValid() const { return !question.isEmpty() && !salt.isEmpty() && !hash.isEmpty(); }
};

struct LockRule
{
    QString id;
    QString kind = QStringLiteral("exe"); // exe | package
    QString match;
    QString name;
    bool enabled = true;
    std::optional<LockPinRecord> pin;
    std::optional<FaceTemplateSet> face;
};

/// Tender "铜雀" app lock: foreground watcher, per-monitor overlay, PIN/security-question/recovery unlock.
class LockService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(QString pauseText READ pauseText NOTIFY changed)
    Q_PROPERTY(QVariantList rules READ rules NOTIFY changed)
    Q_PROPERTY(int ruleCount READ ruleCount NOTIFY changed)
    Q_PROPERTY(int enabledRuleCount READ enabledRuleCount NOTIFY changed)
    Q_PROPERTY(QString securityQuestion READ securityQuestion NOTIFY changed)
    Q_PROPERTY(bool hasRecovery READ hasRecovery NOTIFY changed)
    Q_PROPERTY(QStringList questionPresets READ questionPresets CONSTANT)
    Q_PROPERTY(QString lastRecoveryCode READ lastRecoveryCode NOTIFY changed)
    Q_PROPERTY(QString actionError READ actionError NOTIFY changed)
    Q_PROPERTY(bool migratedFromTongQue READ migratedFromTongQue CONSTANT)

    Q_PROPERTY(bool overlayVisible READ overlayVisible NOTIFY overlayVisibleChanged)
    Q_PROPERTY(bool idleLockVisible READ idleLockVisible NOTIFY idleLockVisibleChanged)
    Q_PROPERTY(bool lockScreenRevealed READ lockScreenRevealed NOTIFY overlayChanged)
    Q_PROPERTY(bool idleLockEnabled READ idleLockEnabled NOTIFY changed)
    Q_PROPERTY(int idleLockTimeoutSec READ idleLockTimeoutSec NOTIFY changed)
    Q_PROPERTY(bool lockScreenFaceUsable READ lockScreenFaceUsable NOTIFY faceChanged)
    Q_PROPERTY(QString lockScreenUserName READ lockScreenUserName NOTIFY overlayChanged)
    Q_PROPERTY(QString lockScreenUserInitial READ lockScreenUserInitial NOTIFY overlayChanged)
    Q_PROPERTY(QString profileName READ profileName WRITE setProfileName NOTIFY profileChanged)
    Q_PROPERTY(QString profileAvatar READ profileAvatar NOTIFY profileChanged)
    Q_PROPERTY(QString profileAvatarUrl READ profileAvatarUrl NOTIFY profileChanged)
    Q_PROPERTY(int lockScreenOriginX READ lockScreenOriginX NOTIFY overlayChanged)
    Q_PROPERTY(int lockScreenOriginY READ lockScreenOriginY NOTIFY overlayChanged)
    Q_PROPERTY(int lockScreenPrimaryWidth READ lockScreenPrimaryWidth NOTIFY overlayChanged)
    Q_PROPERTY(int lockScreenPrimaryHeight READ lockScreenPrimaryHeight NOTIFY overlayChanged)
    Q_PROPERTY(QString overlayAppName READ overlayAppName NOTIFY overlayChanged)
    Q_PROPERTY(QString overlayStage READ overlayStage NOTIFY overlayChanged)
    Q_PROPERTY(int pinLength READ pinLength NOTIFY overlayChanged)
    Q_PROPERTY(int pinFilled READ pinFilled NOTIFY overlayChanged)
    Q_PROPERTY(QString overlayError READ overlayError NOTIFY overlayChanged)
    Q_PROPERTY(QString overlayQuestion READ overlayQuestion NOTIFY overlayChanged)
    Q_PROPERTY(bool overlayHasRecovery READ overlayHasRecovery NOTIFY overlayChanged)
    Q_PROPERTY(int shakeTick READ shakeTick NOTIFY overlayChanged)
    Q_PROPERTY(int overlayCenterX READ overlayCenterX NOTIFY overlayChanged)
    Q_PROPERTY(int overlayCenterY READ overlayCenterY NOTIFY overlayChanged)

    Q_PROPERTY(bool fingerprintAvailable READ fingerprintAvailable NOTIFY fingerprintChanged)
    Q_PROPERTY(bool fingerprintEnrolled READ fingerprintEnrolled NOTIFY fingerprintChanged)
    Q_PROPERTY(bool fingerprintEnabled READ fingerprintEnabled NOTIFY fingerprintChanged)
    Q_PROPERTY(bool fingerprintUsable READ fingerprintUsable NOTIFY fingerprintChanged)
    Q_PROPERTY(QString fingerprintState READ fingerprintState NOTIFY fingerprintChanged)
    Q_PROPERTY(QString fingerprintStatusText READ fingerprintStatusText NOTIFY fingerprintChanged)
    Q_PROPERTY(bool fingerprintVerifyActive READ fingerprintVerifyActive NOTIFY fingerprintChanged)
    Q_PROPERTY(bool overlayFingerprintUsable READ overlayFingerprintUsable NOTIFY fingerprintChanged)
    Q_PROPERTY(bool lockScreenFingerprintUsable READ lockScreenFingerprintUsable NOTIFY fingerprintChanged)

    Q_PROPERTY(bool faceCameraAvailable READ faceCameraAvailable NOTIFY faceChanged)
    Q_PROPERTY(bool faceEnabled READ faceEnabled NOTIFY faceChanged)
    Q_PROPERTY(bool faceInheritMain READ faceInheritMain NOTIFY faceChanged)
    Q_PROPERTY(bool faceMainEnrolled READ faceMainEnrolled NOTIFY faceChanged)
    Q_PROPERTY(bool faceMainUsable READ faceMainUsable NOTIFY faceChanged)
    Q_PROPERTY(bool overlayFaceUsable READ overlayFaceUsable NOTIFY faceChanged)
    Q_PROPERTY(QString faceState READ faceState NOTIFY faceChanged)
    Q_PROPERTY(QString faceStatusText READ faceStatusText NOTIFY faceChanged)
    Q_PROPERTY(bool faceVerifyActive READ faceVerifyActive NOTIFY faceChanged)
    Q_PROPERTY(int faceEnrollStage READ faceEnrollStage NOTIFY faceChanged)
    Q_PROPERTY(QString faceEnrollTarget READ faceEnrollTarget NOTIFY faceChanged)
    Q_PROPERTY(int faceEnrollCaptured READ faceEnrollCaptured NOTIFY faceChanged)
    Q_PROPERTY(bool faceModelReady READ faceModelReady NOTIFY faceChanged)
    Q_PROPERTY(bool faceModelDownloading READ faceModelDownloading NOTIFY faceChanged)
    Q_PROPERTY(int faceModelProgress READ faceModelProgress NOTIFY faceChanged)
    Q_PROPERTY(QString faceModelStatusText READ faceModelStatusText NOTIFY faceChanged)

public:
    struct PinGuard
    {
        int fails = 0;
        QDateTime cooldownUntil;
    };

    explicit LockService(QObject *parent = nullptr);
    ~LockService() override;

    void start();
    void stop();
    void setOverlayWindow(QQuickWindow *window);
    void setLockScreenWindow(QQuickWindow *window);

    bool configured() const;
    bool paused() const;
    QString statusText() const;
    QString pauseText() const;
    QVariantList rules() const;
    int ruleCount() const;
    int enabledRuleCount() const;
    QString securityQuestion() const;
    bool hasRecovery() const;
    QStringList questionPresets() const;
    QString lastRecoveryCode() const { return m_lastRecoveryCode; }
    QString actionError() const { return m_actionError; }
    bool migratedFromTongQue() const { return m_migrated; }

    bool overlayVisible() const { return m_overlayVisible; }
    bool idleLockVisible() const { return m_idleLockVisible; }
    bool lockScreenRevealed() const { return m_lockScreenRevealed; }
    bool idleLockEnabled() const { return m_idleLockEnabled; }
    int idleLockTimeoutSec() const { return m_idleLockTimeoutSec; }
    bool lockScreenFaceUsable() const;
    bool lockScreenFingerprintUsable() const;
    QString lockScreenUserName() const;
    QString lockScreenUserInitial() const;
    /// 设置 → 个人信息：锁屏显示的名称（空 = 默认 Blinvo）与头像文件。
    QString profileName() const { return m_profileName; }
    void setProfileName(const QString &name);
    QString profileAvatar() const { return m_profileAvatar; }
    QString profileAvatarUrl() const;
    int lockScreenOriginX() const { return m_lockScreenOriginX; }
    int lockScreenOriginY() const { return m_lockScreenOriginY; }
    int lockScreenPrimaryWidth() const { return m_lockScreenPrimaryWidth; }
    int lockScreenPrimaryHeight() const { return m_lockScreenPrimaryHeight; }
    QString overlayAppName() const;
    QString overlayStage() const;
    int pinLength() const { return m_pinLength; }
    int pinFilled() const { return m_pinBuffer.size(); }
    QString overlayError() const { return m_overlayError; }
    QString overlayQuestion() const { return m_overlayQuestion; }
    bool overlayHasRecovery() const { return m_hasRecovery; }
    int shakeTick() const { return m_shakeTick; }
    int overlayCenterX() const { return m_overlayCenterX; }
    int overlayCenterY() const { return m_overlayCenterY; }

    bool fingerprintAvailable() const;
    bool fingerprintEnrolled() const;
    bool fingerprintEnabled() const { return m_fingerprintEnabled; }
    bool fingerprintUsable() const;
    QString fingerprintState() const { return m_fingerprintState; }
    QString fingerprintStatusText() const { return m_fingerprintStatusText; }
    bool fingerprintVerifyActive() const { return m_fingerprintVerifyActive; }
    bool overlayFingerprintUsable() const;

    bool faceCameraAvailable() const { return m_faceCameraAvailable; }
    bool faceEnabled() const { return m_faceEnabled; }
    bool faceInheritMain() const { return m_faceInheritMain; }
    bool faceMainEnrolled() const { return m_face.isValid(); }
    bool faceMainUsable() const;
    bool overlayFaceUsable() const;
    QString faceState() const { return m_faceState; }
    QString faceStatusText() const { return m_faceStatusText; }
    bool faceVerifyActive() const { return m_faceVerifyActive; }
    int faceEnrollStage() const { return m_faceEnrollStage; }
    QString faceEnrollTarget() const { return m_faceEnrollTarget; }
    int faceEnrollCaptured() const { return m_faceEnrollCaptured; }
    bool faceModelReady() const { return m_faceModelReady; }
    bool faceModelDownloading() const;
    int faceModelProgress() const;
    QString faceModelStatusText() const;

    Q_INVOKABLE void clearActionError() { setActionError(QString()); }
    Q_INVOKABLE bool completeSetup(const QString &pin, const QString &confirm,
                                   const QString &question, const QString &answer);
    Q_INVOKABLE bool verifyPin(const QString &pin);
    Q_INVOKABLE bool changePin(const QString &oldPin, const QString &newPin, const QString &confirm);
    Q_INVOKABLE bool setSecurityQuestion(const QString &question, const QString &answer);
    Q_INVOKABLE void regenerateRecovery();
    Q_INVOKABLE void clearRecoveryCode();
    Q_INVOKABLE bool addRule(const QString &kind, const QString &match, const QString &name);
    Q_INVOKABLE bool removeRule(const QString &id);
    Q_INVOKABLE bool setRuleEnabled(const QString &id, bool enabled);
    Q_INVOKABLE bool setRulePin(const QString &id, const QString &pin);
    Q_INVOKABLE void pickExecutable();
    Q_INVOKABLE QVariantList runningApps() const;
    Q_INVOKABLE bool pause(int minutes, const QString &pin);
    Q_INVOKABLE bool resume(const QString &pin);

    Q_INVOKABLE void forgotPin();
    Q_INVOKABLE void submitAnswer(const QString &answer);
    Q_INVOKABLE void recoveryRequest();
    Q_INVOKABLE void submitRecovery(const QString &code);
    Q_INVOKABLE void cancelReset();
    Q_INVOKABLE void submitNewPin(const QString &pin, const QString &confirm);
    Q_INVOKABLE void exitLockedApp();
    Q_INVOKABLE void reassertOverlayFocus();

    Q_INVOKABLE void beginFaceVerify(const QString &targetId = QString());
    Q_INVOKABLE void retryFaceVerify();
    Q_INVOKABLE void cancelFaceVerify();
    Q_INVOKABLE void clearFaceGrant();
    Q_INVOKABLE void setFingerprintEnabled(bool enabled);
    Q_INVOKABLE void beginFingerprintVerify();
    Q_INVOKABLE void retryFingerprintVerify();
    Q_INVOKABLE void cancelFingerprintVerify();
    /// Idle lock screen only: start every usable biometric factor explicitly
    /// (the lock screen never auto-starts recognition when it appears).
    Q_INVOKABLE void beginLockScreenVerify();
    Q_INVOKABLE void clearFingerprintGrant();
    Q_INVOKABLE void setIdleLockEnabled(bool enabled);
    Q_INVOKABLE void setIdleLockTimeoutSec(int seconds);
    Q_INVOKABLE bool setProfileAvatarFromFile(const QString &sourcePath);
    /// Save a circular avatar cropped from sourcePath. Center and radius are
    /// normalised to the source image (cx/width, cy/height, radius/width).
    Q_INVOKABLE bool setProfileAvatarFromCrop(const QString &sourcePath, double cxNorm,
                                              double cyNorm, double radiusNorm);
    Q_INVOKABLE void clearProfileAvatar();
    Q_INVOKABLE bool showIdleLock();
    Q_INVOKABLE void hideIdleLock();
    /// Idle lock cover page: reveal the unlock panel (click / swipe up / any key);
    /// revealing starts every usable biometric factor right away.
    Q_INVOKABLE void revealLockScreen();
    /// Idle lock: go back from the unlock panel to the quiet cover page (Esc /
    /// 返回 button); stops recognition and clears PIN / reset state.
    Q_INVOKABLE void collapseLockScreen();
    /// ShellController only: while the black standby curtain covers the idle
    /// lock screen, ignore input on the (hidden-behind) lock surface so keys
    /// typed in the dark never fill the PIN or start recognition.
    void setIdleLockStandbyCovered(bool covered);
    bool idleLockStandbyCovered() const { return m_idleLockStandbyCovered; }
    Q_INVOKABLE void previewIdleLock();
    Q_INVOKABLE void beginFaceEnroll(const QString &targetId = QString());
    Q_INVOKABLE void cancelFaceEnroll();
    Q_INVOKABLE void downloadFaceModels();
    Q_INVOKABLE void cancelFaceModelDownload();
    Q_INVOKABLE void deleteFace(const QString &targetId = QString());
    Q_INVOKABLE void setFaceEnabled(bool enabled);
    Q_INVOKABLE void setFaceInheritMain(bool inherit);
    bool setFaceTemplates(const QString &targetId, const QVector<QVector<float>> &templates);

    // Test / CLI helpers.
    void simulateTarget(const QString &target, int pid = 0);
    void previewOverlay(const QString &appName);
    /// Feeds a PIN to the active lock surface (test helper; mirrors the
    /// eventFilter path). Returns true when the surface unlocked.
    bool simulatePinInput(const QString &pin);
    /// Feeds a key to the active idle lock screen (test helper; mirrors the
    /// eventFilter path). Returns true when handled.
    bool simulateLockScreenKey(int key, const QString &text = QString(),
                               bool autoRepeat = false);
    int lockScreenVerifyStartCount() const { return m_lockScreenVerifyStarts; }
    void debugGrantOwnerFace();
    void debugGrantOwnerFingerprint();

    static QByteArray derivePbkdf2(const QString &secret, const QByteArray &salt, int iterations);
    static LockPinRecord createRecord(const QString &secret);
    static bool verifyRecord(const LockPinRecord &record, const QString &secret);
    static QString normalizeRecovery(const QString &input);
    static QString normalizeAnswer(const QString &input);
    static QString canonicalizeAnswer(const QString &question, const QString &answer);
    static QString matrixQuestion();
    static bool packageMatches(const QString &ruleMatch, const QString &aumid);
    static QString normalizeMatchPath(const QString &path);
    static bool exeMatches(const QString &ruleMatch, const QString &path);

signals:
    void changed();
    void overlayVisibleChanged();
    void overlayChanged();
    void pickerRequested(const QString &mode, const QString &filter, const QString &startDir,
                         const QString &requester);
    void profileChanged();
    void faceChanged();
    void faceGranted();
    void fingerprintChanged();
    void fingerprintGranted();
    void idleLockVisibleChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onTick();
    void submitPinBuffer();

private:
    enum class FingerprintMode { None, OwnerModal, AppOverlay, IdleLock };

    struct ForegroundInfo
    {
        HWND hwnd = nullptr;
        int pid = 0;
        QString path;
        QString name;
        QString aumid;
        bool valid = false;
    };

    struct ClosingState
    {
        QString ruleId;
        int pid = 0;
        QDateTime until;
    };

    void loadSettings();
    void saveSettings() const;
    void ensureDefaultRules();
    static bool parseRecord(const QJsonValue &value, LockPinRecord *out);
    static QJsonObject recordJson(const LockPinRecord &record);

    void handleForeground(HWND hwnd);
    void refreshLock();
    ForegroundInfo resolveForeground(HWND hwnd) const;
    static bool isOwnProcessWindow(HWND hwnd);
    static bool processGone(int pid);
    static bool hasVisibleTopLevelWindow(int pid);
    void pruneUnlocked();
    bool isUnlocked(const LockRule &rule, const ForegroundInfo &info);
    void beginUnlocked(const LockRule &rule, int pid);
    void showOverlay(const LockRule &rule, HWND targetHwnd, int pid);
    void hideOverlay();
    bool showIdleLockInternal(bool requireConfigured);
    QQuickWindow *activeSurfaceWindow() const;
    void forceOverlayForeground();
    void reassertOverlay();
    void updateOverlayGeometry();
    void updateSurfaceGeometry(QQuickWindow *window);
    HWND overlayHwnd() const;
    bool handlePinKeyPress(QKeyEvent *ke, bool lockScreenSurface);
    void startFingerprintVerify(FingerprintMode mode);
    void onFingerprintState(const QString &state, const QString &text);
    void onFingerprintVerified();
    void onFingerprintRetryTimeout();
    void finishFingerprintSuccess();
    bool anySurfaceVisible() const { return m_overlayVisible || m_idleLockVisible; }
    QString stageName() const;
    void setActionError(const QString &error);
    bool validatePinString(const QString &pin) const;
    bool verifyRulePin(const LockRule &rule, const QString &pin, QString *error);
    bool verifyAnswer(const QString &answer, QString *error);
    bool verifyRecoveryCode(const QString &code, QString *error);
    void resetPinForRule(const LockRule &rule, const QString &newPin);
    bool closingActive();
    FaceTemplateSet templatesForRule(const LockRule &rule) const;
    bool faceUsableForRule(const LockRule &rule) const;
    void startFaceVerify(const QString &targetId, bool overlayMode, const FaceTemplateSet &templates);
    void stopFaceVerifyWorker();
    void onFaceState(const QString &state, const QString &text);
    void onFaceVerified(float similarity);
    void onFaceEnrollStage(int stage, const QString &message, int captured);
    void onFaceEnrollDone(const QVector<QVector<float>> &templates);
    static void closeProcessWindows(int pid);
    static QString aumidForPid(DWORD pid);

    static LockService *s_active;
    static HWINEVENTHOOK s_hook;

    bool m_started = false;
    bool m_shuttingDown = false;
    bool m_migrated = false;

    bool m_hasPin = false;
    LockPinRecord m_pin;
    LockSecurityQuestion m_question;
    bool m_hasRecovery = false;
    LockPinRecord m_recovery;
    QList<LockRule> m_rules;
    int m_pinLength = 6;
    QDateTime m_pausedUntil;
    bool m_pausedUntilRestart = false;

    QHash<QString, int> m_unlockedPids;
    QHash<QString, PinGuard> m_guards;
    ForegroundInfo m_current;
    std::optional<LockRule> m_lockedRule;
    HWND m_lockedHwnd = nullptr;
    int m_lockedPid = 0;
    ClosingState m_closing;
    bool m_forcedTarget = false;
    HWND m_lastForeground = nullptr;
    bool m_wasPaused = false;

    QPointer<QQuickWindow> m_overlayWindow;
    QPointer<QQuickWindow> m_lockScreenWindow;
    bool m_overlayVisible = false;
    bool m_idleLockVisible = false;
    bool m_lockScreenRevealed = false;
    bool m_idleLockStandbyCovered = false;
    bool m_idleLockEnabled = true;
    int m_idleLockTimeoutSec = 300;
    QString m_profileName;
    QString m_profileAvatar;
    int m_profileAvatarRevision = 0;
    int m_lockScreenOriginX = 0;
    int m_lockScreenOriginY = 0;
    int m_lockScreenPrimaryWidth = 1920;
    int m_lockScreenPrimaryHeight = 1080;
    QString m_pinBuffer;
    QString m_overlayError;
    QString m_overlayQuestion;
    int m_shakeTick = 0;
    int m_lockScreenVerifyStarts = 0;
    int m_overlayCenterX = 0;
    int m_overlayCenterY = 0;

    enum class Stage { Pin, ResetQuestion, ResetRecovery, ResetNewPin };
    Stage m_stage = Stage::Pin;

    QString m_actionError;
    QString m_lastRecoveryCode;

    FaceService *m_faceService = nullptr;
    FaceTemplateSet m_face;
    bool m_faceEnabled = true;
    bool m_faceInheritMain = true;
    bool m_faceCameraAvailable = false;
    QString m_faceState = QStringLiteral("idle");
    QString m_faceStatusText;
    bool m_faceVerifyActive = false;
    QString m_faceVerifyTarget;
    bool m_faceOverlayMode = false;
    int m_faceEnrollStage = -1;
    QString m_faceEnrollTarget;
    int m_faceEnrollCaptured = 0;
    bool m_enrolling = false;
    ModelDownloader *m_faceModelDownloader = nullptr;
    bool m_faceModelReady = false;
    bool m_faceDownloadPendingEnroll = false;
    QDateTime m_mainFaceGrantUntil;
    void finishFaceSuccess();
    QTimer m_faceSuccessTimer;
    bool m_faceSuccessPending = false;
    bool m_faceSuccessOverlay = false;
    bool m_faceSuccessIdle = false;
    bool m_faceIdleMode = false;
    QString m_faceSuccessRuleId;
    int m_faceSuccessPid = 0;

    FingerprintService *m_fingerprintService = nullptr;
    bool m_fingerprintEnabled = true;
    QString m_fingerprintState = QStringLiteral("idle");
    QString m_fingerprintStatusText;
    bool m_fingerprintVerifyActive = false;
    FingerprintMode m_fingerprintMode = FingerprintMode::None;
    FingerprintMode m_fingerprintSuccessMode = FingerprintMode::None;
    QString m_fingerprintSuccessRuleId;
    int m_fingerprintSuccessPid = 0;
    QDateTime m_mainFingerprintGrantUntil;
    QTimer m_fingerprintSuccessTimer;
    QTimer m_fingerprintRetryTimer;

    QTimer m_tick;
};
