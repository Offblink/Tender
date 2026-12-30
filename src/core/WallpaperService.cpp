#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/WallpaperService.h"

#include "core/Settings.h"

#include <d2d1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <gdiplus.h>
#include <windows.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVector>

#include <algorithm>
#include <cstring>
#include <vector>

namespace {

int g_gdiRefs = 0;
ULONG_PTR g_gdiToken = 0;

bool registerHostClass()
{
    static bool registered = false;
    if (registered)
        return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"TenderWallpaperHost";
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    registered = true;
    return true;
}

struct CropNorm { float x = 0, y = 0, w = 1, h = 1; };

bool parseCrop(const QString &text, CropNorm *out)
{
    if (!out || text.trimmed().isEmpty())
        return false;
    const QStringList parts = text.split(QLatin1Char(','));
    if (parts.size() != 4)
        return false;
    bool ok = true;
    CropNorm c;
    c.x = parts.at(0).toFloat(&ok); if (!ok) return false;
    c.y = parts.at(1).toFloat(&ok); if (!ok) return false;
    c.w = parts.at(2).toFloat(&ok); if (!ok) return false;
    c.h = parts.at(3).toFloat(&ok); if (!ok) return false;
    if (c.w <= 0 || c.h <= 0)
        return false;
    c.x = qBound(0.0f, c.x, 0.999f);
    c.y = qBound(0.0f, c.y, 0.999f);
    c.w = qBound(0.001f, c.w, 1.0f - c.x);
    c.h = qBound(0.001f, c.h, 1.0f - c.y);
    *out = c;
    return true;
}

// Dyn never holds the user's original image open: GDI+ keeps a file handle for
// the lifetime of the bitmap, which made Explorer move/delete/rename fail and
// trigger Unlock. The renderer loads an owned copy under the config dir instead.
QString ownedWallpaperDir()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("dyn-wallpaper"));
}

QString ownedWallpaperPath(const QString &source, QString *error)
{
    const QFileInfo sourceInfo(source);
    const QString dir = ownedWallpaperDir();
    const QString cleanDir = QDir::cleanPath(QFileInfo(dir).absoluteFilePath()) + QLatin1Char('/');
    const QString cleanSource = QDir::cleanPath(sourceInfo.absoluteFilePath());
    if (cleanSource.startsWith(cleanDir, Qt::CaseInsensitive))
        return cleanSource;
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = QStringLiteral("无法创建壁纸副本目录");
        return {};
    }
    QString ext = sourceInfo.suffix().toLower();
    if (ext.isEmpty())
        ext = QStringLiteral("img");
    const QString target = QDir(dir).filePath(QStringLiteral("wallpaper.") + ext);
    const QString temp = target + QStringLiteral(".tmp");
    QFile::remove(temp);
    if (!QFile::copy(sourceInfo.absoluteFilePath(), temp)) {
        QFile::remove(temp);
        if (error)
            *error = QStringLiteral("无法复制壁纸图片到 Tender 目录");
        return {};
    }
    QFile::remove(target);
    if (!QFile::rename(temp, target)) {
        QFile::remove(temp);
        if (error)
            *error = QStringLiteral("无法保存壁纸副本");
        return {};
    }
    const QFileInfoList stale = QDir(dir).entryInfoList(
        QStringList() << QStringLiteral("wallpaper.*"), QDir::Files);
    for (const QFileInfo &entry : stale) {
        if (entry.absoluteFilePath().compare(target, Qt::CaseInsensitive) != 0)
            QFile::remove(entry.absoluteFilePath());
    }
    return target;
}

QString ensureBundledDefaultWallpaper(QString *error)
{
    const QString dir = ownedWallpaperDir();
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = QStringLiteral("无法创建默认壁纸目录");
        return {};
    }
    const QString target = QDir(dir).filePath(QStringLiteral("wallpaper.png"));
    if (QFileInfo::exists(target) && QFileInfo(target).size() > 0)
        return target;
    QFile source(QStringLiteral(":/assets/default_wallpaper.png"));
    if (!source.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("无法读取内置默认壁纸");
        return {};
    }
    const QByteArray bytes = source.readAll();
    if (bytes.isEmpty()) {
        if (error)
            *error = QStringLiteral("内置默认壁纸为空");
        return {};
    }
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
        if (error)
            *error = QStringLiteral("无法写入默认壁纸文件");
        return {};
    }
    return target;
}

} // namespace

