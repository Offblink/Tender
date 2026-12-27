#include "core/ClipboardService.h"

#include "core/FileManagerService.h"
#include "core/FileIconTheme.h"
#include "core/IconProvider.h"
#include "core/Settings.h"

#include <shellapi.h>
#include <shlobj.h>

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSaveFile>
#include <QUuid>

#include <cstring>

namespace {

constexpr int kMaxItems = 40;
constexpr int kMaxTextChars = 200000;
constexpr int kMaxFiles = 64;
constexpr qint64 kMaxImagePixels = 40000000;
constexpr wchar_t kClipboardClassName[] = L"TenderClipboardHistoryListener";

UINT excludeFormat()
{
    static const UINT fmt = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    return fmt;
}

UINT includeFormat()
{
    static const UINT fmt = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    return fmt;
}

UINT pngFormat()
{
    static const UINT fmt = RegisterClipboardFormatW(L"PNG");
    return fmt;
}

QString md5Hex(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex());
}

QString md5Hex(const QString &text)
{
    return md5Hex(text.toUtf8());
}

quint32 readU32(const QByteArray &b, int off)
{
    if (off + 4 > b.size())
        return 0;
    return quint32(quint8(b.at(off))) | (quint32(quint8(b.at(off + 1))) << 8)
        | (quint32(quint8(b.at(off + 2))) << 16) | (quint32(quint8(b.at(off + 3))) << 24);
}

void putU32(QByteArray &b, int off, quint32 v)
{
    b[off] = char(v & 0xff);
    b[off + 1] = char((v >> 8) & 0xff);
    b[off + 2] = char((v >> 16) & 0xff);
    b[off + 3] = char((v >> 24) & 0xff);
}

void putU16(QByteArray &b, int off, quint16 v)
{
    b[off] = char(v & 0xff);
    b[off + 1] = char((v >> 8) & 0xff);
}

/// Decode CF_DIB / CF_DIBV5 bytes by wrapping them in a BMP file header.
QImage imageFromDib(const QByteArray &dib)
{
    if (dib.size() < 40)
        return {};
    const quint32 headerSize = readU32(dib, 0);
    if (headerSize < 40 || int(headerSize) > dib.size())
        return {};
    const quint16 bpp = quint16(quint8(dib.at(14))) | (quint16(quint8(dib.at(15))) << 8);
    const quint32 compression = readU32(dib, 16);
    quint32 extra = 0;
    if (bpp <= 8)
        extra = (1u << bpp) * 4;
    if (compression == 3 && headerSize == 40)
        extra += 12;
    const quint32 offBits = 14 + headerSize + extra;
    QByteArray bmp;
    bmp.reserve(14 + dib.size());
    bmp.append("BM", 2);
    QByteArray meta(12, '\0');
    putU32(meta, 0, quint32(14 + dib.size()));
    putU32(meta, 4, 0);
    putU32(meta, 8, offBits);
    bmp.append(meta);
    bmp.append(dib);
    return QImage::fromData(bmp, "BMP");
}

QByteArray encodeDib(const QImage &source)
{
    QImage img = source.convertToFormat(QImage::Format_RGB32);
    if (img.isNull())
        return {};
    const int w = img.width();
    const int h = img.height();
    const quint32 imageSize = quint32(w) * quint32(h) * 4u;
    QByteArray dib;
    dib.reserve(int(40 + imageSize));
    dib.append(QByteArray(40, '\0'));
    putU32(dib, 0, 40);
    putU32(dib, 4, quint32(w));
    putU32(dib, 8, quint32(h));
    putU16(dib, 12, 1);
    putU16(dib, 14, 32);
    putU32(dib, 16, 0); // BI_RGB
    putU32(dib, 20, imageSize);
    putU32(dib, 24, 3780);
    putU32(dib, 28, 3780);
    QByteArray pixels(int(imageSize), '\0');
    const int rowBytes = w * 4;
    for (int y = 0; y < h; ++y) {
        const uchar *src = img.constScanLine(h - 1 - y);
        memcpy(pixels.data() + y * rowBytes, src, rowBytes);
    }
    dib.append(pixels);
    return dib;
}

