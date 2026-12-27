#include "core/LockService.h"

#include "core/FaceService.h"
#include "core/FingerprintService.h"
#include "core/ModelDownloader.h"
#include "core/Settings.h"
#include "core/Win32Util.h"

#include <bcrypt.h>
#include <appmodel.h>
#include <QQuickWindow>

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QKeyEvent>
#include <QLocale>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <cstring>
#include <vector>

extern "C" __declspec(dllimport) BOOL WINAPI EndTask(HWND hWnd, BOOL fShutDown, BOOL fForce);

#include "core/LockServiceInternal.h"

using namespace lockservice;

namespace {
bool isFaceTerminalState(const QString &state)
{
    return state == QStringLiteral("matched") || state == QStringLiteral("mismatch")
        || state == QStringLiteral("timeout") || state == QStringLiteral("unavailable")
        || state == QStringLiteral("error") || state == QStringLiteral("done");
}
} // namespace

FaceTemplateSet LockService::templatesForRule(const LockRule &rule) const
{
    if (rule.face && rule.face->isValid())
        return *rule.face;
    if (m_faceInheritMain && m_face.isValid())
        return m_face;
    return FaceTemplateSet();
}

bool LockService::faceUsableForRule(const LockRule &rule) const
{
    return m_faceModelReady && m_faceEnabled && m_faceCameraAvailable
        && templatesForRule(rule).isValid();
}

bool LockService::faceMainUsable() const
{
    return configured() && m_faceModelReady && m_faceEnabled && m_faceCameraAvailable
        && m_face.isValid();
}

bool LockService::faceModelDownloading() const
{
    return m_faceModelDownloader && m_faceModelDownloader->active();
}

int LockService::faceModelProgress() const
{
    return m_faceModelDownloader ? m_faceModelDownloader->progress() : 0;
}

QString LockService::faceModelStatusText() const
{
    if (m_faceModelReady)
        return QStringLiteral("人脸模型已就绪");
    if (!m_faceModelDownloader)
        return QStringLiteral("首次使用人脸识别将下载人脸模型（约 39 MB）");
    if (m_faceModelDownloader->active())
        return m_faceModelDownloader->statusText();
    if (!m_faceModelDownloader->errorText().isEmpty())
        return m_faceModelDownloader->errorText();
    return QStringLiteral("首次使用人脸识别将下载人脸模型（约 39 MB）");
}

void LockService::downloadFaceModels()
{
    if (m_faceModelReady) {
        emit faceChanged();
        return;
    }
    if (!m_faceModelDownloader)
        return;
    m_faceModelDownloader->start();
    emit faceChanged();
}

void LockService::cancelFaceModelDownload()
{
    m_faceDownloadPendingEnroll = false;
    if (m_faceModelDownloader && m_faceModelDownloader->active())
        m_faceModelDownloader->cancel();
    if (m_enrolling) {
        m_enrolling = false;
        m_faceEnrollStage = -1;
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
    }
    emit faceChanged();
}

bool LockService::overlayFaceUsable() const
{
    return m_overlayVisible && m_stage == Stage::Pin && m_lockedRule
        && faceUsableForRule(*m_lockedRule);
}

bool LockService::lockScreenFaceUsable() const
{
    return m_idleLockVisible && m_stage == Stage::Pin && faceMainUsable();
}

void LockService::stopFaceVerifyWorker()
{
    if (m_faceService)
        m_faceService->stop();
}

void LockService::startFaceVerify(const QString &targetId, bool overlayMode,
                                  const FaceTemplateSet &templates)
{
    if (!m_faceService || !templates.isValid())
        return;
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    m_mainFaceGrantUntil = QDateTime();
    m_faceVerifyTarget = targetId;
    m_faceOverlayMode = overlayMode;
    m_faceIdleMode = m_idleLockVisible && !overlayMode;
    m_faceVerifyActive = true;
    m_faceState = QStringLiteral("starting");
    m_faceStatusText = overlayMode ? QStringLiteral("正在启动人脸识别…")
                                   : QStringLiteral("正在启动人脸识别…");
    emit faceChanged();
    m_faceService->beginVerify(templates);
}

