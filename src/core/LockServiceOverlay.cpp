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

HWND LockService::overlayHwnd() const
{
    if (!m_overlayWindow)
        return nullptr;
    return reinterpret_cast<HWND>(m_overlayWindow->winId());
}

void LockService::updateSurfaceGeometry(QQuickWindow *window)
{
    if (!window)
        return;
    QRect vg;
    for (QScreen *screen : QGuiApplication::screens())
        vg = vg.united(screen->geometry());
    if (vg.isEmpty())
        vg = QRect(0, 0, 1920, 1080);
    window->setGeometry(vg);
    const QScreen *primary = QGuiApplication::primaryScreen();
    const QRect pg = primary ? primary->geometry() : vg;
    m_overlayCenterX = pg.center().x() - vg.x();
    m_overlayCenterY = pg.center().y() - vg.y();
    m_lockScreenOriginX = pg.x() - vg.x();
    m_lockScreenOriginY = pg.y() - vg.y();
    m_lockScreenPrimaryWidth = pg.width();
    m_lockScreenPrimaryHeight = pg.height();
}

void LockService::updateOverlayGeometry()
{
    updateSurfaceGeometry(m_overlayWindow);
}

QQuickWindow *LockService::activeSurfaceWindow() const
{
    if (m_idleLockVisible && m_lockScreenWindow)
        return m_lockScreenWindow;
    if (m_overlayVisible && m_overlayWindow)
        return m_overlayWindow;
    return nullptr;
}