bool putGlobalData(UINT format, const void *data, size_t size)
{
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!h)
        return false;
    void *p = GlobalLock(h);
    if (!p) {
        GlobalFree(h);
        return false;
    }
    memcpy(p, data, size);
    GlobalUnlock(h);
    if (!SetClipboardData(format, h)) {
        GlobalFree(h);
        return false;
    }
    return true;
}

bool putGlobalString(UINT format, const QString &text)
{
    const int chars = text.size() + 1;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, sizeof(wchar_t) * size_t(chars));
    if (!h)
        return false;
    wchar_t *p = static_cast<wchar_t *>(GlobalLock(h));
    if (!p) {
        GlobalFree(h);
        return false;
    }
    QVector<wchar_t> wide(text.size() + 1, L'\0');
    text.toWCharArray(wide.data());
    memcpy(p, wide.constData(), sizeof(wchar_t) * size_t(chars));
    GlobalUnlock(h);
    if (!SetClipboardData(format, h)) {
        GlobalFree(h);
        return false;
    }
    return true;
}

bool putGlobalFiles(const QStringList &paths)
{
    QByteArray blob(sizeof(DROPFILES), '\0');
    DROPFILES df{};
    df.pFiles = sizeof(DROPFILES);
    df.fWide = TRUE;
    memcpy(blob.data(), &df, sizeof(DROPFILES));
    for (const QString &path : paths) {
        const QString native = QDir::toNativeSeparators(path);
        QVector<wchar_t> chars(native.size() + 1, L'\0');
        native.toWCharArray(chars.data());
        blob.append(reinterpret_cast<const char *>(chars.constData()),
                    int(chars.size() * sizeof(wchar_t)));
    }
    // One extra wide NUL terminates the list (each path above already ends
    // with its own NUL).
    blob.append('\0');
    blob.append('\0');
    return putGlobalData(CF_HDROP, blob.constData(), size_t(blob.size()));
}

QStringList readClipboardFiles(UINT format)
{
    QStringList paths;
    HDROP drop = static_cast<HDROP>(GetClipboardData(format));
    if (!drop)
        return paths;
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
    const UINT limit = qMin<UINT>(count, UINT(kMaxFiles));
    for (UINT i = 0; i < limit; ++i) {
        const UINT len = DragQueryFileW(drop, i, nullptr, 0);
        if (len == 0 || len > 32767)
            continue;
        QVector<wchar_t> buf(int(len) + 1, L'\0');
        if (DragQueryFileW(drop, i, buf.data(), len + 1) > 0) {
            const QString path = QString::fromWCharArray(buf.constData());
            if (!path.isEmpty())
                paths.append(path);
        }
    }
    return paths;
}

QString readClipboardText()
{
    QString text;
    HGLOBAL h = GetClipboardData(CF_UNICODETEXT);
    if (!h)
        return text;
    const wchar_t *p = static_cast<const wchar_t *>(GlobalLock(h));
    if (!p)
        return text;
    text = QString::fromWCharArray(p);
    GlobalUnlock(h);
    return text;
}

QImage readClipboardImage()
{
    QImage image;
    const UINT png = pngFormat();
    if (png && IsClipboardFormatAvailable(png)) {
        HGLOBAL h = GetClipboardData(png);
        if (h) {
            const void *p = GlobalLock(h);
            if (p) {
                const SIZE_T bytes = GlobalSize(h);
                image = QImage::fromData(static_cast<const uchar *>(p), int(bytes), "PNG");
                GlobalUnlock(h);
            }
        }
    }
    if (!image.isNull())
        return image;
    for (UINT fmt : {UINT(CF_DIB), UINT(CF_DIBV5)}) {
        if (!IsClipboardFormatAvailable(fmt))
            continue;
        HGLOBAL h = GetClipboardData(fmt);
        if (!h)
            continue;
        const void *p = GlobalLock(h);
        if (!p)
            continue;
        const SIZE_T bytes = GlobalSize(h);
        const QByteArray dib(static_cast<const char *>(p), int(bytes));
        GlobalUnlock(h);
        image = imageFromDib(dib);
        if (!image.isNull())
            return image;
    }
    return image;
}