void LockService::beginFaceVerify(const QString &targetId)
{
    if (!m_faceService)
        return;
    if (targetId.isEmpty()) {
        if (!faceMainUsable()) {
            m_faceVerifyActive = false;
            m_faceState = QStringLiteral("idle");
            m_faceStatusText.clear();
            emit faceChanged();
            return;
        }
        m_faceVerifyTarget.clear();
        m_faceOverlayMode = false;
        startFaceVerify(QString(), false, m_face);
        return;
    }
    for (const LockRule &rule : m_rules) {
        if (rule.id != targetId)
            continue;
        if (!faceUsableForRule(rule))
            return;
        startFaceVerify(rule.id, m_lockedRule && m_lockedRule->id == rule.id,
                        templatesForRule(rule));
        return;
    }
}

void LockService::retryFaceVerify()
{
    if (!m_faceService)
        return;
    if (m_faceOverlayMode) {
        if (!m_overlayVisible || !m_lockedRule || m_stage != Stage::Pin)
            return;
        startFaceVerify(m_lockedRule->id, true, templatesForRule(*m_lockedRule));
        return;
    }
    if (m_faceIdleMode) {
        if (!m_idleLockVisible || m_stage != Stage::Pin)
            return;
        startFaceVerify(QString(), false, m_face);
        return;
    }
    if (!faceMainUsable()) {
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
        emit faceChanged();
        return;
    }
    m_faceVerifyTarget.clear();
    startFaceVerify(QString(), false, m_face);
}

void LockService::cancelFaceVerify()
{
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    if (m_faceService)
        m_faceService->stop();
    m_faceVerifyActive = false;
    m_faceState = QStringLiteral("idle");
    m_faceStatusText.clear();
    emit faceChanged();
}

void LockService::clearFaceGrant()
{
    m_mainFaceGrantUntil = QDateTime();
}

void LockService::beginFaceEnroll(const QString &targetId)
{
    if (!m_faceService)
        return;
    if (!configured()) {
        m_faceState = QStringLiteral("error");
        m_faceStatusText = QStringLiteral("请先设置 PIN");
        emit faceChanged();
        return;
    }
    if (!targetId.isEmpty()) {
        bool found = false;
        for (const LockRule &rule : m_rules) {
            if (rule.id == targetId) {
                found = true;
                break;
            }
        }
        if (!found) {
            m_faceState = QStringLiteral("error");
            m_faceStatusText = QStringLiteral("规则不存在");
            emit faceChanged();
            return;
        }
    }
    if (m_faceService)
        m_faceService->stop();
    m_faceVerifyActive = false;
    m_faceEnrollTarget = targetId;
    m_faceEnrollStage = 0;
    m_faceEnrollCaptured = 0;
    m_enrolling = true;
    if (!m_faceCameraAvailable) {
        m_enrolling = false;
        m_faceState = QStringLiteral("unavailable");
        m_faceStatusText = QStringLiteral("未检测到摄像头");
        emit faceChanged();
        return;
    }
    if (!m_faceModelReady) {
        m_faceDownloadPendingEnroll = true;
        m_faceState = QStringLiteral("downloading");
        m_faceStatusText = QStringLiteral("首次使用，正在下载人脸模型…");
        emit faceChanged();
        if (m_faceModelDownloader)
            m_faceModelDownloader->start();
        return;
    }
    m_faceState = QStringLiteral("starting");
    m_faceStatusText = QStringLiteral("正在启动摄像头…");
    emit faceChanged();
    m_faceService->beginEnroll();
}

void LockService::cancelFaceEnroll()
{
    const bool downloadingEnroll =
        m_faceDownloadPendingEnroll || m_faceState == QStringLiteral("downloading");
    if (m_enrolling || downloadingEnroll || m_faceState == QStringLiteral("enrolling")
        || m_faceState == QStringLiteral("starting")) {
        if (m_faceService)
            m_faceService->stop();
        if (downloadingEnroll && m_faceModelDownloader
            && m_faceModelDownloader->active()) {
            m_faceModelDownloader->cancel();
        }
        m_faceDownloadPendingEnroll = false;
        m_enrolling = false;
        m_faceEnrollStage = -1;
        m_faceEnrollTarget.clear();
        m_faceEnrollCaptured = 0;
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
        emit faceChanged();
    }
}

void LockService::deleteFace(const QString &targetId)
{
    if (targetId.isEmpty()) {
        m_face = FaceTemplateSet();
        if (m_faceOverlayMode && m_lockedRule) {
            const bool stillUsable = faceUsableForRule(*m_lockedRule);
            if (!stillUsable && m_faceVerifyActive) {
                stopFaceVerifyWorker();
                m_faceVerifyActive = false;
                m_faceState = QStringLiteral("idle");
                m_faceStatusText.clear();
            }
        }
    } else {
        for (LockRule &rule : m_rules) {
            if (rule.id == targetId) {
                rule.face.reset();
                break;
            }
        }
    }
    saveSettings();
    emit changed();
    emit faceChanged();
}

