#include "shell/ShellController.h"

#include "core/AppRegistry.h"
#include "core/EverythingSearch.h"
#include "core/MetroTokens.h"
#include "core/NotificationService.h"
#include "core/BatteryAlertService.h"
#include "core/RunService.h"
#include "core/TaskManagerService.h"
#include "core/StateService.h"
#include "core/RoutineService.h"
#include "core/IdleLockPolicy.h"
#include "core/LockService.h"
#include "core/WallpaperService.h"
#include "core/UnlockService.h"
#include "core/UsageService.h"
#include "core/CaptureLog.h"
#include "core/CaptureService.h"
#include "core/CursorService.h"
#include "core/MagnifierService.h"
#include "core/NearbyTransferService.h"
#include "core/AwayService.h"
#include "core/MarkdownRenderer.h"
#include "core/FeelService.h"
#include "core/FileManagerService.h"
#include "core/FilePickerService.h"
#include "core/PickerIpcService.h"
#include "core/FileTransferService.h"
#include "core/FolderAssociation.h"
#include "core/MediaAssociation.h"
#include "core/FileShellWatcher.h"
#include "core/ShellChangeWatcher.h"
#include "core/FileDialogWatcher.h"
#include "core/DesktopIconService.h"
#include "core/DesktopShellHost.h"
#include "core/WindowRaise.h"
#include "core/TrayProbe.h"
#include "core/IconProvider.h"
#include "core/Settings.h"
#include "core/WindowTracker.h"
#include "shell/AppBar.h"
#include "shell/HotkeyHook.h"
#include "shell/NativeTaskbar.h"

#include <combaseapi.h>
#include <roapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <winstring.h>

#include <QAbstractAnimation>
#include <QAbstractNativeEventFilter>
#include <QVariantAnimation>
#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDrag>
#include <QEasingCurve>
#include <QMimeData>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QStyleHints>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QPolygonF>
#include <QPropertyAnimation>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickWindow>
#include <QScreen>
#include <QWindow>
#include <QQmlEngine>
#include <QSettings>
#include <QScreen>
#include <QSet>
#include <QSystemTrayIcon>
#include <QUrl>
#include <QVariantMap>

#include <functional>
#include "shell/ShellControllerSupport.h"

using namespace tendershell;
void ShellController::setAccent(const QString &name)
{
    m_settings->setAccent(name);
}

void ShellController::setReducedMotion(bool value)
{
    m_settings->setReducedMotion(value);
}

void ShellController::setCloseOnLaunch(bool value)
{
    m_settings->setCloseOnLaunch(value);
}

void ShellController::setFileManagerShowHidden(bool value)
{
    if (m_settings->fileManagerShowHidden() == value)
        return;
    m_settings->setFileManagerShowHidden(value);
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.service)
            e.service->refresh();
    }
    emit settingsChanged();
}

void ShellController::setAutostart(bool value)
{
    m_settings->setAutostart(value);
}

void ShellController::setHotkeyStartEnabled(bool value)
{
    m_settings->setHotkeyStart(value ? QStringLiteral("win") : QStringLiteral("off"));
}

void ShellController::setHotkeyCharmsEnabled(bool value)
{
    m_settings->setHotkeyCharms(value ? QStringLiteral("win+c") : QStringLiteral("off"));
}

bool ShellController::hotkeySettingsEnabled() const
{
    return m_settings->hotkeySettings() == QStringLiteral("win+s");
}

void ShellController::setHotkeySettingsEnabled(bool value)
{
    m_settings->setHotkeySettings(value ? QStringLiteral("win+s") : QStringLiteral("off"));
}

void ShellController::setHotkeyNotificationsEnabled(bool value)
{
    m_settings->setHotkeyNotifications(value ? QStringLiteral("win+n") : QStringLiteral("off"));
}

void ShellController::setSwitcherAltTab(bool value)
{
    m_settings->setSwitcherAltTab(value);
}

