#include "core/Win32Util.h"

#include <commctrl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

namespace winutil {

QString hwndToString(HWND hwnd)
{
    return QStringLiteral("0x%1").arg(reinterpret_cast<quintptr>(hwnd), 0, 16);
}

HWND stringToHwnd(const QString &value)
{
    QString v = value.trimmed();
    if (v.startsWith(QStringLiteral("0x")) || v.startsWith(QStringLiteral("0X")))
        v = v.mid(2);
    bool ok = false;
    const qulonglong id = v.toULongLong(&ok, 16);
    return ok ? reinterpret_cast<HWND>(static_cast<quintptr>(id)) : nullptr;
}

QString processPath(DWORD pid)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h)
        return {};
    wchar_t buf[MAX_PATH * 4];
    DWORD size = static_cast<DWORD>(std::size(buf));
    QString path;
    if (QueryFullProcessImageNameW(h, 0, buf, &size))
        path = QString::fromWCharArray(buf, static_cast<int>(size));
    CloseHandle(h);
    return path;
}

QString windowClass(HWND hwnd)
{
    wchar_t buf[256];
    const int n = GetClassNameW(hwnd, buf, static_cast<int>(std::size(buf)));
    return QString::fromWCharArray(buf, n);
}

QImage imageFromHBitmap(HBITMAP bitmap)
{
    if (!bitmap)
        return {};
    BITMAP bm{};
    if (!GetObjectW(bitmap, sizeof(bm), &bm))
        return {};
    const int w = bm.bmWidth;
    const int h = qAbs(bm.bmHeight);
    if (w <= 0 || h <= 0)
        return {};

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    HDC dc = GetDC(nullptr);
    const int rows = GetDIBits(dc, bitmap, 0, static_cast<UINT>(h), image.bits(), &bmi,
                               DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    if (rows == 0)
        return {};

    // Some icon bitmaps carry no alpha channel; treat them as opaque rather
    // than returning an invisible image.
    bool hasAlpha = false;
    for (int y = 0; y < h && !hasAlpha; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(line[x]) != 0) {
                hasAlpha = true;
                break;
            }
        }
    }
    if (!hasAlpha)
        image.fill(Qt::white);
    return image;
}

QImage imageFromHIcon(HICON icon)
{
    if (!icon)
        return {};
    ICONINFO info{};
    if (!GetIconInfo(icon, &info))
        return {};
    QImage image = imageFromHBitmap(info.hbmColor);
    if (image.isNull())
        image = imageFromHBitmap(info.hbmMask);
    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    if (info.hbmMask)
        DeleteObject(info.hbmMask);
    return image;
}

QImage trimIconPadding(const QImage &image)
{
    if (image.isNull())
        return image;
    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    const int w = img.width();
    const int h = img.height();
    if (w <= 1 || h <= 1)
        return image;
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(line[x]) > 192) {
                if (x < minX)
                    minX = x;
                if (x > maxX)
                    maxX = x;
                if (y < minY)
                    minY = y;
                if (y > maxY)
                    maxY = y;
            }
        }
    }
    if (maxX < minX || maxY < minY)
        return image;
    if (minX == 0 && minY == 0 && maxX == w - 1 && maxY == h - 1)
        return image;
    const int cw = maxX - minX + 1;
    const int ch = maxY - minY + 1;
    // Only trim when the actual glyph is noticeably smaller than the canvas;
    // a 1–2px transparent border is intentional padding.
    if (cw > w * 0.85 && ch > h * 0.85)
        return image;
    return img.copy(minX, minY, cw, ch);
}

