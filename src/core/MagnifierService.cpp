#include "core/MagnifierService.h"

#include "core/Settings.h"
#include "shell/MagnifierItem.h"

#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QVariantAnimation>
#include <QtMath>

#include <windows.h>

namespace {

qreal clampZoom(qreal value)
{
    return qBound(MagnifierService::kMinZoom, value, MagnifierService::kMaxZoom);
}

int clampSize(int value)
{
    return qBound(MagnifierService::kMinSize, value, MagnifierService::kMaxSize);
}

int clampOffset(int value)
{
    return qBound(MagnifierService::kMinOffset, value, MagnifierService::kMaxOffset);
}

} // namespace

MagnifierService::MagnifierService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_holdTimer.setSingleShot(true);
    m_holdTimer.setInterval(kHoldDelayMs);
    connect(&m_holdTimer, &QTimer::timeout, this, &MagnifierService::onHoldTimeout);

    m_tickTimer.setInterval(kTickMs);
    connect(&m_tickTimer, &QTimer::timeout, this, &MagnifierService::onTick);

    if (m_settings) {
        connect(m_settings, &Settings::magnifierChanged, this, &MagnifierService::onSettingsChanged);
    }
}

MagnifierService::~MagnifierService()
{
    shutdown();
}

QPoint MagnifierService::overlayPosition(const QPointF &cursorLogical, const QRect &screenLogical,
                                         int size, int offset)
{
    if (size <= 0 || !screenLogical.isValid())
        return cursorLogical.toPoint();
    const qreal left = screenLogical.x();
    const qreal top = screenLogical.y();
    const qreal rightEdge = screenLogical.x() + screenLogical.width();
    const qreal bottomEdge = screenLogical.y() + screenLogical.height();
    qreal x = cursorLogical.x() + offset;
    qreal y = cursorLogical.y() + offset;
    if (x + size > rightEdge)
        x = cursorLogical.x() - size - offset;
    if (y + size > bottomEdge)
        y = cursorLogical.y() - size - offset;
    x = qBound(left, x, qMax(left, rightEdge - size));
    y = qBound(top, y, qMax(top, bottomEdge - size));
    return QPoint(qRound(x), qRound(y));
}

int MagnifierService::grabPhysicalSize(int overlaySize, qreal zoom, qreal dpr)
{
    const qreal safeZoom = qMax(kMinZoom, zoom);
    const qreal safeDpr = dpr > 0.0 ? dpr : 1.0;
    return qMax(16, qRound(overlaySize * safeDpr / safeZoom));
}

QRect MagnifierService::grabPhysicalRect(const QPoint &cursorPhysical, const QRect &screenPhysical,
                                         int physicalSize)
{
    if (!screenPhysical.isValid() || physicalSize <= 0)
        return QRect();
    const int size = qMin(physicalSize, qMin(screenPhysical.width(), screenPhysical.height()));
    const int x = qBound(screenPhysical.left(), cursorPhysical.x() - size / 2,
                         screenPhysical.left() + screenPhysical.width() - size);
    const int y = qBound(screenPhysical.top(), cursorPhysical.y() - size / 2,
                         screenPhysical.top() + screenPhysical.height() - size);
    return QRect(x, y, size, size);
}

QJsonObject MagnifierService::probeObject()
{
    QSettings ini(Settings::configFile(), QSettings::IniFormat);
    const bool enabled = ini.value(QStringLiteral("cursor.magnifier.enabled"), false).toBool();
    const qreal zoom = clampZoom(ini.value(QStringLiteral("cursor.magnifier.zoom"), 2.5).toDouble());
    const int size = clampSize(ini.value(QStringLiteral("cursor.magnifier.size"), 220).toInt());
    const int offset = clampOffset(ini.value(QStringLiteral("cursor.magnifier.offset"), 16).toInt());

    QJsonObject root;
    root.insert(QStringLiteral("enabled"), enabled);
    root.insert(QStringLiteral("zoom"), zoom);
    root.insert(QStringLiteral("size"), size);
    root.insert(QStringLiteral("offset"), offset);
    root.insert(QStringLiteral("trigger"), QStringLiteral("ctrlHold"));
    root.insert(QStringLiteral("holdDelayMs"), kHoldDelayMs);
    root.insert(QStringLiteral("tickMs"), kTickMs);
    root.insert(QStringLiteral("popMs"), kPopMs);
    root.insert(QStringLiteral("retractMs"), kRetractMs);
    root.insert(QStringLiteral("grabSourceLogical"), size / zoom);
    root.insert(QStringLiteral("grabPhysicalSize1x"), grabPhysicalSize(size, zoom, 1.0));
    const QRect screen(0, 0, 1920, 1080);
    const QPoint centerPos = overlayPosition(QPointF(960, 540), screen, size, offset);
    QJsonObject sample;
    sample.insert(QStringLiteral("x"), centerPos.x());
    sample.insert(QStringLiteral("y"), centerPos.y());
    root.insert(QStringLiteral("centerSample"), sample);
    root.insert(QStringLiteral("configFile"), Settings::configFile());
    return root;
}

bool MagnifierService::probeToFile(const QString &path)
{
    const QJsonObject obj = probeObject();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    return true;
}

void MagnifierService::setWindow(QQuickWindow *window)
{
    m_window = window;
    m_item = window ? window->findChild<MagnifierItem *>(QStringLiteral("magnifierItem")) : nullptr;
}

void MagnifierService::shutdown()
{
    m_held = false;
    m_active = false;
    m_holdTimer.stop();
    m_tickTimer.stop();
    if (m_anim)
        m_anim->stop();
    hideNow();
    m_window = nullptr;
    m_item = nullptr;
}