void ShellController::setSwitcherWinTab(bool value)
{
    m_settings->setSwitcherWinTab(value);
}

void ShellController::setSwitcherThumbnails(bool value)
{
    m_settings->setSwitcherThumbnails(value);
}

void ShellController::setTaskbarMode(const QString &mode)
{
    m_settings->setTaskbarMode(mode);
}

bool ShellController::notifyTakeover() const
{
    return m_settings->notifyTakeover();
}

bool ShellController::soundEnabled() const
{
    return m_settings->soundEnabled();
}

bool ShellController::hotkeyRunEnabled() const
{
    return m_settings->hotkeyRun() == QStringLiteral("win+r");
}

QVariantList ShellController::runCandidates() const
{
    return m_runService ? m_runService->candidates() : QVariantList();
}

QString ShellController::runHintMode() const
{
    return m_runService ? m_runService->hintMode() : QString();
}

QString ShellController::runHintText() const
{
    return m_runService ? m_runService->hintText() : QString();
}

QString ShellController::runError() const
{
    return m_runService ? m_runService->error() : QString();
}

QString ShellController::runQuery() const
{
    return m_runService ? m_runService->query() : QString();
}

void ShellController::setHotkeyRunEnabled(bool enabled)
{
    m_settings->setHotkeyRun(enabled ? QStringLiteral("win+r") : QStringLiteral("off"));
}

bool ShellController::hotkeyTaskMgrEnabled() const
{
    return m_settings->hotkeyTaskMgr() == QStringLiteral("win+t");
}

void ShellController::setHotkeyTaskMgrEnabled(bool enabled)
{
    m_settings->setHotkeyTaskMgr(enabled ? QStringLiteral("win+t") : QStringLiteral("off"));
}

QVariantList ShellController::taskManagerTasks() const
{
    return m_taskManager ? m_taskManager->tasks() : QVariantList();
}

int ShellController::taskManagerCpu() const
{
    return m_taskManager ? m_taskManager->systemCpuPercent() : 0;
}

int ShellController::taskManagerMemoryUsedMb() const
{
    return m_taskManager ? m_taskManager->memoryUsedMb() : 0;
}

int ShellController::taskManagerMemoryTotalMb() const
{
    return m_taskManager ? m_taskManager->memoryTotalMb() : 0;
}

QString ShellController::taskManagerError() const
{
    return m_taskManager ? m_taskManager->error() : QString();
}

QVariantList ShellController::stateEntries() const
{
    QVariantList list = m_states ? m_states->entries() : QVariantList();
    for (QVariant &v : list) {
        QVariantMap map = v.toMap();
        const QString state = map.value(QStringLiteral("state")).toString();
        map.insert(QStringLiteral("stateLabel"), StateService::labelForState(state));
        map.insert(QStringLiteral("colorHex"),
                   metrotokens::colorFor(StateService::accentForState(state)));
        v = map;
    }
    return list;
}

QVariantList ShellController::statePresets() const
{
    QVariantList list;
    for (const StateService::StateToken &entry : StateService::states()) {
        const QString accent = QString::fromLatin1(entry.accent);
        QVariantMap map;
        map.insert(QStringLiteral("name"), QString::fromLatin1(entry.name));
        map.insert(QStringLiteral("label"), QString::fromUtf8(entry.label));
        map.insert(QStringLiteral("color"), metrotokens::colorFor(accent));
        map.insert(QStringLiteral("accent"), accent);
        map.insert(QStringLiteral("onAccent"), metrotokens::onAccentFor(accent));
        list.push_back(map);
    }
    return list;
}

QString ShellController::stateError() const
{
    return m_states ? m_states->lastError() : QString();
}

bool ShellController::addState(const QString &date, const QString &title, const QString &state)
{
    return m_states && m_states->addState(date, title, state);
}