QImage loadImageFile(const QString &path)
{
    if (path.isEmpty())
        return {};
    QImageReader reader(path);
    reader.setAutoTransform(true);
    return reader.read();
}

QString previewForText(const QString &text)
{
    QString t = text;
    if (t.size() > 600) {
        t.truncate(600);
        t.append(QChar(0x2026));
    }
    return t;
}

} // namespace

ClipboardService::ClipboardService(Settings *settings, IconStore *icons, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_icons(icons)
{
    m_enabled = !m_settings || m_settings->hotkeyClipboard() == QStringLiteral("win+v");
    m_pollTimer.setInterval(900);
    connect(&m_pollTimer, &QTimer::timeout, this, [this]() {
        if (!m_enabled)
            return;
        if (GetClipboardSequenceNumber() != m_lastSeq)
            scheduleCapture();
    });
    m_captureTimer.setSingleShot(true);
    connect(&m_captureTimer, &QTimer::timeout, this, [this]() {
        if (!m_enabled)
            return;
        const DWORD seq = GetClipboardSequenceNumber();
        if (seq == m_lastSeq) {
            m_captureAttempts = 0;
            return;
        }
        const int result = captureCurrent();
        if (result < 0) {
            if (++m_captureAttempts < 8) {
                m_captureTimer.start(40);
            } else {
                m_captureAttempts = 0;
            }
        } else {
            m_captureAttempts = 0;
        }
    });
    load();
    m_lastSeq = GetClipboardSequenceNumber();
}

ClipboardService::~ClipboardService()
{
    stop();
}

QString ClipboardService::clipboardDir() const
{
    const QString dir = QDir(Settings::configDir()).filePath(QStringLiteral("clipboard"));
    QDir().mkpath(dir);
    return dir;
}

void ClipboardService::load()
{
    m_store.clear();
    const QString histPath = QDir(clipboardDir()).filePath(QStringLiteral("history.json"));
    QFile file(histPath);
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        const QJsonArray arr = doc.object().value(QStringLiteral("items")).toArray();
        for (const QJsonValue &v : arr) {
            Item item;
            if (!itemFromJson(v.toObject(), &item))
                continue;
            if (item.kind == QStringLiteral("image")) {
                const QString imgPath = QDir(clipboardDir()).filePath(item.imageFile);
                if (item.imageFile.isEmpty() || !QFileInfo::exists(imgPath))
                    continue;
            }
            m_store.append(item);
            if (m_store.size() >= kMaxItems)
                break;
        }
    }
    m_items.clear();
    for (const Item &item : m_store) {
        ensureVisuals(item);
        m_items.append(itemToVariant(item));
    }
}

void ClipboardService::save() const
{
    QJsonArray arr;
    for (const Item &item : m_store)
        arr.append(itemToJson(item));
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("items"), arr);
    QSaveFile file(QDir(clipboardDir()).filePath(QStringLiteral("history.json")));
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

