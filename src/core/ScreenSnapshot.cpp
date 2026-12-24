#include "core/ScreenSnapshot.h"

#include <QGuiApplication>
#include <QScreen>

#include <dwmapi.h>
#include <windows.h>

namespace {

struct MonitorEntry {
    QString device;
    QRect physicalRect;
};

BOOL CALLBACK enumMonitorProc(HMONITOR monitor, HDC, LPRECT, LPARAM lParam)
{
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info)) {
        auto *list = reinterpret_cast<QVector<MonitorEntry> *>(lParam);
        MonitorEntry entry;
        entry.device = QString::fromWCharArray(info.szDevice);
        entry.physicalRect = QRect(info.rcMonitor.left, info.rcMonitor.top,
                                   info.rcMonitor.right - info.rcMonitor.left,
                                   info.rcMonitor.bottom - info.rcMonitor.top);
        list->push_back(entry);
    }
    return TRUE;
}

QVector<MonitorEntry> enumerateMonitors()
{
    QVector<MonitorEntry> list;
    EnumDisplayMonitors(nullptr, nullptr, enumMonitorProc, reinterpret_cast<LPARAM>(&list));
    return list;
}

QRect screenPhysicalRect(const QScreen *screen, const QVector<MonitorEntry> &monitors)
{
    const QString name = screen ? screen->name() : QString();
    for (const MonitorEntry &entry : monitors) {
        if (entry.device.compare(name, Qt::CaseInsensitive) == 0)
            return entry.physicalRect;
    }
    // Fallback: approximate from logical geometry and DPR.
    if (!screen)
        return QRect();
    const QRect logical = screen->geometry();
    const qreal dpr = screen->devicePixelRatio();
    return QRect(qRound(logical.x() * dpr), qRound(logical.y() * dpr),
                 qRound(logical.width() * dpr), qRound(logical.height() * dpr));
}

bool imageLooksBlank(const QImage &img)
{
    if (img.isNull())
        return true;
    int nonBlack = 0;
    const int stepX = qMax(1, img.width() / 96);
    const int stepY = qMax(1, img.height() / 96);
    int samples = 0;
    for (int y = 0; y < img.height(); y += stepY) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += stepX) {
            ++samples;
            const QRgb c = row[x];
            if (qRed(c) > 4 || qGreen(c) > 4 || qBlue(c) > 4)
                ++nonBlack;
        }
    }
    return samples == 0 || nonBlack * 100 < samples; // < 1% lit pixels = blank
}

QImage bitbltRegion(HDC sourceDc, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return QImage();
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HDC mem = CreateCompatibleDC(sourceDc);
    HBITMAP bitmap = CreateDIBSection(sourceDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!mem || !bitmap || !bits) {
        if (bitmap)
            DeleteObject(bitmap);
        if (mem)
            DeleteDC(mem);
        return QImage();
    }
    HGDIOBJ old = SelectObject(mem, bitmap);
    const BOOL ok = BitBlt(mem, 0, 0, w, h, sourceDc, x, y, SRCCOPY);
    GdiFlush();
    QImage image;
    if (ok) {
        image = QImage(w, h, QImage::Format_RGB32);
        for (int row = 0; row < h; ++row) {
            memcpy(image.scanLine(row),
                   static_cast<const uchar *>(bits) + row * w * 4,
                   static_cast<size_t>(w) * 4);
        }
    }
    SelectObject(mem, old);
    DeleteObject(bitmap);
    DeleteDC(mem);
    return image;
}

} // namespace

QVector<ScreenInfo> ScreenSnapshot::screens()
{
    const QVector<MonitorEntry> monitors = enumerateMonitors();
    QVector<ScreenInfo> result;
    for (QScreen *screen : QGuiApplication::screens()) {
        if (!screen)
            continue;
        ScreenInfo info;
        info.name = screen->name();
        info.logicalRect = screen->geometry();
        info.dpr = screen->devicePixelRatio() > 0.0 ? screen->devicePixelRatio() : 1.0;
        info.physicalRect = screenPhysicalRect(screen, monitors);
        if (!info.physicalRect.isValid())
            info.physicalRect = info.logicalRect;
        result.push_back(info);
    }
    if (result.isEmpty()) {
        ScreenInfo info;
        const QRect virt = virtualPhysicalRect();
        info.logicalRect = virt;
        info.physicalRect = virt;
        info.dpr = 1.0;
        result.push_back(info);
    }
    return result;
}

QRect ScreenSnapshot::virtualPhysicalRect()
{
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0)
        return QRect(0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    return QRect(vx, vy, vw, vh);
}

QPoint ScreenSnapshot::physicalFromLogical(qreal logicalX, qreal logicalY, bool *ok)
{
    const QVector<ScreenInfo> list = screens();
    if (ok)
        *ok = false;
    const ScreenInfo *best = nullptr;
    qreal bestDist = 1e18;
    for (const ScreenInfo &info : list) {
        if (info.logicalRect.contains(QPointF(logicalX, logicalY).toPoint())) {
            best = &info;
            bestDist = 0;
            break;
        }
        const QRectF r(info.logicalRect);
        const qreal dx = qMax(qMax(r.left() - logicalX, 0.0), logicalX - r.right());
        const qreal dy = qMax(qMax(r.top() - logicalY, 0.0), logicalY - r.bottom());
        const qreal dist = dx * dx + dy * dy;
        if (dist < bestDist) {
            bestDist = dist;
            best = &info;
        }
    }
    if (!best)
        return QPoint(qRound(logicalX), qRound(logicalY));
    if (ok)
        *ok = true;
    const qreal localX = (logicalX - best->logicalRect.x()) * best->dpr;
    const qreal localY = (logicalY - best->logicalRect.y()) * best->dpr;
    return QPoint(best->physicalRect.x() + qRound(localX),
                  best->physicalRect.y() + qRound(localY));
}