void LockService::forceOverlayForeground()
{
    if (m_idleLockStandbyCovered)
        return;
    QQuickWindow *surface = activeSurfaceWindow();
    if (!surface)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(surface->winId());
    if (!hwnd)
        return;
    const HWND fg = GetForegroundWindow();
    DWORD fgThread = 0;
    if (fg)
        fgThread = GetWindowThreadProcessId(fg, nullptr);
    const DWORD cur = GetCurrentThreadId();
    const bool attached = fgThread && fgThread != cur
        && AttachThreadInput(cur, fgThread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (attached)
        AttachThreadInput(cur, fgThread, FALSE);
    if (m_stage == Stage::Pin)
        SetFocus(hwnd);
    surface->requestActivate();
}

void LockService::reassertOverlay()
{
    // While the standby curtain covers the lock screen, raising / focusing the
    // lock window would put it above the black curtain and defeat standby.
    if (m_idleLockStandbyCovered)
        return;
    QQuickWindow *surface = activeSurfaceWindow();
    if (!surface)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(surface->winId());
    if (!hwnd)
        return;
    if (GetForegroundWindow() != hwnd)
        forceOverlayForeground();
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void LockService::showOverlay(const LockRule &rule, HWND targetHwnd, int pid)
{
    if (!m_overlayWindow) {
        qWarning("LockService: overlay window is not available");
        return;
    }
    if (m_overlayVisible)
        return;
    m_lockedRule = rule;
    m_lockedHwnd = targetHwnd;
    m_lockedPid = pid;
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_overlayVisible = true;

    // Prepare the new lock's state (rule name, face/fingerprint scanning)
    // BEFORE the window becomes visible. The show() + foreground handoff can
    // block for hundreds of ms while the target app is still busy starting;
    // the hidden window keeps its last presented frame until QML renders the
    // new one, so state set after show() lets the previous lock's last frame
    // (e.g. the "matched" check mark) linger on screen, then flip to scanning.
    updateOverlayGeometry();
    m_faceVerifyTarget.clear();
    m_faceOverlayMode = false;
    m_faceIdleMode = false;
    if (faceUsableForRule(rule)) {
        startFaceVerify(rule.id, true, templatesForRule(rule));
    } else {
        m_faceVerifyActive = false;
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
    }
    emit faceChanged();
    cancelFingerprintVerify();
    if (fingerprintUsable()) {
        startFingerprintVerify(FingerprintMode::AppOverlay);
    } else {
        m_fingerprintMode = FingerprintMode::None;
        emit fingerprintChanged();
    }
    emit overlayChanged();

    m_overlayWindow->show();
    m_overlayWindow->raise();
    m_lastForeground = GetForegroundWindow();

    forceOverlayForeground();
    emit overlayVisibleChanged();
    emit changed();
}

void LockService::hideOverlay()
{
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    const bool wasVisible = m_overlayVisible;
    m_overlayVisible = false;
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_lockedRule.reset();
    m_lockedHwnd = nullptr;
    m_lockedPid = 0;
    m_mainFaceGrantUntil = QDateTime();
    m_mainFingerprintGrantUntil = QDateTime();
    m_faceSuccessIdle = false;
    m_fingerprintSuccessTimer.stop();
    m_fingerprintRetryTimer.stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    if (!m_fingerprintState.isEmpty() && m_fingerprintState != QStringLiteral("idle")) {
        m_fingerprintState = QStringLiteral("idle");
        m_fingerprintStatusText.clear();
        emit fingerprintChanged();
    } else {
        m_fingerprintState = QStringLiteral("idle");
        m_fingerprintStatusText.clear();
    }
    if (m_faceVerifyActive || m_faceOverlayMode) {
        stopFaceVerifyWorker();
        m_faceVerifyActive = false;
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
        emit faceChanged();
    }
    if (wasVisible) {
        emit overlayVisibleChanged();
        emit overlayChanged();
        emit changed();
        // Hide one frame later so Qt Quick repaints the reset (neutral)
        // state first. A hidden window keeps its last presented frame, and
        // the next lock's show() would otherwise flash that frame — e.g. the
        // "matched" check mark left by this unlock — for as long as the
        // foreground handoff blocks on a still-starting target app.
        if (m_overlayWindow && m_overlayWindow->isVisible()) {
            m_overlayWindow->update();
            QPointer<QQuickWindow> win(m_overlayWindow);
            QTimer::singleShot(40, this, [this, win]() {
                if (win && !m_overlayVisible && win->isVisible())
                    win->hide();
            });
        }
    } else if (m_overlayWindow) {
        // keep state consistent even if the window was already hidden
    }
}

void LockService::handleForeground(HWND hwnd)
{
    if (!m_started || m_shuttingDown || m_forcedTarget)
        return;
    m_lastForeground = hwnd;
    if (m_idleLockVisible) {
        reassertOverlay();
        return;
    }
    if (!configured() && !m_forcedTarget)
        return;
    if (paused()) {
        if (m_overlayVisible)
            hideOverlay();
        return;
    }
    if (m_overlayVisible) {
        if (isOwnProcessWindow(hwnd)) {
            if (hwnd != overlayHwnd())
                reassertOverlay();
            return;
        }
        // The target app or another window stole foreground: keep the overlay and take focus back.
        const ForegroundInfo next = resolveForeground(hwnd);
        if (next.valid)
            m_current = next;
        reassertOverlay();
        if (m_lockedPid > 0 && processGone(m_lockedPid))
            hideOverlay();
        return;
    }
    if (isOwnProcessWindow(hwnd))
        return;
    if (closingActive())
        return;
    pruneUnlocked();
    m_current = resolveForeground(hwnd);
    if (!m_current.valid)
        return;
    refreshLock();
}

void LockService::refreshLock()
{
    if (!m_started || m_shuttingDown || m_forcedTarget)
        return;
    if (m_idleLockVisible)
        return;
    if (!configured() || paused() || m_overlayVisible || !m_current.valid)
        return;
    for (const LockRule &rule : m_rules) {
        if (!rule.enabled)
            continue;
        bool hit = false;
        if (rule.kind == QStringLiteral("package"))
            hit = packageMatches(rule.match, m_current.aumid);
        else
            hit = exeMatches(rule.match, m_current.path);
        if (!hit)
            continue;
        if (isUnlocked(rule, m_current))
            return;
        showOverlay(rule, m_current.hwnd, m_current.pid);
        return;
    }
}

void LockService::onTick()
{
    if (!m_started || m_shuttingDown)
        return;
    const bool nowPaused = paused();
    if (m_wasPaused && !nowPaused)
        m_lastForeground = nullptr;
    if (nowPaused != m_wasPaused) {
        m_wasPaused = nowPaused;
        emit changed();
    }
    if (nowPaused) {
        if (m_overlayVisible)
            hideOverlay();
        return;
    }
    if (m_idleLockVisible) {
        reassertOverlay();
        return;
    }
    if (!configured() && !m_forcedTarget)
        return;
    if (m_forcedTarget) {
        if (m_overlayVisible)
            reassertOverlay();
        return;
    }
    const HWND fg = GetForegroundWindow();
    if (m_overlayVisible) {
        if (m_lockedPid > 0 && processGone(m_lockedPid)) {
            hideOverlay();
            return;
        }
        if (fg != overlayHwnd())
            reassertOverlay();
        if (const HWND hwnd = overlayHwnd()) {
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return;
    }
    if (!m_closing.ruleId.isEmpty()) {
        closingActive();
        return;
    }
    if (fg && fg != m_lastForeground) {
        m_lastForeground = fg;
        handleForeground(fg);
    }
}

bool LockService::closingActive()
{
    if (m_closing.ruleId.isEmpty())
        return false;
    if (m_closing.pid <= 0 || processGone(m_closing.pid)) {
        if (m_closing.pid <= 0 || m_current.pid == m_closing.pid)
            m_current = ForegroundInfo();
        m_closing = ClosingState();
        m_lastForeground = nullptr;
        if (m_overlayVisible)
            hideOverlay();
        return false;
    }
    if (QDateTime::currentDateTime() >= m_closing.until) {
        m_closing = ClosingState();
        m_lastForeground = nullptr;
        return false;
    }
    if (m_overlayVisible)
        hideOverlay();
    return true;
}

void LockService::closeProcessWindows(int pid)
{
    struct Ctx { DWORD pid; } ctx{static_cast<DWORD>(pid)};
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto *c = reinterpret_cast<Ctx *>(param);
        DWORD wpid = 0;
        GetWindowThreadProcessId(hwnd, &wpid);
        if (wpid != c->pid)
            return TRUE;
        if (!PostMessageW(hwnd, WM_CLOSE, 0, 0))
            EndTask(hwnd, FALSE, FALSE);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
}

void LockService::exitLockedApp()
{
    if (!m_lockedRule)
        return;
    const LockRule rule = *m_lockedRule;
    const int pid = m_lockedPid;
    if (pid > 0)
        closeProcessWindows(pid);
    m_unlockedPids.remove(rule.id);
    if (pid > 0) {
        m_closing.ruleId = rule.id;
        m_closing.pid = pid;
        m_closing.until = QDateTime::currentDateTime().addSecs(10);
    }
    hideOverlay();
    emit changed();
}

void LockService::reassertOverlayFocus()
{
    reassertOverlay();
}

bool LockService::eventFilter(QObject *watched, QEvent *event)
{
    const bool watchedOverlay = watched == m_overlayWindow && m_overlayVisible;
    const bool watchedLockScreen = watched == m_lockScreenWindow && m_idleLockVisible;
    if (watchedLockScreen && m_idleLockStandbyCovered
        && (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease))
        return true; // black standby curtain is up: swallow wake keys
    if (watchedLockScreen && event->type() == QEvent::KeyPress && m_lockScreenRevealed
        && m_stage != Stage::Pin) {
        // Esc backs out of the revealed panel (reset stages included) to the
        // quiet cover page; the Pin stage is handled in handlePinKeyPress().
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape && !ke->isAutoRepeat()) {
            collapseLockScreen();
            return true;
        }
    }
    if ((watchedOverlay || watchedLockScreen) && event->type() == QEvent::KeyPress
        && m_stage == Stage::Pin) {
        auto *ke = static_cast<QKeyEvent *>(event);
        return handlePinKeyPress(ke, watchedLockScreen);
    }
    return QObject::eventFilter(watched, event);
}

bool LockService::handlePinKeyPress(QKeyEvent *ke, bool lockScreenSurface)
{
    if (ke->isAutoRepeat())
        return true;
    const int key = ke->key();
    // Esc on the idle lock panel goes back to the quiet cover page (stops
    // recognition, clears the PIN / reset state); on the cover it does nothing.
    if (lockScreenSurface && key == Qt::Key_Escape) {
        if (m_lockScreenRevealed)
            collapseLockScreen();
        return true;
    }
    // Directional keys mirror the swipe gestures: Up = swipe up (reveal the
    // panel from the cover), Down = swipe down (collapse the panel back to the
    // cover). The opposite direction in each state is a no-op — up and down
    // are inverse actions, not interchangeable.
    if (lockScreenSurface && key == Qt::Key_Up) {
        if (!m_lockScreenRevealed)
            revealLockScreen(); // reveals + starts every usable biometric factor
        return true;
    }
    if (lockScreenSurface && key == Qt::Key_Down) {
        if (m_lockScreenRevealed)
            collapseLockScreen();
        return true;
    }
    const QString text = ke->text();
    const bool pinChar = text.size() == 1 && isAsciiAlnum(text.at(0));
    // The idle lock opens on a quiet cover page; any key (letters, digits,
    // Space, Enter, arrows, modifiers, ...) brings up the unlock panel first.
    // Typing a PIN character on the cover only reveals the panel (the PIN
    // path cancels biometrics anyway); every other key reveals the panel AND
    // starts every usable biometric factor, like the app-lock overlay.
    const bool revealedByThisKey = lockScreenSurface && !m_lockScreenRevealed;
    if (revealedByThisKey) {
        if (pinChar || key == Qt::Key_Backspace) {
            m_lockScreenRevealed = true;
            emit overlayChanged();
        } else {
            revealLockScreen(); // reveals + beginLockScreenVerify()
            if (key == Qt::Key_Space)
                return true;
        }
    }
    if (key == Qt::Key_Space && lockScreenSurface) {
        // Idle lock screen shortcut: Space starts every usable biometric factor,
        // exactly like clicking the indicator (never on the app-lock overlay,
        // which starts recognition automatically).
        beginLockScreenVerify();
        return true;
    }
    // PIN entry cancels biometric recognition; keys that merely revealed the
    // panel (Enter on the cover, arrows, modifiers, ...) keep it running.
    const bool keepJustStartedBiometrics = revealedByThisKey && !pinChar
        && key != Qt::Key_Backspace;
    if (!keepJustStartedBiometrics) {
        if (m_faceVerifyActive && (m_faceOverlayMode || m_faceIdleMode))
            cancelFaceVerify();
        if (m_fingerprintVerifyActive
            && (m_fingerprintMode == FingerprintMode::AppOverlay
                || m_fingerprintMode == FingerprintMode::IdleLock))
            cancelFingerprintVerify();
    }
    if (key == Qt::Key_Backspace) {
        if (!m_pinBuffer.isEmpty()) {
            m_pinBuffer.chop(1);
            emit overlayChanged();
        }
        return true;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        // Enter on the cover page only reveals the panel; don't scold an
        // empty PIN buffer.
        if (!(revealedByThisKey && m_pinBuffer.isEmpty()))
            submitPinBuffer();
        return true;
    }
    if (key == Qt::Key_Escape)
        return true;
    if (pinChar) {
        if (m_pinBuffer.size() < m_pinLength) {
            m_pinBuffer.append(text.at(0));
            emit overlayChanged();
            if (m_pinBuffer.size() >= m_pinLength)
                submitPinBuffer();
        }
        return true;
    }
    return true;
}