void LockService::setFaceEnabled(bool enabled)
{
    if (m_faceEnabled == enabled)
        return;
    m_faceEnabled = enabled;
    if (!enabled) {
        if (m_faceVerifyActive) {
            stopFaceVerifyWorker();
            m_faceVerifyActive = false;
            m_faceState = QStringLiteral("idle");
            m_faceStatusText.clear();
        }
    } else if (!m_faceModelReady) {
        bool hasTemplate = m_face.isValid();
        for (const LockRule &rule : m_rules) {
            if (rule.face && rule.face->isValid())
                hasTemplate = true;
        }
        if (hasTemplate && m_faceModelDownloader)
            m_faceModelDownloader->start();
    }
    saveSettings();
    emit changed();
    emit faceChanged();
}

void LockService::setFaceInheritMain(bool inherit)
{
    if (m_faceInheritMain == inherit)
        return;
    m_faceInheritMain = inherit;
    saveSettings();
    emit changed();
    emit faceChanged();
}

bool LockService::setFaceTemplates(const QString &targetId, const QVector<QVector<float>> &templates)
{
    FaceTemplateSet set;
    set.templates = FaceTemplates::normalizeTemplates(templates);
    if (!set.isValid())
        return false;
    if (targetId.isEmpty()) {
        m_face = set;
    } else {
        bool found = false;
        for (LockRule &rule : m_rules) {
            if (rule.id == targetId) {
                rule.face = set;
                found = true;
                break;
            }
        }
        if (!found)
            return false;
    }
    saveSettings();
    emit changed();
    emit faceChanged();
    return true;
}

void LockService::onFaceState(const QString &state, const QString &text)
{
    if (m_enrolling) {
        if (state == QStringLiteral("done")) {
            m_enrolling = false;
            m_faceState = state;
            m_faceStatusText = text;
            emit faceChanged();
            return;
        }
        // During enrollment, timeout/mismatch names don't apply; errors end enrollment.
        m_faceState = state;
        m_faceStatusText = text;
        if (state == QStringLiteral("error") || state == QStringLiteral("unavailable")) {
            m_enrolling = false;
            m_faceVerifyActive = false;
            m_faceEnrollStage = -1;
        }
        emit faceChanged();
        return;
    }
    m_faceState = state;
    m_faceStatusText = text;
    if ((isFaceTerminalState(state) && state != QStringLiteral("matched"))
        || state == QStringLiteral("idle"))
        m_faceVerifyActive = false;
    emit faceChanged();
}

void LockService::onFaceVerified(float similarity)
{
    Q_UNUSED(similarity);
    if (!m_faceVerifyActive)
        return;
    m_faceVerifyActive = false;
    // Hold the matched ("check") state briefly before unlocking / granting
    // so the UI can show the check mark in place of the smiley.
    constexpr int kFaceSuccessHoldMs = 650;
    m_faceSuccessPending = true;
    m_faceSuccessOverlay = m_faceOverlayMode;
    m_faceSuccessIdle = m_faceIdleMode;
    m_faceSuccessRuleId = m_lockedRule ? m_lockedRule->id : QString();
    m_faceSuccessPid = m_lockedPid;
    m_faceSuccessTimer.start(kFaceSuccessHoldMs);
}

void LockService::finishFaceSuccess()
{
    if (!m_faceSuccessPending)
        return;
    m_faceSuccessPending = false;
    if (m_faceSuccessOverlay) {
        if (!m_overlayVisible || m_stage != Stage::Pin || !m_lockedRule
            || m_lockedRule->id != m_faceSuccessRuleId)
            return;
        const LockRule rule = *m_lockedRule;
        const int pid = m_faceSuccessPid;
        m_guards.remove(guardKeyForRule(rule));
        beginUnlocked(rule, pid);
        hideOverlay();
        return;
    }
    if (m_faceSuccessIdle) {
        if (!m_idleLockVisible || m_stage != Stage::Pin)
            return;
        m_guards.remove(QStringLiteral("global"));
        hideIdleLock();
        return;
    }
    m_mainFaceGrantUntil = QDateTime::currentDateTime().addSecs(15);
    emit faceGranted();
}