void MagnifierService::previewShow(int durationMs)
{
    if (!m_window || !m_settings)
        return;
    showMagnifier();
    QTimer::singleShot(qMax(100, durationMs), this, [this]() {
        m_held = false;
        retract();
    });
}

void MagnifierService::onCtrlDown()
{
    if (!m_settings || !m_settings->magnifierEnabled() || !m_window)
        return;
    if (m_active)
        return;
    m_held = true;
    if (!m_holdTimer.isActive())
        m_holdTimer.start();
}

void MagnifierService::onCtrlUp()
{
    m_held = false;
    m_holdTimer.stop();
    if (m_active)
        retract();
}

void MagnifierService::cancel()
{
    m_held = false;
    m_holdTimer.stop();
    if (m_active)
        retract();
}

void MagnifierService::onHoldTimeout()
{
    if (!m_held || !m_settings || !m_settings->magnifierEnabled())
        return;
    showMagnifier();
}

void MagnifierService::onSettingsChanged()
{
    if (!m_settings)
        return;
    if (!m_settings->magnifierEnabled()) {
        cancel();
        return;
    }
    if (!m_active || !m_window)
        return;
    applySize();
    onTick();
}

void MagnifierService::applySize()
{
    if (!m_window || !m_settings)
        return;
    const int size = clampSize(m_settings->magnifierSize());
    if (m_lastSize != size || m_window->width() != size || m_window->height() != size) {
        m_lastSize = size;
        m_window->setGeometry(m_window->x(), m_window->y(), size, size);
    }
}

const ScreenInfo *MagnifierService::screenFor(const QPointF &cursorLogical) const
{
    const QPoint p = cursorLogical.toPoint();
    for (const ScreenInfo &info : m_screens) {
        if (info.logicalRect.contains(p))
            return &info;
    }
    return m_screens.isEmpty() ? nullptr : &m_screens.first();
}

void MagnifierService::showMagnifier()
{
    if (!m_window || !m_settings)
        return;
    m_active = true;
    m_progress = 0.0;
    m_screens = ScreenSnapshot::screens();
    applySize();
    onTick();
    emit activeChanged();

    if (!m_window->isVisible()) {
        const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
        if (hwnd) {
            const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const LONG_PTR want = ex | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST
                | WS_EX_TRANSPARENT;
            if (want != ex)
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, want);
            SetWindowDisplayAffinity(hwnd, 0x00000011); // WDA_EXCLUDEFROMCAPTURE
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        m_window->show();
    }
    m_tickTimer.start();
    animateProgress(1.0, kPopMs, QEasingCurve::OutBack);
}

void MagnifierService::retract()
{
    if (!m_window)
        return;
    m_active = false;
    m_tickTimer.stop();
    emit activeChanged();
    if (!m_window->isVisible()) {
        hideNow();
        return;
    }
    animateProgress(0.0, kRetractMs, QEasingCurve::InCubic);
}

void MagnifierService::animateProgress(qreal target, int durationMs, int easingType)
{
    if (!m_anim) {
        m_anim = new QVariantAnimation(this);
        connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_progress = v.toReal();
            if (m_item)
                m_item->setProgress(m_progress);
        });
        connect(m_anim, &QAbstractAnimation::finished, this, [this]() {
            if (!m_active && m_progress <= 0.001)
                hideNow();
        });
    }
    m_anim->stop();
    m_anim->setDuration(qMax(1, durationMs));
    m_anim->setEasingCurve(static_cast<QEasingCurve::Type>(easingType));
    m_anim->setStartValue(m_progress);
    m_anim->setEndValue(target);
    m_anim->start();
}

void MagnifierService::hideNow()
{
    m_tickTimer.stop();
    if (m_anim)
        m_anim->stop();
    m_progress = 0.0;
    if (m_item)
        m_item->setProgress(0.0);
    if (m_window && m_window->isVisible())
        m_window->hide();
}

void MagnifierService::onTick()
{
    if (!m_window || !m_active || !m_settings)
        return;
    if (m_screens.isEmpty())
        m_screens = ScreenSnapshot::screens();
    const QPointF cursor = QPointF(QCursor::pos());
    const ScreenInfo *info = screenFor(cursor);
    if (!info)
        return;
    const int size = clampSize(m_settings->magnifierSize());
    const QPoint pos = overlayPosition(cursor, info->logicalRect, size,
                                       clampOffset(m_settings->magnifierOffset()));
    if (m_window->x() != pos.x() || m_window->y() != pos.y())
        m_window->setPosition(pos);
    captureAt(cursor, *info);
    if (m_item)
        m_item->setProgress(m_progress);
}

void MagnifierService::captureAt(const QPointF &cursorLogical, const ScreenInfo &info)
{
    if (!m_item || !m_settings)
        return;
    const qreal dpr = info.dpr > 0.0 ? info.dpr : 1.0;
    const QPointF local = cursorLogical - QPointF(info.logicalRect.topLeft());
    const QPoint physicalCursor = info.physicalRect.topLeft()
        + QPoint(qRound(local.x() * dpr), qRound(local.y() * dpr));
    const int size = clampSize(m_settings->magnifierSize());
    const qreal zoom = clampZoom(m_settings->magnifierZoom());
    const int physicalSize = grabPhysicalSize(size, zoom, dpr);
    const QRect rect = grabPhysicalRect(physicalCursor, info.physicalRect, physicalSize);
    if (rect.isEmpty())
        return;
    const QImage image = ScreenSnapshot::capturePhysicalRegion(rect);
    if (!image.isNull())
        m_item->setFrame(image);
}