bool ClipboardService::itemFromJson(const QJsonObject &obj, Item *out)
{
    if (!out)
        return false;
    Item item;
    item.id = obj.value(QStringLiteral("id")).toString();
    item.kind = obj.value(QStringLiteral("kind")).toString();
    item.text = obj.value(QStringLiteral("text")).toString();
    item.imageFile = obj.value(QStringLiteral("imageFile")).toString();
    item.hash = obj.value(QStringLiteral("hash")).toString();
    item.width = obj.value(QStringLiteral("width")).toInt();
    item.height = obj.value(QStringLiteral("height")).toInt();
    item.timestamp = qint64(obj.value(QStringLiteral("timestamp")).toDouble());
    const QJsonArray paths = obj.value(QStringLiteral("paths")).toArray();
    for (const QJsonValue &v : paths)
        item.paths.append(v.toString());
    if (item.id.isEmpty())
        return false;
    if (item.kind != QStringLiteral("text") && item.kind != QStringLiteral("image")
        && item.kind != QStringLiteral("files"))
        return false;
    if (item.kind == QStringLiteral("files") && item.paths.isEmpty())
        return false;
    if (item.kind == QStringLiteral("text") && item.text.isEmpty())
        return false;
    if (item.kind == QStringLiteral("image") && item.imageFile.isEmpty())
        return false;
    *out = item;
    return true;
}

QJsonObject ClipboardService::itemToJson(const Item &item) const
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), item.id);
    o.insert(QStringLiteral("kind"), item.kind);
    o.insert(QStringLiteral("hash"), item.hash);
    o.insert(QStringLiteral("timestamp"), double(item.timestamp));
    if (item.kind == QStringLiteral("text"))
        o.insert(QStringLiteral("text"), item.text);
    if (item.kind == QStringLiteral("image")) {
        o.insert(QStringLiteral("imageFile"), item.imageFile);
        o.insert(QStringLiteral("width"), item.width);
        o.insert(QStringLiteral("height"), item.height);
    }
    if (item.kind == QStringLiteral("files")) {
        QJsonArray arr;
        for (const QString &p : item.paths)
            arr.append(p);
        o.insert(QStringLiteral("paths"), arr);
    }
    return o;
}

QVariantMap ClipboardService::itemToVariant(const Item &item) const
{
    QVariantMap m;
    m.insert(QStringLiteral("id"), item.id);
    m.insert(QStringLiteral("kind"), item.kind);
    m.insert(QStringLiteral("timestamp"), double(item.timestamp));
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(item.timestamp);
    m.insert(QStringLiteral("timeText"), dt.toString(QStringLiteral("HH:mm")));
    if (item.kind == QStringLiteral("text")) {
        m.insert(QStringLiteral("preview"), previewForText(item.text));
        m.insert(QStringLiteral("length"), item.text.size());
    } else if (item.kind == QStringLiteral("image")) {
        m.insert(QStringLiteral("imageKey"), QStringLiteral("clipimg:") + item.id);
        m.insert(QStringLiteral("width"), item.width);
        m.insert(QStringLiteral("height"), item.height);
    } else if (item.kind == QStringLiteral("files")) {
        QVariantList files;
        for (int i = 0; i < item.paths.size(); ++i) {
            const QString &path = item.paths.at(i);
            QVariantMap f;
            const QFileInfo fi(path);
            const QString ext = fi.suffix().toLower();
            const bool isLnk = ext == QStringLiteral("lnk");
            const bool isDir = fi.isDir();
            QString resolvedTarget;
            if (isLnk)
                resolvedTarget = winutil::resolveShortcutTarget(path);
            const bool isDirShortcut =
                isLnk && !resolvedTarget.isEmpty() && QFileInfo(resolvedTarget).isDir();
            // Folders and folder shortcuts use Tender's own folder glyph (with
            // the shortcut badge) — never a blank or native Shell folder icon.
            const QString iconKey = QStringLiteral("clipfile:%1:%2").arg(item.id).arg(i);
            const bool hasShellIcon = !isDir && !isDirShortcut && m_icons
                && m_icons->contains(iconKey);
            f.insert(QStringLiteral("path"), path);
            f.insert(QStringLiteral("name"), fi.fileName());
            f.insert(QStringLiteral("isImage"), !isDir && !isLnk
                     && FileManagerService::isImageExtension(ext));
            f.insert(QStringLiteral("isDir"), isDir);
            f.insert(QStringLiteral("isLnk"), isLnk);
            f.insert(QStringLiteral("isDirShortcut"), isDirShortcut);
            f.insert(QStringLiteral("glyph"),
                     (isDir || isDirShortcut)
                         ? QStringLiteral("folder")
                         : FileIconTheme::kindFor(fi.fileName(), false, ext, isLnk));
            f.insert(QStringLiteral("iconKey"), hasShellIcon ? iconKey : QString());
            files.append(f);
        }
        m.insert(QStringLiteral("files"), files);
    }
    return m;
}

