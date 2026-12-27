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

QString LockService::lockScreenUserInitial() const
{
    const QString name = m_lockScreenUserName.trimmed();
    if (name.isEmpty())
        return QStringLiteral("T");
    return name.left(1).toUpper();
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

void LockService::captureLockBackground()
{
    // Snapshot the current virtual desktop before the lock window covers it.
    // Kept in memory only; never written to disk.
    QImage image;
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw > 0 && vh > 0) {
        HDC screen = GetDC(nullptr);
        if (screen) {
            HDC mem = CreateCompatibleDC(screen);
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = vw;
            bi.bmiHeader.biHeight = -vh;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bmp && bits) {
                HGDIOBJ old = SelectObject(mem, bmp);
                if (BitBlt(mem, 0, 0, vw, vh, screen, vx, vy, SRCCOPY | CAPTUREBLT)) {
                    image = QImage(vw, vh, QImage::Format_RGB32);
                    if (!image.isNull())
                        std::memcpy(image.bits(), bits, static_cast<size_t>(vw) * vh * 4);
                }
                SelectObject(mem, old);
            }
            if (bmp)
                DeleteObject(bmp);
            DeleteDC(mem);
            ReleaseDC(nullptr, screen);
        }
    }
    if (image.isNull()) {
        wchar_t path[MAX_PATH]{};
        if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, path, 0) && path[0]) {
            const QImage wall(QString::fromWCharArray(path));
            if (!wall.isNull())
                image = wall;
        }
    }
    if (image.isNull()) {
        // Last resort: a non-black gradient so the lock screen never goes pure black.
        image = QImage(64, 64, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            const int r = 27 + (42 - 27) * y / 63;
            const int g = 26 + (39 - 26) * y / 63;
            const int b = 34 + (51 - 34) * y / 63;
            for (int x = 0; x < image.width(); ++x)
                line[x] = qRgb(r, g, b);
        }
    }
    m_lockBackground = image;
    ++m_lockBackgroundToken;
    emit lockScreenBackgroundChanged();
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
    if (m_lockScreenWindow) {
        captureLockBackground();
        updateSurfaceGeometry(m_lockScreenWindow);
    }
    m_lockScreenUserName = QString::fromUtf8(kLockScreenName);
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
    emit lockScreenBackgroundChanged();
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
