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
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QKeyEvent>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

extern "C" __declspec(dllimport) BOOL WINAPI EndTask(HWND hWnd, BOOL fShutDown, BOOL fForce);

#include "core/LockServiceInternal.h"

using namespace lockservice;

QString LockService::lockScreenUserName() const
{
    const QString name = m_profileName.trimmed();
    return name.isEmpty() ? QString::fromUtf8(kLockScreenName) : name;
}

QString LockService::lockScreenUserInitial() const
{
    const QString name = lockScreenUserName().trimmed();
    if (name.isEmpty())
        return QStringLiteral("T");
    return name.left(1).toUpper();
}

void LockService::setProfileName(const QString &name)
{
    const QString next = name.trimmed().left(64);
    if (m_profileName == next)
        return;
    m_profileName = next;
    saveSettings();
    emit profileChanged();
    emit overlayChanged();
}

QString LockService::profileAvatarUrl() const
{
    if (m_profileAvatar.isEmpty())
        return QString();
    return QStringLiteral("image://profileavatar/%1").arg(m_profileAvatarRevision);
}

bool LockService::setProfileAvatarFromFile(const QString &sourcePath)
{
    const QString source = QDir::toNativeSeparators(sourcePath.trimmed());
    if (source.isEmpty() || !QFileInfo::exists(source))
        return false;
    QImageReader reader(source);
    if (!reader.canRead())
        return false;
    const QString suffix = QFileInfo(source).suffix().toLower();
    static const QStringList allowed = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("bmp")
    };
    if (!allowed.contains(suffix))
        return false;
    const QString ext = suffix == QStringLiteral("jpeg") ? QStringLiteral("jpg") : suffix;
    const QDir dir(Settings::configDir());
    dir.mkpath(QStringLiteral("."));
    const QString dest = dir.filePath(QStringLiteral("profile-avatar.") + ext);
    const bool sameFile = QFileInfo(source).absoluteFilePath().compare(
                              QFileInfo(dest).absoluteFilePath(), Qt::CaseInsensitive) == 0;
    if (!sameFile) {
        QFile::remove(dest);
        if (!QFile::copy(source, dest)) {
            const QImage image(source);
            if (image.isNull() || !image.save(dest))
                return false;
        }
    }
    for (const QString &oldExt : {QStringLiteral("png"), QStringLiteral("jpg"),
                                  QStringLiteral("webp"), QStringLiteral("bmp")}) {
        const QString oldPath = dir.filePath(QStringLiteral("profile-avatar.") + oldExt);
        if (oldPath.compare(dest, Qt::CaseInsensitive) != 0)
            QFile::remove(oldPath);
    }
    const QString normalized = QDir::toNativeSeparators(dest);
    if (m_profileAvatar != normalized) {
        m_profileAvatar = normalized;
        saveSettings();
    }
    ++m_profileAvatarRevision;
    emit profileChanged();
    emit overlayChanged();
    return true;
}