void ClipboardService::ensureVisuals(const Item &item)
{
    if (!m_icons)
        return;
    if (item.kind == QStringLiteral("image")) {
        const QString key = QStringLiteral("clipimg:") + item.id;
        if (m_icons->contains(key))
            return;
        const QString path = QDir(clipboardDir()).filePath(item.imageFile);
        const QImage img = loadImageFile(path);
        if (!img.isNull()) {
            const QImage thumb = img.scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            m_icons->setImage(key, thumb);
        }
        return;
    }
    if (item.kind == QStringLiteral("files")) {
        for (int i = 0; i < item.paths.size(); ++i) {
            const QString &path = item.paths.at(i);
            const QString key = QStringLiteral("clipfile:%1:%2").arg(item.id).arg(i);
            if (m_icons->contains(key))
                continue;
            const QFileInfo fi(path);
            if (!fi.exists() || fi.isDir())
                continue;
            const QString ext = fi.suffix().toLower();
            const bool isLnk = ext == QStringLiteral("lnk");
            if (isLnk) {
                const QString target = winutil::resolveShortcutTarget(path);
                if (!target.isEmpty() && QFileInfo(target).isDir())
                    continue; // folder shortcut: Tender folder glyph + shortcut badge
            }
            QImage icon;
            if (!isLnk && FileManagerService::isImageExtension(ext))
                icon = FileManagerService::shellThumbnail(path, 128);
            if (icon.isNull())
                icon = FileManagerService::shellFileTypeIcon(path, ext, true);
            if (!icon.isNull()) {
                if (icon.width() > 128 || icon.height() > 128)
                    icon = icon.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                m_icons->setImage(key, icon);
            }
        }
    }
}

void ClipboardService::prepareVisuals()
{
    bool changed = false;
    for (const Item &item : m_store)
        ensureVisuals(item);
    m_items.clear();
    for (const Item &item : m_store)
        m_items.append(itemToVariant(item));
    Q_UNUSED(changed);
    emit itemsChanged();
}

void ClipboardService::deleteItemFiles(const Item &item)
{
    if (item.kind == QStringLiteral("image") && !item.imageFile.isEmpty()) {
        const QString path = QDir(clipboardDir()).filePath(item.imageFile);
        QFile::remove(path);
    }
}