struct WallpaperService::Impl
{
    Settings *settings = nullptr;

    HWND hwnd = nullptr;
    HWND progman = nullptr;
    HWND defView = nullptr;
    HWND workerW = nullptr;

    ID3D11Device *device = nullptr;
    ID3D11DeviceContext *context = nullptr;
    IDXGISwapChain1 *swap = nullptr;
    IDCompositionDevice *dcomp = nullptr;
    IDCompositionTarget *target = nullptr;
    IDCompositionVisual *visual = nullptr;
    ID3D11Texture2D *staging = nullptr;

    Gdiplus::Bitmap *bitmap = nullptr;
    Gdiplus::Bitmap *scratch = nullptr;
    Gdiplus::Graphics *scratchGraphics = nullptr;
    GUID frameDim{};
    int frameCount = 0;
    int frameIndex = 0;
    QVector<int> delays;
    int gifW = 0;
    int gifH = 0;
    int srcX = 0, srcY = 0, srcW = 1, srcH = 1;
    int surfW = 0, surfH = 0;
    std::vector<unsigned char> pixels;

    QTimer frameTimer;
    QTimer guardTimer;

    QString path;
    QString crop;
    QString presetPath;
    QString error;
    bool active = false;

    Impl()
    {
        if (g_gdiRefs++ == 0) {
            Gdiplus::GdiplusStartupInput input;
            GdiplusStartup(&g_gdiToken, &input, nullptr);
        }
        frameTimer.setSingleShot(false);
        guardTimer.setInterval(1000);
    }

    ~Impl()
    {
        cleanupSurface();
        destroyWindow();
        if (--g_gdiRefs == 0 && g_gdiToken) {
            Gdiplus::GdiplusShutdown(g_gdiToken);
            g_gdiToken = 0;
        }
    }

    void destroyWindow()
    {
        if (hwnd) {
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
        progman = defView = workerW = nullptr;
    }

    void cleanupSurface()
    {
        frameTimer.stop();
        guardTimer.stop();
        if (scratchGraphics) {
            delete scratchGraphics;
            scratchGraphics = nullptr;
        }
        if (scratch) {
            delete scratch;
            scratch = nullptr;
        }
        if (bitmap) {
            delete bitmap;
            bitmap = nullptr;
        }
        if (visual) { visual->Release(); visual = nullptr; }
        if (target) { target->Release(); target = nullptr; }
        if (dcomp) { dcomp->Release(); dcomp = nullptr; }
        if (staging) { staging->Release(); staging = nullptr; }
        if (swap) { swap->Release(); swap = nullptr; }
        if (context) { context->Release(); context = nullptr; }
        if (device) { device->Release(); device = nullptr; }
        pixels.clear();
        frameCount = 0;
        frameIndex = 0;
        delays.clear();
        surfW = surfH = 0;
        srcW = srcH = 1;
        active = false;
    }

    bool loadGif(const QString &file)
    {
        if (bitmap) {
            delete bitmap;
            bitmap = nullptr;
        }
        const std::wstring wide = QDir::toNativeSeparators(file).toStdWString();
        bitmap = Gdiplus::Bitmap::FromFile(wide.c_str(), FALSE);
        if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok) {
            delete bitmap;
            bitmap = nullptr;
            error = QStringLiteral("打不开这个图片文件");
            return false;
        }
        const UINT dimCount = bitmap->GetFrameDimensionsCount();
        frameDim = GUID{};
        UINT count = 1;
        if (dimCount > 0
            && bitmap->GetFrameDimensionsList(&frameDim, 1) == Gdiplus::Ok) {
            const UINT n = bitmap->GetFrameCount(&frameDim);
            if (n > 1)
                count = n;
        }
        // Single-frame images (PNG / JPEG / BMP / single-frame GIF) are
        // shown as a static wallpaper; animated GIFs keep their frame loop.
        frameCount = static_cast<int>(count);
        gifW = static_cast<int>(bitmap->GetWidth());
        gifH = static_cast<int>(bitmap->GetHeight());
        if (gifW <= 0 || gifH <= 0) {
            delete bitmap;
            bitmap = nullptr;
            error = QStringLiteral("不是有效的图片文件");
            return false;
        }
        delays = QVector<int>(frameCount, 100);
        if (frameCount > 1) {
            const UINT propSize = bitmap->GetPropertyItemSize(0x5100);
            if (propSize > 0) {
                Gdiplus::PropertyItem *item =
                    static_cast<Gdiplus::PropertyItem *>(malloc(propSize));
                if (item && bitmap->GetPropertyItem(0x5100, propSize, item) == Gdiplus::Ok) {
                    const int n = static_cast<int>(item->length / 4);
                    const LONG *values = static_cast<const LONG *>(item->value);
                    for (int i = 0; i < frameCount; ++i) {
                        const int cs = i < n ? values[i] : 10;
                        delays[i] = std::max(20, cs * 10);
                    }
                }
                free(item);
            }
        }
        frameIndex = 0;
        if (frameCount > 1)
            bitmap->SelectActiveFrame(&frameDim, 0);
        return true;
    }