bool LockService::setProfileAvatarFromCrop(const QString &sourcePath, double cxNorm,
                                           double cyNorm, double radiusNorm)
{
    const QString source = QDir::toNativeSeparators(sourcePath.trimmed());
    if (source.isEmpty() || !QFileInfo::exists(source))
        return false;
    const QString suffix = QFileInfo(source).suffix().toLower();
    static const QStringList allowed = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("bmp")
    };
    if (!allowed.contains(suffix))
        return false;
    if (!std::isfinite(cxNorm) || !std::isfinite(cyNorm) || !std::isfinite(radiusNorm))
        return false;
    QImage image;
    {
        // Scope the reader so its file handle is closed before we may
        // overwrite the destination (source can be the stored avatar itself).
        QImageReader reader(source);
        reader.setAutoTransform(true);
        if (!reader.canRead())
            return false;
        image = reader.read();
    }
    if (image.isNull() || image.width() < 8 || image.height() < 8)
        return false;
    const double width = image.width();
    const double height = image.height();
    const double radiusPx = radiusNorm * width;
    if (radiusPx < 2.0)
        return false;
    const double cxPx = std::clamp(cxNorm, 0.0, 1.0) * width;
    const double cyPx = std::clamp(cyNorm, 0.0, 1.0) * height;
    // Square crop centred on the circle, clamped inside the image.
    const double side = std::min({radiusPx * 2.0, width, height});
    if (side < 4.0)
        return false;
    const double left = std::clamp(cxPx - side / 2.0, 0.0, width - side);
    const double top = std::clamp(cyPx - side / 2.0, 0.0, height - side);
    const QRect cropRect(qRound(left), qRound(top), qRound(side), qRound(side));
    if (cropRect.width() < 4 || cropRect.height() < 4)
        return false;
    const QImage cropped = image.copy(cropRect);
    const int outputSide = 512;
    QImage out(outputSide, outputSide, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QPainterPath clip;
    clip.addEllipse(QRectF(0.0, 0.0, outputSide, outputSide));
    painter.setClipPath(clip);
    painter.drawImage(QRectF(0.0, 0.0, outputSide, outputSide), cropped);
    painter.end();
    const QDir dir(Settings::configDir());
    dir.mkpath(QStringLiteral("."));
    const QString dest = dir.filePath(QStringLiteral("profile-avatar.png"));
    QSaveFile file(dest);
    if (!file.open(QIODevice::WriteOnly) || !out.save(&file, "PNG")) {
        file.cancelWriting();
        return false;
    }
    if (!file.commit())
        return false;
    for (const QString &oldExt : {QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                  QStringLiteral("webp"), QStringLiteral("bmp")}) {
        QFile::remove(dir.filePath(QStringLiteral("profile-avatar.") + oldExt));
    }
    const QString normalized = QDir::toNativeSeparators(dest);
    if (m_profileAvatar != normalized) {
        m_profileAvatar = normalized;
        saveSettings();
    }
    ++m_profileAvatarRevision;
    emit profileChanged();
    emit overlayChanged();
    return true;
}

void LockService::clearProfileAvatar()
{
    const QDir dir(Settings::configDir());
    for (const QString &ext : {QStringLiteral("png"), QStringLiteral("jpg"),
                               QStringLiteral("webp"), QStringLiteral("bmp")})
        QFile::remove(dir.filePath(QStringLiteral("profile-avatar.") + ext));
    if (m_profileAvatar.isEmpty())
        return;
    m_profileAvatar.clear();
    ++m_profileAvatarRevision;
    saveSettings();
    emit profileChanged();
    emit overlayChanged();
}

void LockService::setIdleLockEnabled(bool enabled)
{
    if (m_idleLockEnabled == enabled)
        return;
    m_idleLockEnabled = enabled;
    saveSettings();
    emit changed();
}

void LockService::setIdleLockTimeoutSec(int seconds)
{
    const int clamped = qBound(60, seconds, 86400);
    if (m_idleLockTimeoutSec == clamped)
        return;
    m_idleLockTimeoutSec = clamped;
    saveSettings();
    emit changed();
}

bool LockService::showIdleLock()
{
    return showIdleLockInternal(true);
}

void LockService::previewIdleLock()
{
    showIdleLockInternal(false);
}

void LockService::revealLockScreen()
{
    if (!m_idleLockVisible || m_lockScreenRevealed || m_idleLockStandbyCovered)
        return;
    m_lockScreenRevealed = true;
    emit overlayChanged();
    // Revealing the panel is an explicit user action: start every usable
    // biometric factor right away, exactly like the app-lock overlay (the
    // quiet cover page itself never opens the camera or fingerprint sensor).
    beginLockScreenVerify();
}

void LockService::collapseLockScreen()
{
    if (!m_idleLockVisible || !m_lockScreenRevealed || m_idleLockStandbyCovered)
        return;
    m_lockScreenRevealed = false;
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    // Going back to the cover stops any recognition the revealed panel started.
    if (m_faceVerifyActive || m_faceIdleMode || m_faceOverlayMode)
        cancelFaceVerify();
    if (m_fingerprintVerifyActive
        || m_fingerprintMode == FingerprintMode::IdleLock
        || m_fingerprintMode == FingerprintMode::AppOverlay)
        cancelFingerprintVerify();
    emit overlayChanged();
}