bool ShellController::updateState(const QString &id, const QString &date, const QString &title,
                                  const QString &state)
{
    return m_states && m_states->updateState(id, date, title, state);
}

bool ShellController::removeState(const QString &id)
{
    return m_states && m_states->removeState(id);
}

bool ShellController::moveState(const QString &id, int delta)
{
    return m_states && m_states->moveState(id, delta);
}

bool ShellController::pinState(const QString &id)
{
    return m_states && m_states->pinState(id);
}

QVariantList ShellController::routines() const
{
    return m_routines ? m_routines->routines() : QVariantList();
}

QString ShellController::routineError() const
{
    return m_routines ? m_routines->lastError() : QString();
}

bool ShellController::addRoutine(const QString &title, const QString &time, const QString &repeat,
                                 const QString &date, const QVariantList &days, bool skipNext)
{
    return m_routines && m_routines->addRoutine(title, time, repeat, date, days, skipNext);
}

bool ShellController::updateRoutine(const QString &id, const QString &title, const QString &time,
                                    const QString &repeat, const QString &date,
                                    const QVariantList &days, bool skipNext)
{
    return m_routines
        && m_routines->updateRoutine(id, title, time, repeat, date, days, skipNext);
}

bool ShellController::removeRoutine(const QString &id)
{
    return m_routines && m_routines->removeRoutine(id);
}

bool ShellController::setRoutineDone(const QString &id, bool done)
{
    return m_routines && m_routines->setRoutineDone(id, done);
}

bool ShellController::completeReminder(const QString &routineId)
{
    return m_routines && m_routines->completeReminder(routineId);
}

bool ShellController::snoozeReminder(const QString &routineId, int minutes)
{
    return m_routines && m_routines->snoozeReminder(routineId, minutes);
}

bool ShellController::skipNextReminder(const QString &routineId)
{
    return m_routines && m_routines->skipNextReminder(routineId);
}

bool ShellController::dismissMissedReminder(const QString &routineId)
{
    return m_routines && m_routines->dismissMissed(routineId);
}

bool ShellController::endTask(int pid)
{
    return m_taskManager && m_taskManager->endTask(pid);
}

void ShellController::showRun(const QString &initialQuery)
{
    if (!m_runWindow || !m_runService || lockActive())
        return;
    if (m_runWindow->isVisible()) {
        forceForeground(m_runWindow);
        return;
    }
    closeFlyout();
    closeNotificationCenter();
    hideContextMenu();
    if (m_startWindow && m_startWindow->isVisible())
        hideStart();
    if (m_pageWindow && m_pageWindow->isVisible())
        closePage();
    rememberForeground();
    m_runService->prepare();
    if (!initialQuery.isEmpty())
        m_runService->setQuery(initialQuery);
    updateRunWindowGeometry();
    m_runWindow->show();
    forceForeground(m_runWindow);
}

void ShellController::closeRun()
{
    if (!m_runWindow || !m_runWindow->isVisible() || m_runHiding)
        return;
    if (m_runService)
        m_runService->rememberLastInput();
    m_runHiding = true;
    m_runWindow->hide();
    m_runHiding = false;
    restorePreviousForeground();
}

void ShellController::setRunQuery(const QString &query)
{
    if (m_runService)
        m_runService->setQuery(query);
}

void ShellController::browseRunHistory(int delta)
{
    if (m_runService)
        m_runService->browseHistory(delta);
}

bool ShellController::runSelectedCandidate()
{
    if (!m_runService || !m_runWindow)
        return false;
    m_runHiding = true;
    const bool ok = m_runService->executeSelected();
    if (ok) {
        if (m_runWindow->isVisible())
            m_runWindow->hide();
    } else {
        updateRunWindowGeometry();
    }
    m_runHiding = false;
    return ok;
}