    bool ensureHostWindow()
    {
        if (hwnd && IsWindow(hwnd))
            return true;
        if (!registerHostClass())
            return false;
        hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"TenderWallpaperHost",
                               L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
        if (!hwnd)
            return false;
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        return true;
    }

    bool attachToDesktop(int vw, int vh)
    {
        progman = FindWindowW(L"Progman", nullptr);
        if (!progman)
            return false;
        defView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
        workerW = FindWindowExW(progman, nullptr, L"WorkerW", nullptr);
        if (!workerW) {
            DWORD_PTR result = 0;
            SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL, 2000, &result);
            SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL, 2000, &result);
            QThread::msleep(180);
            workerW = FindWindowExW(progman, nullptr, L"WorkerW", nullptr);
        }
        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        SetWindowLongPtrW(hwnd, GWL_STYLE, (style & ~WS_POPUP) | WS_CHILD);
        SetParent(hwnd, progman);
        SetWindowPos(hwnd, defView, 0, 0, vw, vh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return true;
    }

    bool createSurface(int vw, int vh)
    {
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                       D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
                                       D3D11_SDK_VERSION, &device, nullptr, &context);
        if (FAILED(hr) || !device) {
            error = QStringLiteral("初始化 D3D11 失败");
            return false;
        }
        IDXGIDevice *dxgiDevice = nullptr;
        hr = device->QueryInterface(__uuidof(IDXGIDevice),
                                    reinterpret_cast<void **>(&dxgiDevice));
        if (FAILED(hr) || !dxgiDevice) {
            error = QStringLiteral("获取 DXGI 设备失败");
            return false;
        }
        IDXGIAdapter *adapter = nullptr;
        hr = dxgiDevice->GetAdapter(&adapter);
        IDXGIFactory2 *factory = nullptr;
        if (SUCCEEDED(hr) && adapter)
            hr = adapter->GetParent(__uuidof(IDXGIFactory2), reinterpret_cast<void **>(&factory));
        if (adapter)
            adapter->Release();
        if (FAILED(hr) || !factory) {
            dxgiDevice->Release();
            error = QStringLiteral("获取 DXGI 工厂失败");
            return false;
        }

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = static_cast<UINT>(surfW);
        desc.Height = static_cast<UINT>(surfH);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.BufferCount = 2;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.SampleDesc.Count = 1;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        hr = factory->CreateSwapChainForComposition(device, &desc, nullptr, &swap);
        factory->Release();
        if (FAILED(hr) || !swap) {
            dxgiDevice->Release();
            error = QStringLiteral("创建合成交换链失败");
            return false;
        }

        hr = DCompositionCreateDevice(dxgiDevice, __uuidof(IDCompositionDevice),
                                      reinterpret_cast<void **>(&dcomp));
        dxgiDevice->Release();
        if (FAILED(hr) || !dcomp) {
            error = QStringLiteral("创建 DirectComposition 设备失败");
            return false;
        }
        hr = dcomp->CreateTargetForHwnd(hwnd, TRUE, &target);
        if (FAILED(hr) || !target) {
            error = QStringLiteral("创建桌面合成目标失败");
            return false;
        }
        hr = dcomp->CreateVisual(&visual);
        if (FAILED(hr) || !visual) {
            error = QStringLiteral("创建合成视觉失败");
            return false;
        }
        visual->SetContent(swap);
        const float scale = std::max(static_cast<float>(vw) / surfW,
                                     static_cast<float>(vh) / surfH);
        D2D_MATRIX_3X2_F matrix{};
        matrix._11 = scale;
        matrix._22 = scale;
        matrix._31 = (vw - surfW * scale) / 2.0f;
        matrix._32 = (vh - surfH * scale) / 2.0f;
        visual->SetTransform(matrix);
        target->SetRoot(visual);
        dcomp->Commit();

        D3D11_TEXTURE2D_DESC td{};
        td.Width = static_cast<UINT>(surfW);
        td.Height = static_cast<UINT>(surfH);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        hr = device->CreateTexture2D(&td, nullptr, &staging);
        if (FAILED(hr) || !staging) {
            error = QStringLiteral("创建暂存纹理失败");
            return false;
        }

        scratch = new Gdiplus::Bitmap(surfW, surfH, PixelFormat32bppARGB);
        scratchGraphics = Gdiplus::Graphics::FromImage(scratch);
        scratchGraphics->SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        pixels.resize(static_cast<size_t>(surfW) * static_cast<size_t>(surfH) * 4);
        return true;
    }

    bool drawFrame()
    {
        if (!bitmap || !scratch || !scratchGraphics)
            return false;
        if (frameCount > 1)
            bitmap->SelectActiveFrame(&frameDim, frameIndex);
        Gdiplus::Rect dest(0, 0, surfW, surfH);
        const Gdiplus::Status st = scratchGraphics->DrawImage(
            bitmap, dest, srcX, srcY, srcW, srcH, Gdiplus::UnitPixel, nullptr);
        if (st != Gdiplus::Ok)
            return false;
        Gdiplus::Rect rect(0, 0, surfW, surfH);
        Gdiplus::BitmapData bd{};
        if (scratch->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd)
            != Gdiplus::Ok)
            return false;
        const BYTE *base = static_cast<const BYTE *>(bd.Scan0);
        const int rowBytes = surfW * 4;
        for (int y = 0; y < surfH; ++y) {
            const BYTE *src = base + (bd.Stride >= 0 ? y * bd.Stride : (surfH - 1 - y) * (-bd.Stride));
            std::memcpy(pixels.data() + static_cast<size_t>(y) * rowBytes, src, rowBytes);
        }
        scratch->UnlockBits(&bd);

        context->UpdateSubresource(staging, 0, nullptr, pixels.data(),
                                   static_cast<UINT>(rowBytes), 0);
        ID3D11Texture2D *back = nullptr;
        if (FAILED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                   reinterpret_cast<void **>(&back))) || !back)
            return false;
        context->CopyResource(back, staging);
        back->Release();
        swap->Present(1, 0);
        return true;
    }

    void fitCropToAspect(int &x, int &y, int &w, int &h, double target)
    {
        if (target <= 0.0 || w <= 0 || h <= 0)
            return;
        const double current = static_cast<double>(w) / h;
        if (std::fabs(current - target) < 0.002)
            return;
        const double cx = x + w / 2.0;
        const double cy = y + h / 2.0;
        double nw = w;
        double nh = h;
        if (current < target) {
            nw = nh * target;
            if (nw > gifW) {
                nw = gifW;
                nh = nw / target;
            }
        } else {
            nh = nw / target;
            if (nh > gifH) {
                nh = gifH;
                nw = nh * target;
            }
        }
        w = std::clamp(static_cast<int>(std::lround(nw)), 1, gifW);
        h = std::clamp(static_cast<int>(std::lround(nh)), 1, gifH);
        x = std::clamp(static_cast<int>(std::lround(cx - w / 2.0)), 0, gifW - w);
        y = std::clamp(static_cast<int>(std::lround(cy - h / 2.0)), 0, gifH - h);
    }

    void resolveCrop(const QString &cropText, int vw, int vh)
    {
        const double dstAspect = static_cast<double>(vw) / vh;
        CropNorm crop;
        if (parseCrop(cropText, &crop)) {
            srcX = static_cast<int>(std::lround(crop.x * gifW));
            srcY = static_cast<int>(std::lround(crop.y * gifH));
            srcW = std::max(1, static_cast<int>(std::lround(crop.w * gifW)));
            srcH = std::max(1, static_cast<int>(std::lround(crop.h * gifH)));
            srcX = std::clamp(srcX, 0, gifW - 1);
            srcY = std::clamp(srcY, 0, gifH - 1);
            srcW = std::min(srcW, gifW - srcX);
            srcH = std::min(srcH, gifH - srcY);
            fitCropToAspect(srcX, srcY, srcW, srcH, dstAspect);
        } else {
            const double srcAspect = static_cast<double>(gifW) / gifH;
            if (srcAspect > dstAspect) {
                srcW = static_cast<int>(std::lround(gifH * dstAspect));
                srcH = gifH;
                srcX = (gifW - srcW) / 2;
                srcY = 0;
            } else {
                srcW = gifW;
                srcH = static_cast<int>(std::lround(gifW / dstAspect));
                srcX = 0;
                srcY = (gifH - srcH) / 2;
            }
            srcW = std::max(1, srcW);
            srcH = std::max(1, srcH);
        }
        surfW = srcW;
        surfH = srcH;
    }
};