bool LockService::showIdleLockInternal(bool requireConfigured)
{
    if (m_idleLockVisible)
        return true;
    if (m_overlayVisible)
        return false;
    if (requireConfigured && !configured())
        return false;
    if (m_lockScreenWindow)
        updateSurfaceGeometry(m_lockScreenWindow);
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_lockScreenRevealed = false;
    m_idleLockStandbyCovered = false;
    m_idleLockVisible = true;

    // The idle lock screen is a lock, not an app-access prompt: unlike the
    // app-lock overlay it must never start face / fingerprint recognition on
    // its own (camera + sensor stay off). Recognition begins only when the
    // user clicks the biometric indicator (beginLockScreenVerify()).
    // Reset the state BEFORE the window becomes visible so the first frame
    // is this idle lock, not the hidden window's last presented frame.
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    m_faceSuccessIdle = false;
    if (m_faceService)
        m_faceService->stop();
    m_faceVerifyActive = false;
    m_faceIdleMode = false;
    m_faceOverlayMode = false;
    m_faceState = QStringLiteral("idle");
    m_faceStatusText.clear();
    emit faceChanged();

    m_fingerprintRetryTimer.stop();
    m_fingerprintSuccessTimer.stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    m_fingerprintState = QStringLiteral("idle");
    m_fingerprintStatusText.clear();
    emit fingerprintChanged();

    m_lastForeground = nullptr;
    if (m_lockScreenWindow) {
        m_lockScreenWindow->show();
        m_lockScreenWindow->raise();
    }
    forceOverlayForeground();
    emit idleLockVisibleChanged();
    emit overlayChanged();
    emit changed();
    return true;
}

void LockService::setIdleLockStandbyCovered(bool covered)
{
    if (!m_idleLockVisible)
        covered = false;
    if (m_idleLockStandbyCovered == covered)
        return;
    m_idleLockStandbyCovered = covered;
    if (!covered)
        return; // Reveal: ShellController re-asserts focus right after.
    // The black standby curtain now owns the screen. Drop any in-progress
    // PIN / reset / biometric state so keys typed in the dark are swallowed
    // and waking lands on the PIN root with recognition off.
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_lockScreenRevealed = false;
    m_stage = Stage::Pin;
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    m_faceSuccessIdle = false;
    if (m_faceService)
        m_faceService->stop();
    m_faceVerifyActive = false;
    m_faceIdleMode = false;
    m_faceOverlayMode = false;
    m_faceState = QStringLiteral("idle");
    m_faceStatusText.clear();
    emit faceChanged();
    m_fingerprintRetryTimer.stop();
    m_fingerprintSuccessTimer.stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    m_fingerprintState = QStringLiteral("idle");
    m_fingerprintStatusText.clear();
    emit fingerprintChanged();
    emit overlayChanged();
}

void LockService::hideIdleLock()
{
    if (!m_idleLockVisible)
        return;
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    m_faceSuccessIdle = false;
    m_fingerprintSuccessTimer.stop();
    m_fingerprintRetryTimer.stop();
    if (m_faceService)
        m_faceService->stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_faceVerifyActive = false;
    m_faceIdleMode = false;
    m_faceState = QStringLiteral("idle");
    m_faceStatusText.clear();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    m_fingerprintState = QStringLiteral("idle");
    m_fingerprintStatusText.clear();
    m_lockScreenRevealed = false;
    m_idleLockStandbyCovered = false;
    m_idleLockVisible = false;
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_mainFaceGrantUntil = QDateTime();
    m_mainFingerprintGrantUntil = QDateTime();
    m_lastForeground = nullptr;
    emit idleLockVisibleChanged();
    emit overlayChanged();
    emit changed();
    emit faceChanged();
    emit fingerprintChanged();
    // Hide one frame later so Qt Quick repaints the reset state first; the
    // hidden window's retained frame would otherwise (e.g. the "matched"
    // check mark) flash when the lock screen is shown again.
    if (m_lockScreenWindow && m_lockScreenWindow->isVisible()) {
        m_lockScreenWindow->update();
        QPointer<QQuickWindow> win(m_lockScreenWindow);
        QTimer::singleShot(40, this, [this, win]() {
            if (win && !m_idleLockVisible && win->isVisible())
                win->hide();
        });
    }
}
