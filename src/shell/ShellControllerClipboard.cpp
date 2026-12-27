#include "shell/ShellController.h"

#include "core/ClipboardService.h"
#include "core/FileManagerService.h"
#include "core/Settings.h"
#include "core/WindowTracker.h"
#include "shell/HotkeyHook.h"
#include "shell/ShellControllerSupport.h"

#include <QCursor>
#include <QGuiApplication>
#include <QMetaObject>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QVariant>

using namespace tendershell;

bool ShellController::hotkeyClipboardEnabled() const
{
    return m_settings && m_settings->hotkeyClipboard() == QStringLiteral("win+v");
}

void ShellController::setHotkeyClipboardEnabled(bool value)
{
    if (m_settings)
        m_settings->setHotkeyClipboard(value ? QStringLiteral("win+v") : QStringLiteral("off"));
}

void ShellController::showClipboardPanel()
{
    if (!m_clipboard || !m_clipboardWindow || lockActive())
        return;
    if (m_clipboardWindow->isVisible())
        return;
    m_clipboard->prepareVisuals();
    QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    const int w = m_clipboardWindow->width() > 0 ? m_clipboardWindow->width() : 420;
    const int h = m_clipboardWindow->height() > 0 ? m_clipboardWindow->height() : 540;
    const QPoint pos(avail.x() + avail.width() - w - 12, avail.y() + avail.height() - h - 12);
    m_clipboardWindow->setPosition(clampWindowPos(pos, avail, w, h));
    rememberForeground();
    m_clipboardHadFocus = false;
    m_clipboardPasting = false;
    m_clipboardWindow->show();
    m_clipboardWindow->raise();
    forceForeground(m_clipboardWindow);
}

void ShellController::toggleClipboardPanel()
{
    if (m_clipboardWindow && m_clipboardWindow->isVisible())
        closeClipboardPanel();
    else
        showClipboardPanel();
}

void ShellController::closeClipboardPanel()
{
    if (!m_clipboardWindow || !m_clipboardWindow->isVisible())
        return;
    if (reducedMotion())
        hideClipboardPanelInternal(true);
    else
        QMetaObject::invokeMethod(m_clipboardWindow, "fadeOut");
}

void ShellController::finishHideClipboardPanel()
{
    hideClipboardPanelInternal(true);
}

void ShellController::hideClipboardPanelInternal(bool restoreForeground)
{
    m_clipboardHadFocus = false;
    if (!m_clipboardWindow)
        return;
    if (m_clipboardWindow->isVisible())
        m_clipboardWindow->hide();
    if (restoreForeground && !m_clipboardPasting)
        restorePreviousForeground();
}

void ShellController::pasteClipboardItem(const QString &id)
{
    if (!m_clipboard || m_clipboardPasting)
        return;
    if (!m_clipboard->activateItem(id))
        return;
    m_clipboardPasting = true;
    m_clipboardHadFocus = false;
    if (m_clipboardWindow && m_clipboardWindow->isVisible())
        m_clipboardWindow->hide();
    if (m_prevForeground && IsWindow(m_prevForeground) && !IsIconic(m_prevForeground))
        WindowTracker::activateWindow(m_prevForeground);
    QTimer::singleShot(90, this, [this]() {
        HotkeyHook::synthesizeCtrlV();
        m_clipboardPasting = false;
    });
}