void LockService::onFaceEnrollStage(int stage, const QString &message, int captured)
{
    m_faceEnrollStage = stage;
    m_faceEnrollCaptured = captured;
    if (!message.isEmpty())
        m_faceStatusText = message;
    emit faceChanged();
}

void LockService::onFaceEnrollDone(const QVector<QVector<float>> &templates)
{
    const QString target = m_faceEnrollTarget;
    const FaceTemplateSet set = [&]() {
        FaceTemplateSet s;
        s.templates = FaceTemplates::normalizeTemplates(templates);
        return s;
    }();
    if (!set.isValid())
        return;
    if (target.isEmpty()) {
        m_face = set;
    } else {
        for (LockRule &rule : m_rules) {
            if (rule.id == target) {
                rule.face = set;
                break;
            }
        }
    }
    m_enrolling = false;
    saveSettings();
    emit changed();
    emit faceChanged();
}

bool LockService::fingerprintAvailable() const
{
    if (!m_fingerprintService)
        return false;
    const FingerprintService::Availability a = m_fingerprintService->availability();
    return a.serviceRunning && a.devicePresent;
}

bool LockService::fingerprintEnrolled() const
{
    return m_fingerprintService && m_fingerprintService->availability().enrolled;
}

bool LockService::fingerprintUsable() const
{
    return m_fingerprintEnabled && fingerprintAvailable() && fingerprintEnrolled();
}

bool LockService::overlayFingerprintUsable() const
{
    return m_overlayVisible && m_stage == Stage::Pin && m_lockedRule && fingerprintUsable();
}

bool LockService::lockScreenFingerprintUsable() const
{
    return m_idleLockVisible && m_stage == Stage::Pin && fingerprintUsable();
}

void LockService::startFingerprintVerify(FingerprintMode mode)
{
    if (!m_fingerprintService || !fingerprintUsable())
        return;
    if (m_fingerprintVerifyActive)
        return;
    m_fingerprintRetryTimer.stop();
    m_fingerprintSuccessTimer.stop();
    if (mode == FingerprintMode::OwnerModal)
        m_mainFingerprintGrantUntil = QDateTime();
    m_fingerprintMode = mode;
    m_fingerprintVerifyActive = true;
    m_fingerprintState = QStringLiteral("starting");
    m_fingerprintStatusText = QStringLiteral("正在启动指纹验证…");
    emit fingerprintChanged();
    m_fingerprintService->beginVerify();
}

void LockService::beginFingerprintVerify()
{
    if (!fingerprintUsable()) {
        m_fingerprintVerifyActive = false;
        m_fingerprintState = QStringLiteral("idle");
        m_fingerprintStatusText.clear();
        emit fingerprintChanged();
        return;
    }
    if (m_fingerprintService && m_fingerprintService->verifying()) {
        m_fingerprintService->stop();
        m_fingerprintVerifyActive = false;
    }
    startFingerprintVerify(FingerprintMode::OwnerModal);
}

void LockService::retryFingerprintVerify()
{
    FingerprintMode mode = FingerprintMode::OwnerModal;
    if (m_overlayVisible && m_stage == Stage::Pin)
        mode = FingerprintMode::AppOverlay;
    else if (m_idleLockVisible && m_stage == Stage::Pin)
        mode = FingerprintMode::IdleLock;
    if (!fingerprintUsable()) {
        m_fingerprintVerifyActive = false;
        m_fingerprintState = QStringLiteral("idle");
        m_fingerprintStatusText.clear();
        emit fingerprintChanged();
        return;
    }
    m_fingerprintRetryTimer.stop();
    if (m_fingerprintService && m_fingerprintService->verifying())
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    startFingerprintVerify(mode);
}

void LockService::beginLockScreenVerify()
{
    if (!m_idleLockVisible || m_stage != Stage::Pin || m_idleLockStandbyCovered)
        return;
    ++m_lockScreenVerifyStarts;
    if (faceMainUsable()) {
        if (m_faceVerifyActive)
            stopFaceVerifyWorker();
        m_faceSuccessTimer.stop();
        m_faceSuccessPending = false;
        m_faceVerifyActive = false;
        m_faceVerifyTarget.clear();
        m_faceOverlayMode = false;
        startFaceVerify(QString(), false, m_face);
    }
    if (fingerprintUsable()) {
        if (m_fingerprintService && m_fingerprintService->verifying())
            m_fingerprintService->stop();
        m_fingerprintRetryTimer.stop();
        m_fingerprintVerifyActive = false;
        startFingerprintVerify(FingerprintMode::IdleLock);
    }
}