int ClipboardService::captureCurrent(bool force)
{
    if (!m_enabled)
        return 0;
    const DWORD seq = GetClipboardSequenceNumber();
    if (!force && seq == m_lastSeq)
        return 0;
    if (!OpenClipboard(nullptr))
        return -1;

    const UINT excludeFmt = excludeFormat();
    if (excludeFmt && IsClipboardFormatAvailable(excludeFmt)) {
        CloseClipboard();
        m_lastSeq = seq;
        return 0;
    }
    const UINT includeFmt = includeFormat();
    if (includeFmt && IsClipboardFormatAvailable(includeFmt)) {
        bool include = true;
        if (HANDLE h = GetClipboardData(includeFmt)) {
            if (const void *p = GlobalLock(h)) {
                const DWORD v = *static_cast<const DWORD *>(p);
                GlobalUnlock(h);
                include = v != 0;
            }
        }
        if (!include) {
            CloseClipboard();
            m_lastSeq = seq;
            return 0;
        }
    }

    Item item;
    item.timestamp = QDateTime::currentMSecsSinceEpoch();
    item.id = QUuid::createUuid().toString(QUuid::Id128).left(12);

    QByteArray imagePng;
    if (IsClipboardFormatAvailable(CF_HDROP)) {
        const QStringList paths = readClipboardFiles(CF_HDROP);
        if (!paths.isEmpty()) {
            item.kind = QStringLiteral("files");
            item.paths = paths;
            item.hash = md5Hex(paths.join(QChar('\n')));
        }
    }
    if (item.kind.isEmpty() && IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        const QString text = readClipboardText();
        if (!text.isEmpty()) {
            if (text.size() > kMaxTextChars) {
                CloseClipboard();
                m_lastSeq = seq;
                return 0;
            }
            item.kind = QStringLiteral("text");
            item.text = text;
            item.hash = md5Hex(text);
        }
    }
    if (item.kind.isEmpty()) {
        QImage image = readClipboardImage();
        if (!image.isNull()) {
            const qint64 pixels = qint64(image.width()) * qint64(image.height());
            if (pixels > kMaxImagePixels || image.width() > 10000 || image.height() > 10000) {
                CloseClipboard();
                m_lastSeq = seq;
                return 0;
            }
            QBuffer buffer(&imagePng);
            buffer.open(QIODevice::WriteOnly);
            image.save(&buffer, "PNG");
            buffer.close();
            if (imagePng.isEmpty() || imagePng.size() > 32 * 1024 * 1024) {
                CloseClipboard();
                m_lastSeq = seq;
                return 0;
            }
            item.kind = QStringLiteral("image");
            item.width = image.width();
            item.height = image.height();
            item.hash = md5Hex(imagePng);
        }
    }
    CloseClipboard();
    m_lastSeq = seq;
    if (item.kind.isEmpty())
        return 0;

    // Dedupe: same content already in history -> move that entry to the top.
    for (int i = 0; i < m_store.size(); ++i) {
        if (m_store.at(i).kind == item.kind && m_store.at(i).hash == item.hash) {
            Item existing = m_store.takeAt(i);
            existing.timestamp = item.timestamp;
            m_store.prepend(existing);
            while (m_store.size() > kMaxItems) {
                const Item dropped = m_store.takeLast();
                deleteItemFiles(dropped);
            }
            m_items.clear();
            for (const Item &it : m_store)
                m_items.append(itemToVariant(it));
            save();
            emit itemsChanged();
            return 1;
        }
    }

    if (item.kind == QStringLiteral("image")) {
        item.imageFile = item.id + QStringLiteral(".png");
        const QString imgPath = QDir(clipboardDir()).filePath(item.imageFile);
        QFile f(imgPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || f.write(imagePng) != imagePng.size()) {
            return 0;
        }
        f.close();
    }
    m_store.prepend(item);
    while (m_store.size() > kMaxItems) {
        const Item dropped = m_store.takeLast();
        deleteItemFiles(dropped);
    }
    ensureVisuals(item);
    m_items.clear();
    for (const Item &it : m_store)
        m_items.append(itemToVariant(it));
    save();
    emit itemsChanged();
    return 1;
}

void ClipboardService::removeItem(const QString &id)
{
    for (int i = 0; i < m_store.size(); ++i) {
        if (m_store.at(i).id == id) {
            const Item item = m_store.takeAt(i);
            deleteItemFiles(item);
            m_items.clear();
            for (const Item &it : m_store)
                m_items.append(itemToVariant(it));
            save();
            emit itemsChanged();
            return;
        }
    }
}

void ClipboardService::clearAll()
{
    for (const Item &item : m_store)
        deleteItemFiles(item);
    m_store.clear();
    m_items.clear();
    save();
    emit itemsChanged();
}