WallpaperService::WallpaperService(Settings *settings, QObject *parent)
    : QObject(parent)
    , d(std::make_unique<Impl>())
    , m_settings(settings)
{
    d->settings = settings;
    d->path = settings ? settings->dynPath() : QString();
    d->crop = settings ? settings->dynCrop() : QString();

    connect(&d->frameTimer, &QTimer::timeout, this, [this]() {
        if (!d->active || d->frameCount <= 1)
            return;
        d->frameIndex = (d->frameIndex + 1) % d->frameCount;
        d->drawFrame();
        d->frameTimer.setInterval(d->delays.value(d->frameIndex, 100));
    });
    connect(&d->guardTimer, &QTimer::timeout, this, [this]() {
        if (!d->active || !d->hwnd)
            return;
        if (!IsWindow(d->progman) || GetParent(d->hwnd) != d->progman
            || GetWindow(d->hwnd, GW_HWNDPREV) != d->defView) {
            const int vw = GetSystemMetrics(78);
            const int vh = GetSystemMetrics(79);
            d->attachToDesktop(vw, vh);
        }
    });
}

WallpaperService::~WallpaperService()
{
    shutdown();
}

bool WallpaperService::active() const { return d->active; }
QString WallpaperService::gifPath() const { return d->path; }
QString WallpaperService::gifUrl() const
{
    return d->path.isEmpty() ? QString() : QUrl::fromLocalFile(d->path).toString();
}
QString WallpaperService::crop() const { return d->crop; }
QString WallpaperService::error() const { return d->error; }
QString WallpaperService::statusText() const
{
    if (d->active)
        return d->frameCount > 1 ? QStringLiteral("正在桌面播放") : QStringLiteral("正在桌面显示");
    if (!d->error.isEmpty())
        return d->error;
    return QStringLiteral("未启用");
}