bool ShellController::runRawInput(const QString &text, bool asAdmin)
{
    if (!m_runService || !m_runWindow)
        return false;
    if (m_runService->query() != text)
        m_runService->setQuery(text);
    m_runHiding = true;
    const bool ok = m_runService->executeRaw(asAdmin);
    if (ok) {
        if (m_runWindow->isVisible())
            m_runWindow->hide();
    } else {
        updateRunWindowGeometry();
    }
    m_runHiding = false;
    return ok;
}

void ShellController::updateRunWindowGeometry()
{
    if (!m_runWindow || !m_runService)
        return;
    const bool hasError = !m_runService->error().isEmpty();
    const int h = 72 + (hasError ? 28 : 0); // pad 12*2 + input 48 (+ error 20 + gap 8)
    const int w = 560;
    QRect avail;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        avail = screen->availableGeometry();
    else
        avail = primaryGeometry();
    m_runWindow->setGeometry(avail.x() + 16, avail.y() + avail.height() - h - 24, w, h);
}

void ShellController::hideRunWindow(bool restoreForeground)
{
    if (!m_runWindow || !m_runWindow->isVisible())
        return;
    if (m_runService)
        m_runService->rememberLastInput();
    m_runHiding = true;
    m_runWindow->hide();
    m_runHiding = false;
    if (restoreForeground)
        restorePreviousForeground();
}

bool ShellController::notifyBusy() const
{
    return m_notifyService && m_notifyService->busy();
}

QString ShellController::notifyError() const
{
    return m_notifyService ? m_notifyService->error() : QString();
}