void LockService::cancelFingerprintVerify()
{
    m_fingerprintSuccessTimer.stop();
    m_fingerprintRetryTimer.stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    m_fingerprintState = QStringLiteral("idle");
    m_fingerprintStatusText.clear();
    emit fingerprintChanged();
}

void LockService::clearFingerprintGrant()
{
    m_mainFingerprintGrantUntil = QDateTime();
}

void LockService::setFingerprintEnabled(bool enabled)
{
    if (m_fingerprintEnabled == enabled)
        return;
    m_fingerprintEnabled = enabled;
    if (!enabled) {
        cancelFingerprintVerify();
    } else if (m_overlayVisible && m_stage == Stage::Pin
               && fingerprintUsable() && !m_fingerprintVerifyActive) {
        startFingerprintVerify(FingerprintMode::AppOverlay);
    }
    saveSettings();
    emit changed();
    emit fingerprintChanged();
}

void LockService::onFingerprintState(const QString &state, const QString &text)
{
    m_fingerprintState = state;
    m_fingerprintStatusText = text;
    if (state != QStringLiteral("matched") && state != QStringLiteral("starting")
        && state != QStringLiteral("scanning")) {
        m_fingerprintVerifyActive = false;
    }
    emit fingerprintChanged();
    if (state == QStringLiteral("mismatch") && fingerprintUsable()
        && (m_fingerprintMode == FingerprintMode::OwnerModal
            || (anySurfaceVisible() && m_stage == Stage::Pin))) {
        m_fingerprintRetryTimer.start(800);
    }
}

void LockService::onFingerprintRetryTimeout()
{
    if (!fingerprintUsable())
        return;
    if (m_fingerprintMode == FingerprintMode::OwnerModal) {
        if (!m_fingerprintVerifyActive)
            startFingerprintVerify(FingerprintMode::OwnerModal);
        return;
    }
    if (m_overlayVisible && m_stage == Stage::Pin) {
        if (!m_fingerprintVerifyActive)
            startFingerprintVerify(FingerprintMode::AppOverlay);
        return;
    }
    if (m_idleLockVisible && m_stage == Stage::Pin) {
        if (!m_fingerprintVerifyActive)
            startFingerprintVerify(FingerprintMode::IdleLock);
        return;
    }
}

void LockService::onFingerprintVerified()
{
    if (!m_fingerprintVerifyActive)
        return;
    m_fingerprintVerifyActive = false;
    m_fingerprintRetryTimer.stop();
    m_fingerprintSuccessMode = m_fingerprintMode;
    m_fingerprintSuccessRuleId = m_lockedRule ? m_lockedRule->id : QString();
    m_fingerprintSuccessPid = m_lockedPid;
    constexpr int kFingerprintSuccessHoldMs = 650;
    m_fingerprintSuccessTimer.start(kFingerprintSuccessHoldMs);
}

void LockService::finishFingerprintSuccess()
{
    const FingerprintMode mode = m_fingerprintSuccessMode;
    m_fingerprintSuccessMode = FingerprintMode::None;
    if (mode == FingerprintMode::AppOverlay) {
        if (!m_overlayVisible || m_stage != Stage::Pin || !m_lockedRule
            || m_lockedRule->id != m_fingerprintSuccessRuleId)
            return;
        if (m_faceVerifyActive && (m_faceOverlayMode || m_faceIdleMode))
            cancelFaceVerify();
        const LockRule rule = *m_lockedRule;
        const int pid = m_fingerprintSuccessPid;
        m_guards.remove(guardKeyForRule(rule));
        beginUnlocked(rule, pid);
        hideOverlay();
        return;
    }
    if (mode == FingerprintMode::IdleLock) {
        if (!m_idleLockVisible || m_stage != Stage::Pin)
            return;
        if (m_faceVerifyActive && m_faceIdleMode)
            cancelFaceVerify();
        m_guards.remove(QStringLiteral("global"));
        hideIdleLock();
        return;
    }
    if (mode == FingerprintMode::OwnerModal) {
        if (m_faceVerifyActive && !m_faceOverlayMode && !m_faceIdleMode)
            cancelFaceVerify();
        m_mainFingerprintGrantUntil = QDateTime::currentDateTime().addSecs(15);
        emit fingerprintGranted();
    }
}