QRect ScreenSnapshot::physicalRectFromLogical(const QRectF &logical)
{
    const QPoint a = physicalFromLogical(logical.left(), logical.top());
    const QPoint b = physicalFromLogical(logical.right(), logical.bottom());
    return QRect(QPoint(qMin(a.x(), b.x()), qMin(a.y(), b.y())),
                 QPoint(qMax(a.x(), b.x()), qMax(a.y(), b.y()))).normalized();
}

QImage ScreenSnapshot::captureVirtualDesktop(QRect *virtualRectOut)
{
    const QRect virt = virtualPhysicalRect();
    if (virtualRectOut)
        *virtualRectOut = virt;
    HDC screenDc = GetDC(nullptr);
    if (!screenDc)
        return QImage();
    const QImage image = bitbltRegion(screenDc, virt.x(), virt.y(), virt.width(), virt.height());
    ReleaseDC(nullptr, screenDc);
    return image;
}

QImage ScreenSnapshot::capturePhysicalRegion(const QRect &physicalRect)
{
    const QRect region = physicalRect.intersected(virtualPhysicalRect());
    if (region.isEmpty())
        return QImage();
    HDC screenDc = GetDC(nullptr);
    if (!screenDc)
        return QImage();
    const QImage image = bitbltRegion(screenDc, region.x(), region.y(),
                                      region.width(), region.height());
    ReleaseDC(nullptr, screenDc);
    return image;
}

QRect ScreenSnapshot::windowFrameRect(quintptr hwndValue)
{
    const HWND hwnd = reinterpret_cast<HWND>(hwndValue);
    if (!hwnd || !IsWindow(hwnd))
        return QRect();
    RECT rect{};
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))))
        return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
    if (GetWindowRect(hwnd, &rect))
        return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
    return QRect();
}

QImage ScreenSnapshot::captureWindowImage(quintptr hwndValue, const QRect &windowPhysicalRect,
                                          const QImage &desktop, const QPoint &desktopOrigin,
                                          bool *fromDesktop)
{
    if (fromDesktop)
        *fromDesktop = false;
    const HWND hwnd = reinterpret_cast<HWND>(hwndValue);
    QRect frame = windowPhysicalRect;
    if ((!frame.isValid() || frame.isEmpty()) && hwnd)
        frame = windowFrameRect(hwndValue);
    if (!frame.isValid() || frame.isEmpty())
        return QImage();

    QImage result;
    if (hwnd && IsWindow(hwnd)) {
        RECT wr{};
        if (GetWindowRect(hwnd, &wr)) {
            const int ww = wr.right - wr.left;
            const int wh = wr.bottom - wr.top;
            if (ww > 0 && wh > 0) {
                HDC screenDc = GetDC(nullptr);
                if (screenDc) {
                    BITMAPINFO bmi{};
                    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                    bmi.bmiHeader.biWidth = ww;
                    bmi.bmiHeader.biHeight = -wh;
                    bmi.bmiHeader.biPlanes = 1;
                    bmi.bmiHeader.biBitCount = 32;
                    bmi.bmiHeader.biCompression = BI_RGB;
                    void *bits = nullptr;
                    HDC mem = CreateCompatibleDC(screenDc);
                    HBITMAP bitmap = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
                    if (mem && bitmap && bits) {
                        HGDIOBJ old = SelectObject(mem, bitmap);
                        const BOOL ok = PrintWindow(hwnd, mem, PW_RENDERFULLCONTENT);
                        GdiFlush();
                        if (ok) {
                            QImage shot(ww, wh, QImage::Format_RGB32);
                            for (int row = 0; row < wh; ++row) {
                                memcpy(shot.scanLine(row),
                                       static_cast<const uchar *>(bits) + row * ww * 4,
                                       static_cast<size_t>(ww) * 4);
                            }
                            if (!imageLooksBlank(shot)) {
                                // Align window rect top-left to the DWM extended frame bounds.
                                const QPoint offset = frame.topLeft() - QPoint(wr.left, wr.top);
                                const QRect crop(offset, frame.size());
                                result = shot.copy(crop.intersected(shot.rect()));
                            }
                        }
                        SelectObject(mem, old);
                    }
                    if (bitmap)
                        DeleteObject(bitmap);
                    if (mem)
                        DeleteDC(mem);
                    ReleaseDC(nullptr, screenDc);
                }
            }
        }
    }

    if (result.isNull() && !desktop.isNull()) {
        const QRect local = frame.translated(-desktopOrigin);
        const QRect clipped = local.intersected(desktop.rect());
        if (!clipped.isEmpty()) {
            result = desktop.copy(clipped);
            if (fromDesktop)
                *fromDesktop = true;
        }
    }
    return result;
}