QVariantList ShellController::notifications() const
{
    QVariantList out;
    if (!m_transferNoticeState.isEmpty() && m_transferToastVisible)
        out.push_back(transferNoticeItem());
    if (m_routines) {
        const QVariantList reminders = m_routines->activeReminders();
        for (const QVariant &value : reminders) {
            const QVariantMap r = value.toMap();
            // Offline-missed reminders never pop as live toasts; they live in
            // the notification center history until the user handles them.
            if (r.value(QStringLiteral("missed")).toBool())
                continue;
            QVariantMap map;
            map.insert(QStringLiteral("kind"), QStringLiteral("routine"));
            map.insert(QStringLiteral("routineId"), r.value(QStringLiteral("id")));
            map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
            map.insert(QStringLiteral("appId"), QString());
            map.insert(QStringLiteral("appName"), QStringLiteral("提醒"));
            map.insert(QStringLiteral("title"), r.value(QStringLiteral("title")));
            map.insert(QStringLiteral("body"), r.value(QStringLiteral("body")));
            map.insert(QStringLiteral("repeat"), r.value(QStringLiteral("repeat")));
            map.insert(QStringLiteral("timeText"), r.value(QStringLiteral("time")));
            map.insert(QStringLiteral("missed"), false);
            map.insert(QStringLiteral("missedAt"), QString());
            map.insert(QStringLiteral("iconKey"), QString());
            out.push_back(map);
        }
    }
    if (m_notifyService)
        out.append(m_notifyService->notifications());
    if (!m_awayNotifications.isEmpty())
        out += m_awayNotifications;
    if (m_capture && m_capture->toastVisible()) {
        const QString key = QStringLiteral("capture:%1").arg(m_captureToastSerial);
        const bool captureError = m_capture->toastError();
        const QString captureBody = m_capture->toastText();
        const bool recordError = captureError && captureBody.startsWith(QStringLiteral("录屏"));
        QVariantMap map;
        map.insert(QStringLiteral("key"), key);
        map.insert(QStringLiteral("kind"), QStringLiteral("capture"));
        map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
        map.insert(QStringLiteral("appId"), QString());
        map.insert(QStringLiteral("appName"), captureError
                   ? QStringLiteral("截屏与录屏 · 失败") : QStringLiteral("截屏与录屏"));
        map.insert(QStringLiteral("title"), captureError
                   ? (recordError ? QStringLiteral("录屏失败") : QStringLiteral("保存失败"))
                   : QStringLiteral("Tender 截屏"));
        map.insert(QStringLiteral("body"), captureBody);
        map.insert(QStringLiteral("timeText"),
                   QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")));
        map.insert(QStringLiteral("iconKey"), QString());
        map.insert(QStringLiteral("captureKey"), key);
        map.insert(QStringLiteral("captureFolder"), m_capture->toastFolder());
        map.insert(QStringLiteral("captureFileName"), m_capture->toastFileName());
        map.insert(QStringLiteral("captureError"), m_capture->toastError());
        map.insert(QStringLiteral("timestamp"), QDateTime::currentSecsSinceEpoch());
        out.push_back(map);
    }
    return out;
}

QVariantList ShellController::notificationHistory() const
{
    QVariantList out;
    if (m_routines) {
        const QVariantList reminders = m_routines->activeReminders();
        for (const QVariant &value : reminders) {
            const QVariantMap r = value.toMap();
            QVariantMap map;
            const QString routineId = r.value(QStringLiteral("id")).toString();
            map.insert(QStringLiteral("key"), QStringLiteral("routine:") + routineId);
            map.insert(QStringLiteral("kind"), QStringLiteral("routine"));
            map.insert(QStringLiteral("routineId"), routineId);
            map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
            map.insert(QStringLiteral("appId"), QString());
            map.insert(QStringLiteral("appName"), QStringLiteral("提醒"));
            map.insert(QStringLiteral("title"), r.value(QStringLiteral("title")));
            map.insert(QStringLiteral("body"), r.value(QStringLiteral("body")));
            map.insert(QStringLiteral("repeat"), r.value(QStringLiteral("repeat")));
            map.insert(QStringLiteral("timeText"), r.value(QStringLiteral("time")));
            map.insert(QStringLiteral("missed"), r.value(QStringLiteral("missed")));
            map.insert(QStringLiteral("missedAt"), r.value(QStringLiteral("missedAt")));
            map.insert(QStringLiteral("iconKey"), QString());
            map.insert(QStringLiteral("timestamp"), 0);
            out.push_back(map);
        }
    }
    if (!m_transferNoticeState.isEmpty())
        out.push_back(transferNoticeItem());
    if (m_notifyService)
        out.append(m_notifyService->history());
    return out;
}

void ShellController::setNotifyTakeover(bool enabled)
{
    if (m_notifyService)
        m_notifyService->setEnabled(enabled);
}

void ShellController::setSoundEnabled(bool enabled)
{
    m_settings->setSoundEnabled(enabled);
}

void ShellController::previewSound(const QString &kind)
{
    SoundService::playByName(kind);
}

void ShellController::playNotificationSound(SoundService::Kind kind)
{
    if (m_settings && m_settings->soundEnabled())
        SoundService::play(kind);
}

void ShellController::activateNotification(uint id)
{
    if (m_notifyService)
        m_notifyService->dismiss(id, true);
}

void ShellController::dismissNotification(uint id)
{
    if (m_notifyService)
        m_notifyService->dismiss(id, false);
}

void ShellController::hideNotification(uint id)
{
    if (m_notifyService)
        m_notifyService->hide(id);
}

void ShellController::onAwayPeerMessage(const QString &sessionId, const QString &messageId,
                                        const QString &peerDeviceId, const QString &peerName,
                                        const QString &text, const QString &via)
{
    if (sessionId.isEmpty())
        return;
    const bool viewingThisSession = !lockActive()
                                    && (m_page == QStringLiteral("away")
                                        || m_page == QStringLiteral("nearby"))
                                    && m_pageWindow && m_pageWindow->isVisible()
                                    && m_awayViewingSession == sessionId;
    if (viewingThisSession)
        return;
    QString preview = MarkdownRenderer::toPreviewText(text).simplified();
    if (preview.isEmpty())
        preview = QStringLiteral("收到一条消息");
    if (preview.size() > 120)
        preview = preview.left(119) + QChar(0x2026);
    const QString key = QStringLiteral("away:") + sessionId;
    const QDateTime now = QDateTime::currentDateTime();
    QVariantMap map;
    map.insert(QStringLiteral("key"), key);
    map.insert(QStringLiteral("kind"), QStringLiteral("away"));
    map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
    map.insert(QStringLiteral("appId"), QStringLiteral("Tender.Away"));
    map.insert(QStringLiteral("appName"),
               via == QLatin1String("courier") ? QStringLiteral("附近 · 对方信使")
               : (via == QLatin1String("file") ? QStringLiteral("附近 · 文件")
                                               : QStringLiteral("附近")));
    map.insert(QStringLiteral("title"),
               peerName.isEmpty() ? QStringLiteral("对方来信") : peerName);
    map.insert(QStringLiteral("body"), preview);
    map.insert(QStringLiteral("timeText"), now.toString(QStringLiteral("HH:mm")));
    map.insert(QStringLiteral("timestamp"), now.toSecsSinceEpoch());
    map.insert(QStringLiteral("iconKey"), QString());
    map.insert(QStringLiteral("sessionId"), sessionId);
    map.insert(QStringLiteral("messageId"), messageId);
    map.insert(QStringLiteral("peerDeviceId"), peerDeviceId);
    map.insert(QStringLiteral("via"), via);
    bool replaced = false;
    for (int i = 0; i < m_awayNotifications.size(); ++i) {
        if (m_awayNotifications.at(i).toMap().value(QStringLiteral("key")).toString() == key) {
            m_awayNotifications[i] = map;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        m_awayNotifications.append(map);
    while (m_awayNotifications.size() > 8)
        m_awayNotifications.removeFirst();
    playNotificationSound(SoundService::Kind::AwayMessage);
    emit notificationsChanged();
    updateNotificationWindow();
}

void ShellController::hideAwayNotification(const QString &key)
{
    bool removed = false;
    for (int i = m_awayNotifications.size() - 1; i >= 0; --i) {
        if (m_awayNotifications.at(i).toMap().value(QStringLiteral("key")).toString() == key) {
            m_awayNotifications.removeAt(i);
            removed = true;
        }
    }
    if (!removed)
        return;
    emit notificationsChanged();
    updateNotificationWindow();
}

void ShellController::activateAwayNotification(const QString &key)
{
    QString sessionId;
    QString peerDeviceId;
    bool removed = false;
    for (int i = 0; i < m_awayNotifications.size(); ++i) {
        const QVariantMap map = m_awayNotifications.at(i).toMap();
        if (map.value(QStringLiteral("key")).toString() == key) {
            sessionId = map.value(QStringLiteral("sessionId")).toString();
            peerDeviceId = map.value(QStringLiteral("peerDeviceId")).toString();
            m_awayNotifications.removeAt(i);
            removed = true;
            break;
        }
    }
    if (removed) {
        emit notificationsChanged();
        updateNotificationWindow();
    }
    if (sessionId.isEmpty() || !m_away || lockActive())
        return;
    m_away->requestOpenSession(sessionId, peerDeviceId);
    if (m_page == QStringLiteral("away") && m_pageWindow && m_pageWindow->isVisible())
        return; // Already open; Away.openRequestChanged navigates in place.
    openPage(QStringLiteral("away"));
}

void ShellController::setAwayViewingSession(const QString &sessionId)
{
    if (m_awayViewingSession == sessionId)
        return;
    m_awayViewingSession = sessionId;
    if (sessionId.isEmpty())
        return;
    const QString key = QStringLiteral("away:") + sessionId;
    bool removed = false;
    for (int i = m_awayNotifications.size() - 1; i >= 0; --i) {
        if (m_awayNotifications.at(i).toMap().value(QStringLiteral("key")).toString() == key) {
            m_awayNotifications.removeAt(i);
            removed = true;
        }
    }
    if (!removed)
        return;
    emit notificationsChanged();
    updateNotificationWindow();
}

void ShellController::activateCaptureNotification()
{
    if (m_capture)
        m_capture->revealToastFile();
}

void ShellController::dismissCaptureToast()
{
    if (m_capture)
        m_capture->dismissToast();
}

void ShellController::showTestNotification()
{
    if (m_notifyService)
        m_notifyService->injectTestNotification();
    MessageBeep(MB_ICONASTERISK);
}

bool ShellController::batteryTakeover() const
{
    return m_settings && m_settings->batteryTakeover();
}

int ShellController::batteryLowThreshold() const
{
    if (m_batteryAlert)
        return m_batteryAlert->effectiveThreshold();
    return m_settings ? m_settings->batteryLowThreshold()
                      : BatteryAlertState::kDefaultThreshold;
}

int ShellController::batteryLowThresholdMin() const
{
    return BatteryAlertState::minimumForCritical(m_batteryAlert ? m_batteryAlert->criticalLevel()
                                                                : -1);
}

QString ShellController::batteryAlertError() const
{
    return m_batteryAlert ? m_batteryAlert->lastError() : QString();
}

void ShellController::setBatteryTakeover(bool enabled)
{
    if (m_settings)
        m_settings->setBatteryTakeover(enabled);
}

void ShellController::setBatteryLowThreshold(int threshold)
{
    if (m_settings)
        m_settings->setBatteryLowThreshold(threshold);
}

void ShellController::testBatteryNotification()
{
    showBatterySimulation(qMax(0, batteryLowThreshold() - 1));
}

void ShellController::showBatterySimulation(int percent)
{
    const int threshold = batteryLowThreshold();
    if (m_notifyService)
        m_notifyService->injectBatteryNotification(qBound(0, percent, 100), threshold);
    playNotificationSound(SoundService::Kind::BatteryLow);
}

void ShellController::dismissTransientSurfaces()
{
    if (m_startClosing) {
        m_startClosing = false;
        m_startRestoreForeground = true;
        emit startClosingChanged();
    }
    if (m_startWindow && m_startWindow->isVisible())
        m_startWindow->hide();
    if (m_charmsClosing) {
        m_charmsClosing = false;
        emit charmsClosingChanged();
    }
    if (m_charmsWindow && m_charmsWindow->isVisible())
        m_charmsWindow->hide();
    if (m_switcherWindow && m_switcherWindow->isVisible())
        hideSwitcher();
    m_flyoutAutoHideTimer.stop();
    m_flyoutQuick = false;
    if (m_flyoutClosing) {
        m_flyoutClosing = false;
        emit flyoutClosingChanged();
    }
    if (m_flyoutWindow && m_flyoutWindow->isVisible())
        m_flyoutWindow->hide();
    if (m_trayMenuClosing) {
        m_trayMenuClosing = false;
        emit trayMenuClosingChanged();
    }
    if (m_trayMenuWindow && m_trayMenuWindow->isVisible())
        m_trayMenuWindow->hide();
    if (m_notificationCenterClosing) {
        m_notificationCenterClosing = false;
        emit notificationCenterClosingChanged();
    }
    if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
        m_notificationCenterWindow->hide();
    if (m_runWindow && m_runWindow->isVisible())
        hideRunWindow(false);
    if (m_clipboardWindow && m_clipboardWindow->isVisible())
        hideClipboardPanelInternal(false);
    closePageInternal(false);
}

void ShellController::openSystemSettings(const QString &section)
{
    QString uri;
    if (section == QStringLiteral("wifi"))
        uri = QStringLiteral("ms-settings:network-wifi");
    else if (section == QStringLiteral("bluetooth"))
        uri = QStringLiteral("ms-settings:bluetooth");
    else if (section == QStringLiteral("batterysaver"))
        uri = QStringLiteral("ms-settings:batterysaver");
    else if (section == QStringLiteral("sound"))
        uri = QStringLiteral("ms-settings:sound");
    else if (section == QStringLiteral("display"))
        uri = QStringLiteral("ms-settings:display");
    else if (section == QStringLiteral("hotspot"))
        uri = QStringLiteral("ms-settings:network-mobilehotspot");
    else if (section == QStringLiteral("signinoptions"))
        uri = QStringLiteral("ms-settings:signinoptions");
    if (uri.isEmpty())
        return;
    dismissTransientSurfaces();
    winraise::launchAndRaise([uri](DWORD *) { return QDesktopServices::openUrl(QUrl(uri)); });
}

void ShellController::updateBatteryState(bool present, bool acConnected, bool charging, int percent)
{
    if (m_batteryAlert)
        m_batteryAlert->updateBattery(present, acConnected, charging, percent);
}

void ShellController::updateNotificationWindow()
{
    if (!m_notifyWindow)
        return;
    const int count = qMin(4, notifications().size());
    if (count <= 0) {
        if (m_notifyAnim)
            m_notifyAnim->stop();
        if (m_notifyWindow->isVisible())
            m_notifyWindow->hide();
        return;
    }
    constexpr int kCardHeight = 148;
    constexpr int kGap = 10;
    constexpr int kPad = 12;
    const int w = 392;
    const int h = kPad * 2 + count * kCardHeight + (count - 1) * kGap;
    QRect avail;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        avail = screen->availableGeometry();
    else
        avail = primaryGeometry();
    const int marginX = 16;
    const int marginY = 24;
    const QRect target(avail.x() + avail.width() - w - marginX,
                       avail.y() + avail.height() - h - marginY, w, h);
    if (!m_notifyWindow->isVisible()) {
        if (m_notifyAnim)
            m_notifyAnim->stop();
        m_notifyWindow->setGeometry(target);
        m_notifyWindow->show();
        m_notifyWindow->raise();
        return;
    }
    const QRect current = m_notifyWindow->geometry();
    if (current == target)
        return;
    if (!m_notifyAnim) {
        m_notifyAnim = new QVariantAnimation(this);
        connect(m_notifyAnim, &QVariantAnimation::valueChanged, this,
                [this, target](const QVariant &value) {
                    if (!m_notifyWindow)
                        return;
                    const int hh = value.toInt();
                    m_notifyWindow->setGeometry(target.x(), target.bottom() + 1 - hh,
                                                target.width(), hh);
                });
    }
    m_notifyAnim->stop();
    m_notifyAnim->setDuration(m_settings->reducedMotion() ? 1 : 180);
    QEasingCurve curve(QEasingCurve::OutBack);
    curve.setOvershoot(1.04);
    m_notifyAnim->setEasingCurve(curve);
    m_notifyAnim->setStartValue(current.height());
    m_notifyAnim->setEndValue(target.height());
    m_notifyAnim->start();
}

QString ShellController::themeMode() const
{
    return m_settings->themeMode();
}

bool ShellController::darkTheme() const
{
    const QString mode = m_settings->themeMode();
    if (mode == QStringLiteral("dark"))
        return true;
    if (mode == QStringLiteral("light"))
        return false;
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                  QSettings::NativeFormat);
    const int light = reg.value(QStringLiteral("AppsUseLightTheme"), 1).toInt();
    return light == 0;
}

void ShellController::setThemeMode(const QString &mode)
{
    m_settings->setThemeMode(mode);
}

void ShellController::applyTheme()
{
    const bool d = darkTheme();
    if (d != m_appliedDark) {
        m_appliedDark = d;
        emit themeChanged();
    }
    if (!m_engine)
        return;
    if (QObject *expressive = m_engine->singletonInstance<QObject *>(
            QStringLiteral("Tender"), QStringLiteral("Expressive"))) {
        if (expressive->property("dark").toBool() != d)
            expressive->setProperty("dark", d);
    }
}