qreal WallpaperService::screenAspect() const
{
    const int vw = GetSystemMetrics(78);
    const int vh = GetSystemMetrics(79);
    if (vw <= 0 || vh <= 0)
        return 0.0;
    return qreal(vw) / qreal(vh);
}

QString WallpaperService::presetPath() const
{
    return d->presetPath;
}

void WallpaperService::setPresetPath(const QString &path)
{
    d->presetPath = QDir::toNativeSeparators(path.trimmed());
}

QString WallpaperService::takePresetPath()
{
    const QString out = d->presetPath;
    d->presetPath.clear();
    return out;
}

void WallpaperService::pickGif()
{
    emit pickerRequested(QStringLiteral("pickImage"), QString(), QString(),
                         QStringLiteral("wallpaper.gif"));
}

QVariantMap WallpaperService::inspectGif(const QString &path) const
{
    QVariantMap out;
    out.insert(QStringLiteral("ok"), false);
    out.insert(QStringLiteral("width"), 0);
    out.insert(QStringLiteral("height"), 0);
    out.insert(QStringLiteral("frames"), 0);
    out.insert(QStringLiteral("error"), QString());
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        out.insert(QStringLiteral("error"), QStringLiteral("文件不存在"));
        return out;
    }
    const std::wstring wide = QDir::toNativeSeparators(path).toStdWString();
    Gdiplus::Bitmap *bmp = Gdiplus::Bitmap::FromFile(wide.c_str(), FALSE);
    if (!bmp || bmp->GetLastStatus() != Gdiplus::Ok) {
        delete bmp;
        out.insert(QStringLiteral("error"), QStringLiteral("打不开这个图片文件"));
        return out;
    }
    const UINT dimCount = bmp->GetFrameDimensionsCount();
    int frames = 1;
    if (dimCount > 0) {
        GUID dim{};
        if (bmp->GetFrameDimensionsList(&dim, 1) == Gdiplus::Ok) {
            const UINT count = bmp->GetFrameCount(&dim);
            if (count > 0)
                frames = static_cast<int>(count);
        }
    }
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("width"), static_cast<int>(bmp->GetWidth()));
    out.insert(QStringLiteral("height"), static_cast<int>(bmp->GetHeight()));
    out.insert(QStringLiteral("frames"), frames);
    delete bmp;
    return out;
}