bool ClipboardService::activateItem(const QString &id)
{
    int index = -1;
    for (int i = 0; i < m_store.size(); ++i) {
        if (m_store.at(i).id == id) {
            index = i;
            break;
        }
    }
    if (index < 0)
        return false;
    Item item = m_store.at(index);
    if (!OpenClipboard(nullptr))
        return false;
    EmptyClipboard();
    bool ok = false;
    if (item.kind == QStringLiteral("text")) {
        ok = putGlobalString(CF_UNICODETEXT, item.text);
    } else if (item.kind == QStringLiteral("files")) {
        ok = putGlobalFiles(item.paths);
    } else if (item.kind == QStringLiteral("image")) {
        const QString path = QDir(clipboardDir()).filePath(item.imageFile);
        const QImage img = loadImageFile(path);
        if (!img.isNull()) {
            const QByteArray dib = encodeDib(img);
            if (!dib.isEmpty())
                ok = putGlobalData(CF_DIB, dib.constData(), size_t(dib.size()));
            QByteArray png;
            if (ok) {
                QBuffer buffer(&png);
                buffer.open(QIODevice::WriteOnly);
                img.save(&buffer, "PNG");
                buffer.close();
                if (!png.isEmpty())
                    putGlobalData(pngFormat(), png.constData(), size_t(png.size()));
            }
        }
    }
    CloseClipboard();
    if (!ok)
        return false;
    m_lastSeq = GetClipboardSequenceNumber();
    // Selected entry moves to the top of history.
    if (index > 0) {
        Item moved = m_store.takeAt(index);
        moved.timestamp = QDateTime::currentMSecsSinceEpoch();
        m_store.prepend(moved);
        m_items.clear();
        for (const Item &it : m_store)
            m_items.append(itemToVariant(it));
        save();
        emit itemsChanged();
    }
    return true;
}

void ClipboardService::onClipboardUpdate()
{
    scheduleCapture();
}

void ClipboardService::scheduleCapture()
{
    if (!m_enabled || !m_listening)
        return;
    m_captureAttempts = 0;
    m_captureTimer.start(35);
}

LRESULT CALLBACK ClipboardService::clipboardWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    auto *self = reinterpret_cast<ClipboardService *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_CLIPBOARDUPDATE && self) {
        self->onClipboardUpdate();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void ClipboardService::start()
{
    if (m_listening || !m_enabled)
        return;
    static ATOM classAtom = 0;
    const HINSTANCE hinst = GetModuleHandleW(nullptr);
    if (!classAtom) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &ClipboardService::clipboardWndProc;
        wc.hInstance = hinst;
        wc.lpszClassName = kClipboardClassName;
        classAtom = RegisterClassExW(&wc);
        if (!classAtom)
            return;
    }
    HWND hwnd = CreateWindowExW(0, kClipboardClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                                nullptr, hinst, this);
    if (!hwnd)
        return;
    if (!AddClipboardFormatListener(hwnd)) {
        DestroyWindow(hwnd);
        return;
    }
    m_hwnd = hwnd;
    m_listening = true;
    m_lastSeq = GetClipboardSequenceNumber();
    m_pollTimer.start();
}

void ClipboardService::stop()
{
    m_pollTimer.stop();
    m_captureTimer.stop();
    if (m_hwnd) {
        HWND hwnd = static_cast<HWND>(m_hwnd);
        RemoveClipboardFormatListener(hwnd);
        DestroyWindow(hwnd);
        m_hwnd = nullptr;
    }
    m_listening = false;
}

void ClipboardService::setEnabled(bool enabled)
{
    const bool changed = enabled != m_enabled;
    m_enabled = enabled;
    if (enabled) {
        if (!m_listening)
            start();
    } else {
        stop();
    }
    Q_UNUSED(changed);
}

QJsonObject ClipboardService::probeJson() const
{
    QJsonObject root;
    root.insert(QStringLiteral("enabled"), m_enabled);
    root.insert(QStringLiteral("listening"), m_listening);
    root.insert(QStringLiteral("count"), m_items.size());
    QJsonArray arr;
    for (const QVariant &v : m_items)
        arr.append(QJsonObject::fromVariantMap(v.toMap()));
    root.insert(QStringLiteral("items"), arr);
    return root;
}