QImage shellIcon(const QString &path, const QString &extension, bool useFileAttributes,
                 int size)
{
    if (size <= 0)
        size = 256;
    if (useFileAttributes ? extension.trimmed().isEmpty() : path.isEmpty())
        return {};
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QImage image;
    if (useFileAttributes) {
        QString ext = extension.trimmed();
        while (ext.startsWith(QLatin1Char('.')))
            ext.remove(0, 1);
        const QString target = QStringLiteral("x.") + ext;
        SHFILEINFOW sfi{};
        const std::wstring native = target.toStdWString();
        const DWORD_PTR res = SHGetFileInfoW(
            native.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
            SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES | SHGFI_LARGEICON);
        if (res != 0) {
            const int lists[] = {SHIL_JUMBO, SHIL_EXTRALARGE};
            for (int listType : lists) {
                IImageList *list = nullptr;
                if (SUCCEEDED(SHGetImageList(listType, IID_IImageList,
                                             reinterpret_cast<void **>(&list)))
                    && list) {
                    HICON icon = nullptr;
                    if (SUCCEEDED(list->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &icon)) && icon) {
                        image = imageFromHIcon(icon);
                        DestroyIcon(icon);
                    }
                    list->Release();
                    if (!image.isNull())
                        break;
                }
            }
        }
        if (image.isNull()) {
            SHFILEINFOW iconInfo{};
            if (SHGetFileInfoW(native.c_str(), FILE_ATTRIBUTE_NORMAL, &iconInfo,
                               sizeof(iconInfo),
                               SHGFI_ICON | SHGFI_LARGEICON | SHGFI_USEFILEATTRIBUTES)
                    != 0
                && iconInfo.hIcon) {
                image = imageFromHIcon(iconInfo.hIcon);
                DestroyIcon(iconInfo.hIcon);
            }
        }
    } else {
        const QString nativePath = QDir::toNativeSeparators(path);
        const std::wstring native = nativePath.toStdWString();
        IShellItemImageFactory *factory = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(native.c_str(), nullptr,
                                                  IID_PPV_ARGS(&factory)))
            && factory) {
            HBITMAP bitmap = nullptr;
            SIZE sz{size, size};
            if (SUCCEEDED(factory->GetImage(
                    sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap))
                && bitmap) {
                image = imageFromHBitmap(bitmap);
                DeleteObject(bitmap);
            }
            factory->Release();
        }
        if (image.isNull()) {
            SHFILEINFOW sfi{};
            if (SHGetFileInfoW(native.c_str(), 0, &sfi, sizeof(sfi),
                               SHGFI_ICON | SHGFI_LARGEICON)
                    != 0
                && sfi.hIcon) {
                image = imageFromHIcon(sfi.hIcon);
                DestroyIcon(sfi.hIcon);
            }
        }
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    image = trimIconPadding(image);
    if (!image.isNull() && (image.width() > size || image.height() > size))
        image = image.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return image;
}

QImage exeIcon(const QString &exePath, int size)
{
    return shellIcon(exePath, QString(), false, size);
}

bool isWindowOurs(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId())
        return true;
    // Treat other instances of the shell exe as ours too: a temporary/second
    // Tender window (e.g. screenshot or test instance) must not look like a
    // foreign fullscreen app and suppress the real taskbar.
    static const QString selfName =
        QFileInfo(processPath(GetCurrentProcessId())).fileName();
    if (selfName.isEmpty())
        return false;
    return QFileInfo(processPath(pid)).fileName().compare(selfName, Qt::CaseInsensitive) == 0;
}

void disableCurrentThreadPowerThrottling()
{
#ifdef THREAD_POWER_THROTTLING_CURRENT_VERSION
    THREAD_POWER_THROTTLING_STATE state{};
    state.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
    state.StateMask = 0; // clear throttling for this thread
    SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &state, sizeof(state));
#endif
}

QString resolveShortcutTarget(const QString &lnkPath)
{
    if (lnkPath.trimmed().isEmpty())
        return {};
    if (QFileInfo(lnkPath).suffix().compare(QStringLiteral("url"), Qt::CaseInsensitive) == 0) {
        QFile f(lnkPath);
        if (f.open(QIODevice::ReadOnly)) {
            const QString text = QString::fromUtf8(f.readAll());
            const QStringList lines = text.split(QLatin1Char('\n'));
            for (const QString &line : lines) {
                const QString trimmed = line.trimmed();
                if (!trimmed.startsWith(QStringLiteral("URL="), Qt::CaseInsensitive))
                    continue;
                const QUrl url(trimmed.mid(4).trimmed());
                if (url.isLocalFile())
                    return QDir::toNativeSeparators(url.toLocalFile());
                return {};
            }
        }
        return {};
    }
    QString target;
    IShellLinkW *link = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&link))) && link) {
        IPersistFile *file = nullptr;
        if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) && file) {
            const QString native = QDir::toNativeSeparators(lnkPath);
            if (SUCCEEDED(file->Load(reinterpret_cast<LPCOLESTR>(native.utf16()), STGM_READ))) {
                wchar_t buf[MAX_PATH * 2]{};
                if (SUCCEEDED(link->GetPath(buf, static_cast<int>(std::size(buf)), nullptr,
                                            SLGP_RAWPATH))) {
                    target = QString::fromWCharArray(buf);
                }
                if (target.isEmpty()
                    && SUCCEEDED(link->GetPath(buf, static_cast<int>(std::size(buf)), nullptr,
                                               SLGP_UNCPRIORITY))) {
                    target = QString::fromWCharArray(buf);
                }
            }
            file->Release();
        }
        link->Release();
    }
    return target;
}

} // namespace winutil