bool WallpaperService::apply(const QString &path, const QString &crop)
{
    const QString file = QDir::fromNativeSeparators(path.trimmed());
    if (file.isEmpty() || !QFileInfo::exists(file)) {
        d->error = QStringLiteral("请选择一个存在的图片文件");
        emit changed();
        return false;
    }
    d->cleanupSurface();
    QString copyError;
    const QString owned = ownedWallpaperPath(file, &copyError);
    if (owned.isEmpty()) {
        d->error = copyError;
        emit changed();
        return false;
    }
    d->path = owned;
    d->crop = crop.trimmed();
    d->error.clear();
    if (!d->loadGif(owned)) {
        emit changed();
        return false;
    }
    const int vw = GetSystemMetrics(78);
    const int vh = GetSystemMetrics(79);
    if (!d->ensureHostWindow()) {
        d->error = QStringLiteral("无法创建壁纸窗口");
        d->cleanupSurface();
        emit changed();
        return false;
    }
    if (!d->attachToDesktop(vw, vh)) {
        d->error = QStringLiteral("桌面壁纸层不可用（explorer 未运行？）");
        d->cleanupSurface();
        emit changed();
        return false;
    }
    d->resolveCrop(d->crop, vw, vh);
    if (!d->createSurface(vw, vh) || !d->drawFrame()) {
        if (d->error.isEmpty())
            d->error = QStringLiteral("GPU 合成初始化失败");
        d->cleanupSurface();
        emit changed();
        return false;
    }
    d->active = true;
    d->frameIndex = 0;
    if (d->frameCount > 1) {
        d->frameTimer.setInterval(d->delays.value(0, 100));
        d->frameTimer.start();
    }
    d->guardTimer.start();
    if (m_settings) {
        m_settings->setDynPath(d->path);
        m_settings->setDynCrop(d->crop);
        m_settings->setDynActive(true);
    }
    emit changed();
    return true;
}

void WallpaperService::stop()
{
    const bool wasActive = d->active;
    d->cleanupSurface();
    d->destroyWindow();
    d->error.clear();
    if (m_settings) {
        m_settings->setDynActive(false);
        d->path = m_settings->dynPath();
        d->crop = m_settings->dynCrop();
    }
    if (wasActive || true)
        emit changed();
}

void WallpaperService::startFromSettings()
{
    if (!m_settings || !m_settings->dynActive())
        return;
    QString path = m_settings->dynPath();
    if (path.isEmpty()) {
        QString error;
        path = ensureBundledDefaultWallpaper(&error);
        if (path.isEmpty()) {
            m_settings->setDynActive(false);
            return;
        }
    }
    if (!QFileInfo::exists(path)) {
        m_settings->setDynActive(false);
        return;
    }
    if (!apply(path, m_settings->dynCrop()))
        m_settings->setDynActive(false);
}

void WallpaperService::shutdown()
{
    d->cleanupSurface();
    d->destroyWindow();
}
