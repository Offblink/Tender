#include "core/AwayTools.h"

#include "core/AwayBackup.h"
#include "core/AwaySession.h"
#include "core/AwayStore.h"
#include "core/EverythingSearch.h"
#include "core/Settings.h"

#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#ifndef FOFX_RECYCLEONDELETE
#define FOFX_RECYCLEONDELETE 0x00080000
#endif

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QUuid>
#include <QXmlStreamReader>

#include <QtCore/private/qzipreader_p.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

namespace {

using namespace AwayProtocol;

constexpr qint64 kMaxReadBytes = 64 * 1024;
constexpr int kMaxSearchLimit = 100;
constexpr int kListLimit = 5000;
constexpr qint64 kEverythingSendTimeoutMs = 250;
constexpr qint64 kEverythingReplyWaitMs = 400;
constexpr DWORD kEverythingCopyDataQuery2W = 18;
constexpr DWORD kQueryFlagFolder = 0x00000001;

QJsonObject makeOk()
{
    QJsonObject object;
    object.insert(QStringLiteral("ok"), true);
    return object;
}

QJsonObject makeError(const QString &code, const QString &message)
{
    QJsonObject object;
    object.insert(QStringLiteral("ok"), false);
    object.insert(QStringLiteral("code"), code);
    object.insert(QStringLiteral("message"), message);
    return object;
}

QString win32Message(DWORD err)
{
    if (err == 0)
        return QString();
    wchar_t *buffer = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
                                       | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                   reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    QString text;
    if (n > 0 && buffer)
        text = QString::fromWCharArray(buffer, int(n)).trimmed();
    if (buffer)
        LocalFree(buffer);
    if (text.isEmpty())
        text = QStringLiteral("Win32 错误 %1").arg(err);
    return text;
}

QString codeForWin32(DWORD err)
{
    switch (err) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return QStringLiteral("not_found");
    case ERROR_ACCESS_DENIED:
    case ERROR_PRIVILEGE_NOT_HELD:
        return QStringLiteral("access_denied");
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return QStringLiteral("busy");
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        return QStringLiteral("exists");
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        return QStringLiteral("disk_full");
    case ERROR_WRITE_PROTECT:
        return QStringLiteral("read_only");
    case ERROR_DIRECTORY:
        return QStringLiteral("not_a_directory");
    case ERROR_INVALID_NAME:
    case ERROR_INVALID_PARAMETER:
    case ERROR_BAD_PATHNAME:
    case ERROR_FILENAME_EXCED_RANGE:
        return QStringLiteral("invalid_path");
    default:
        return QStringLiteral("io_error");
    }
}

QJsonObject winErrorResult(DWORD err, const QString &context)
{
    const QString code = codeForWin32(err);
    const QString suffix = context.isEmpty() ? QString()
                                             : QStringLiteral("（%1）").arg(context);
    return makeError(code, QStringLiteral("%1%2").arg(win32Message(err), suffix));
}

QString homeDir()
{
    const QString env = qEnvironmentVariable("USERPROFILE").trimmed();
    const QString home = env.isEmpty() ? QDir::homePath() : env;
    return QDir::toNativeSeparators(home);
}

std::wstring toFsPath(const QString &path)
{
    QString native = QDir::toNativeSeparators(path);
    if (native.startsWith(QStringLiteral("\\\\?\\")))
        return native.toStdWString();
    if (native.startsWith(QStringLiteral("\\\\")))
        return (QStringLiteral("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
    if (native.size() >= 2 && native.at(0).isLetter() && native.at(1) == QLatin1Char(':'))
        return (QStringLiteral("\\\\?\\") + native).toStdWString();
    if (!QDir::isAbsolutePath(native))
        native = QDir::toNativeSeparators(QFileInfo(native).absoluteFilePath());
    return native.toStdWString();
}

QString stripTrailingSep(const QString &path)
{
    QString s = path;
    if (s.size() >= 3 && s.endsWith(QLatin1Char('\\')) && s.at(s.size() - 2) == QLatin1Char(':'))
        return s;
    if (s.size() >= 2 && s.endsWith(QLatin1Char('\\')) && s.at(s.size() - 2) == QLatin1Char('\\'))
        return s; // UNC root-ish
    while (s.size() > 1 && (s.endsWith(QLatin1Char('\\')) || s.endsWith(QLatin1Char('/'))))
        s.chop(1);
    return s;
}

QString parentPathOf(const QString &path)
{
    const QString s = stripTrailingSep(path);
    if (s.startsWith(QStringLiteral("\\\\?\\"))) {
        const QString rest = s.mid(4);
        if (rest.size() == 3 && rest.at(1) == QLatin1Char(':') && rest.at(2) == QLatin1Char('\\'))
            return QString(); // extended drive root
        if (rest.compare(QStringLiteral("UNC"), Qt::CaseInsensitive) == 0)
            return QString();
        if (rest.startsWith(QStringLiteral("UNC\\"), Qt::CaseInsensitive)) {
            const QStringList parts = rest.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
            if (parts.size() <= 3)
                return QString(); // extended UNC share root
        }
    }
    if (s.size() <= 3 && s.endsWith(QLatin1Char('\\')) && s.contains(QLatin1Char(':')))
        return QString(); // drive root
    int idx = s.lastIndexOf(QLatin1Char('\\'));
    idx = qMax(idx, int(s.lastIndexOf(QLatin1Char('/'))));
    if (idx <= 0)
        return QString();
    QString parent = s.left(idx);
    if (parent.endsWith(QLatin1Char(':')))
        parent += QLatin1Char('\\');
    if (parent == QStringLiteral("\\\\?\\") || parent == QStringLiteral("\\\\"))
        return QString();
    return parent;
}

QString joinPath(const QString &base, const QString &name)
{
    QString b = stripTrailingSep(base);
    if (b.isEmpty())
        return name;
    if (b.endsWith(QLatin1Char('\\')) || b.endsWith(QLatin1Char('/')))
        return b + name;
    return b + QLatin1Char('\\') + name;
}

DWORD attrsOf(const QString &path)
{
    if (path.isEmpty())
        return INVALID_FILE_ATTRIBUTES;
    const std::wstring w = toFsPath(path);
    return GetFileAttributesW(w.c_str());
}

bool attrsExistError(DWORD *errOut = nullptr)
{
    if (errOut)
        *errOut = GetLastError();
    return false;
}

quint64 fileSizeOf(const QString &path)
{
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(toFsPath(path).c_str(), GetFileExInfoStandard, &fad))
        return 0;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        return 0;
    return (quint64(fad.nFileSizeHigh) << 32) | quint64(fad.nFileSizeLow);
}

QString fileTimeToIso(const FILETIME &ft)
{
    const quint64 ticks = (quint64(ft.dwHighDateTime) << 32) | quint64(ft.dwLowDateTime);
    const qint64 unixMs = qint64(ticks / 10000ULL) - 11644473600000LL;
    return QDateTime::fromMSecsSinceEpoch(unixMs, Qt::UTC).toString(Qt::ISODate);
}

QString entryTypeFromAttrs(DWORD attrs)
{
    if (attrs & FILE_ATTRIBUTE_DIRECTORY)
        return QStringLiteral("directory");
    return QStringLiteral("file");
}

QString typeWord(DWORD attrs)
{
    if (attrs & FILE_ATTRIBUTE_DIRECTORY)
        return QStringLiteral("directory");
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
        return QStringLiteral("other");
    return QStringLiteral("file");
}

struct ChildEntry {
    QString name;
    DWORD attrs = 0;
    quint64 size = 0;
    FILETIME mtime{};
};

/// Lists direct children of `dir` (no recursion). Returns false with errOut
/// set when the directory cannot be opened.
bool listChildrenRaw(const QString &dir, QVector<ChildEntry> *out, DWORD *errOut,
                     int limit = -1, bool *truncated = nullptr)
{
    if (out)
        out->clear();
    if (truncated)
        *truncated = false;
    std::wstring base = toFsPath(dir);
    if (base.empty())
        return attrsExistError(errOut);
    if (base.back() != L'\\' && base.back() != L'/')
        base.push_back(L'\\');
    const std::wstring pattern = base + L"*";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND)
            return true; // empty directory
        if (errOut)
            *errOut = e;
        return false;
    }
    do {
        const QString name = QString::fromWCharArray(fd.cFileName);
        if (name == QLatin1String(".") || name == QLatin1String(".."))
            continue;
        ChildEntry entry;
        entry.name = name;
        entry.attrs = fd.dwFileAttributes;
        entry.size = (entry.attrs & FILE_ATTRIBUTE_DIRECTORY)
                         ? 0
                         : ((quint64(fd.nFileSizeHigh) << 32) | quint64(fd.nFileSizeLow));
        entry.mtime = fd.ftLastWriteTime;
        if (limit > 0 && out && out->size() >= limit) {
            if (truncated)
                *truncated = true;
            break;
        }
        if (out)
            out->push_back(entry);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return true;
}

quint64 treeSizeOf(const QString &path)
{
    const DWORD attrs = attrsOf(path);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return 0;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
        return fileSizeOf(path);
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
        return 0;
    quint64 total = 0;
    QVector<ChildEntry> children;
    DWORD err = 0;
    if (!listChildrenRaw(path, &children, &err))
        return 0;
    for (const ChildEntry &child : children) {
        const QString childPath = joinPath(path, child.name);
        if (child.attrs & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(child.attrs & FILE_ATTRIBUTE_REPARSE_POINT))
                total += treeSizeOf(childPath);
        } else {
            total += child.size;
        }
    }
    return total;
}

bool writeAllHandle(HANDLE h, const QByteArray &bytes, DWORD *errOut)
{
    qint64 written = 0;
    const qint64 total = bytes.size();
    while (written < total) {
        const DWORD chunk = DWORD(qMin<qint64>(total - written, 1024 * 1024));
        DWORD n = 0;
        if (!WriteFile(h, bytes.constData() + written, chunk, &n, nullptr) || n == 0) {
            if (errOut)
                *errOut = GetLastError();
            return false;
        }
        written += n;
    }
    if (!FlushFileBuffers(h)) {
        if (errOut)
            *errOut = GetLastError();
        return false;
    }
    return true;
}

QString siblingTempPath(const QString &target)
{
    const QString parent = parentPathOf(target);
    const QString name = QFileInfo(stripTrailingSep(target)).fileName();
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return joinPath(parent, QStringLiteral(".%1.tender-tmp-%2").arg(name, token));
}

/// Writes bytes to a fresh temp file next to `target`, then atomically moves
/// it into place. Returns false with errOut when anything fails (temp removed).
bool writeAtomic(const QString &target, const QByteArray &bytes, bool replaceExisting, DWORD *errOut)
{
    const QString temp = siblingTempPath(target);
    HANDLE h = CreateFileW(toFsPath(temp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (errOut)
            *errOut = GetLastError();
        return false;
    }
    DWORD writeErr = 0;
    const bool wrote = writeAllHandle(h, bytes, &writeErr);
    const BOOL closed = CloseHandle(h);
    if (!wrote || !closed) {
        DeleteFileW(toFsPath(temp).c_str());
        if (errOut)
            *errOut = writeErr != 0 ? writeErr : GetLastError();
        return false;
    }
    DWORD flags = MOVEFILE_WRITE_THROUGH;
    if (replaceExisting)
        flags |= MOVEFILE_REPLACE_EXISTING;
    if (!MoveFileExW(toFsPath(temp).c_str(), toFsPath(target).c_str(), flags)) {
        const DWORD e = GetLastError();
        DeleteFileW(toFsPath(temp).c_str());
        if (errOut)
            *errOut = e;
        return false;
    }
    return true;
}

bool createDirRecursive(const QString &path, DWORD *errOut)
{
    DWORD attrs = attrsOf(path);
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        if (attrs & FILE_ATTRIBUTE_DIRECTORY)
            return true;
        if (errOut)
            *errOut = ERROR_ALREADY_EXISTS;
        return false;
    }
    const QString parent = parentPathOf(path);
    if (!parent.isEmpty() && parent.compare(path, Qt::CaseInsensitive) != 0) {
        if (!createDirRecursive(parent, errOut))
            return false;
    }
    if (!CreateDirectoryW(toFsPath(path).c_str(), nullptr)) {
        const DWORD e = GetLastError();
        if (e == ERROR_ALREADY_EXISTS) {
            attrs = attrsOf(path);
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY))
                return true;
        }
        if (errOut)
            *errOut = e;
        return false;
    }
    return true;
}

bool removeTreeRaw(const QString &path, DWORD *errOut)
{
    const DWORD attrs = attrsOf(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        if (errOut)
            *errOut = GetLastError();
        return false;
    }
    const std::wstring w = toFsPath(path);
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        if (attrs & FILE_ATTRIBUTE_READONLY)
            SetFileAttributesW(w.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
        if (!DeleteFileW(w.c_str())) {
            if (errOut)
                *errOut = GetLastError();
            return false;
        }
        return true;
    }
    // Reparse points (junctions/symlinks) are removed as links, never traversed.
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
        if (!RemoveDirectoryW(w.c_str())) {
            if (errOut)
                *errOut = GetLastError();
            return false;
        }
        return true;
    }
    QVector<ChildEntry> children;
    DWORD listErr = 0;
    if (!listChildrenRaw(path, &children, &listErr)) {
        if (errOut)
            *errOut = listErr;
        return false;
    }
    for (const ChildEntry &child : children) {
        DWORD childErr = 0;
        if (!removeTreeRaw(joinPath(path, child.name), &childErr)) {
            if (errOut)
                *errOut = childErr;
            return false;
        }
    }
    if (attrs & FILE_ATTRIBUTE_READONLY)
        SetFileAttributesW(w.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
    if (!RemoveDirectoryW(w.c_str())) {
        if (errOut)
            *errOut = GetLastError();
        return false;
    }
    return true;
}

bool copyTreeRaw(const QString &src, const QString &dst, int *filesOut, quint64 *bytesOut,
                 DWORD *errOut)
{
    const DWORD attrs = attrsOf(src);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        if (errOut)
            *errOut = GetLastError();
        return false;
    }
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        if (!CopyFileW(toFsPath(src).c_str(), toFsPath(dst).c_str(), FALSE)) {
            if (errOut)
                *errOut = GetLastError();
            return false;
        }
        if (filesOut)
            ++*filesOut;
        if (bytesOut)
            *bytesOut += fileSizeOf(src);
        return true;
    }
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
        return true; // never follow junctions/symlinks while copying
    const DWORD dstAttrs = attrsOf(dst);
    if (dstAttrs == INVALID_FILE_ATTRIBUTES) {
        if (!CreateDirectoryW(toFsPath(dst).c_str(), nullptr)) {
            const DWORD e = GetLastError();
            if (e != ERROR_ALREADY_EXISTS || !(attrsOf(dst) & FILE_ATTRIBUTE_DIRECTORY)) {
                if (errOut)
                    *errOut = e;
                return false;
            }
        }
    } else if ((dstAttrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        if (errOut)
            *errOut = ERROR_ALREADY_EXISTS;
        return false;
    }
    QVector<ChildEntry> children;
    DWORD listErr = 0;
    if (!listChildrenRaw(src, &children, &listErr)) {
        if (errOut)
            *errOut = listErr;
        return false;
    }
    for (const ChildEntry &child : children) {
        DWORD childErr = 0;
        if (!copyTreeRaw(joinPath(src, child.name), joinPath(dst, child.name), filesOut,
                         bytesOut, &childErr)) {
            if (errOut)
                *errOut = childErr;
            return false;
        }
    }
    return true;
}

bool looksBinary(const QByteArray &data)
{
    if (data.isEmpty())
        return false;
    int suspicious = 0;
    for (char raw : data) {
        const unsigned char b = static_cast<unsigned char>(raw);
        if (b == 0)
            return true;
        if (b < 0x09 || (b > 0x0D && b < 0x20) || b == 0x7F)
            ++suspicious;
    }
    return suspicious * 10 > data.size();
}

// ---- Synchronous single-shot Everything IPC (bounded) -------------------

struct AwayEverythingCtx {
    quint32 replyId = 0;
    QByteArray data;
    bool gotReply = false;
};

LRESULT CALLBACK awayEverythingReplyProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_COPYDATA) {
        auto *cds = reinterpret_cast<COPYDATASTRUCT *>(lParam);
        auto *ctx = reinterpret_cast<AwayEverythingCtx *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (ctx && cds && cds->dwData == ctx->replyId && cds->lpData && cds->cbData > 0) {
            ctx->data = QByteArray(static_cast<const char *>(cds->lpData), int(cds->cbData));
            ctx->gotReply = true;
            return TRUE;
        }
        return FALSE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool everythingQueryOnce(HWND everythingHwnd, HWND replyHwnd, AwayEverythingCtx &ctx,
                         const QString &query, int maxResults, quint32 replyId, QByteArray *out)
{
    ctx.replyId = replyId;
    ctx.gotReply = false;
    ctx.data.clear();
    QByteArray packet = EverythingSearch::buildQueryPacket(reinterpret_cast<quintptr>(replyHwnd),
                                                           replyId, query, maxResults);
    COPYDATASTRUCT cds{};
    cds.dwData = kEverythingCopyDataQuery2W;
    cds.cbData = DWORD(packet.size());
    cds.lpData = packet.data();
    DWORD_PTR sendResult = 0;
    const LRESULT sent = SendMessageTimeoutW(
        everythingHwnd, WM_COPYDATA, reinterpret_cast<WPARAM>(replyHwnd),
        reinterpret_cast<LPARAM>(&cds), SMTO_NORMAL | SMTO_ABORTIFHUNG,
        DWORD(kEverythingSendTimeoutMs), &sendResult);
    if (!sent)
        return false;
    const ULONGLONG deadline = GetTickCount64() + ULONGLONG(kEverythingReplyWaitMs);
    while (true) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (ctx.gotReply) {
            *out = ctx.data;
            return true;
        }
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline)
            break;
        const DWORD waitMs = DWORD(std::min<ULONGLONG>(deadline - now, 20));
        MsgWaitForMultipleObjectsEx(0, nullptr, waitMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    return false;
}

bool everythingSearchSync(const QString &query, int limit, QVector<FileSearchEntry> *entriesOut,
                          bool *truncatedOut)
{
    if (entriesOut)
        entriesOut->clear();
    if (truncatedOut)
        *truncatedOut = false;
    HWND everythingHwnd = FindWindowW(L"EVERYTHING_TASKBAR_NOTIFICATION", nullptr);
    if (!everythingHwnd)
        return false;
    static std::once_flag classOnce;
    std::call_once(classOnce, []() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &awayEverythingReplyProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"TenderAwayEverythingReply";
        RegisterClassExW(&wc);
    });
    HWND replyHwnd = CreateWindowExW(0, L"TenderAwayEverythingReply", L"", WS_POPUP, 0, 0, 0, 0,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!replyHwnd)
        return false;
    ChangeWindowMessageFilterEx(replyHwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    AwayEverythingCtx ctx;
    SetWindowLongPtrW(replyHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&ctx));

    bool any = false;
    QVector<FileSearchEntry> merged;
    QByteArray prefixData;
    if (everythingQueryOnce(everythingHwnd, replyHwnd, ctx, query + QLatin1Char('*'), 32,
                           0x57480001u, &prefixData)) {
        merged = EverythingSearch::parseList2(prefixData);
        any = true;
    }
    QByteArray generalData;
    if (everythingQueryOnce(everythingHwnd, replyHwnd, ctx, query, qBound(1, limit, 100),
                            0x57480002u, &generalData)) {
        const QVector<FileSearchEntry> general = EverythingSearch::parseList2(generalData);
        QSet<QString> seen;
        seen.reserve(merged.size() + general.size());
        for (const FileSearchEntry &entry : merged)
            seen.insert(entry.fullPath.toLower());
        for (const FileSearchEntry &entry : general) {
            const QString key = entry.fullPath.toLower();
            if (!seen.contains(key)) {
                seen.insert(key);
                merged.push_back(entry);
            }
        }
        any = true;
    }
    SetWindowLongPtrW(replyHwnd, GWLP_USERDATA, 0);
    DestroyWindow(replyHwnd);
    if (!any)
        return false;
    const QVector<FileSearchEntry> ranked = EverythingSearch::rankResults(merged, query, limit);
    if (truncatedOut)
        *truncatedOut = merged.size() > ranked.size() || merged.size() >= limit;
    if (entriesOut)
        *entriesOut = ranked;
    return true;
}

bool matchesTokens(const QString &lowerText, const QStringList &tokens)
{
    for (const QString &token : tokens) {
        if (!lowerText.contains(token))
            return false;
    }
    return true;
}

void fallbackSearch(const QString &query, int limit, const AwayToolContext &ctx,
                    QVector<FileSearchEntry> *hits, bool *truncated)
{
    hits->clear();
    *truncated = false;
    QStringList roots = ctx.searchRoots;
    if (roots.isEmpty()) {
        roots.push_back(homeDir());
        const DWORD mask = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if (!(mask & (1u << i)))
                continue;
            const QString root = QStringLiteral("%1:\\").arg(QChar(QLatin1Char('A' + i)));
            const UINT type = GetDriveTypeW(toFsPath(root).c_str());
            if (type != DRIVE_FIXED)
                continue;
            bool dup = false;
            for (const QString &existing : roots) {
                if (existing.compare(root, Qt::CaseInsensitive) == 0)
                    dup = true;
            }
            if (!dup)
                roots.push_back(root);
        }
    }
    const QStringList tokens =
        query.toLower().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (tokens.isEmpty())
        return;

    struct Node {
        QString path;
        int depth = 0;
    };
    std::vector<Node> queue;
    for (const QString &root : roots) {
        const QString resolved = AwayTools::resolvePath(root);
        if (!resolved.isEmpty())
            queue.push_back({resolved, 0});
    }

    QElapsedTimer timer;
    timer.start();
    int visited = 0;
    bool stop = false;
    size_t index = 0;
    while (!stop && index < queue.size()) {
        if (timer.elapsed() > ctx.searchTimeBudgetMs) {
            *truncated = true;
            break;
        }
        const Node node = queue[index++];
        if (node.depth >= ctx.searchMaxDepth)
            continue;
        QVector<ChildEntry> children;
        DWORD listErr = 0;
        if (!listChildrenRaw(node.path, &children, &listErr))
            continue;
        for (const ChildEntry &child : children) {
            ++visited;
            if (visited > ctx.searchMaxVisited) {
                *truncated = true;
                stop = true;
                break;
            }
            if ((visited & 0x7F) == 0 && timer.elapsed() > ctx.searchTimeBudgetMs) {
                *truncated = true;
                stop = true;
                break;
            }
            const QString childPath = joinPath(node.path, child.name);
            const bool isDir = (child.attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (matchesTokens(childPath.toLower(), tokens)) {
                if (hits->size() < limit) {
                    FileSearchEntry entry;
                    entry.name = child.name;
                    entry.parent = node.path;
                    entry.fullPath = childPath;
                    entry.isDir = isDir;
                    hits->push_back(entry);
                } else {
                    *truncated = true;
                    stop = true;
                    break;
                }
            }
            if (isDir && !(child.attrs & FILE_ATTRIBUTE_REPARSE_POINT)
                && node.depth + 1 < ctx.searchMaxDepth) {
                queue.push_back({childPath, node.depth + 1});
            }
        }
    }
}

bool recyclePath(const QString &path, QString *code, QString *message)
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = (comHr == S_OK);
    if (FAILED(comHr) && comHr != RPC_E_CHANGED_MODE) {
        if (code)
            *code = QStringLiteral("io_error");
        if (message)
            *message = QStringLiteral("无法初始化 COM 以执行回收站操作");
        return false;
    }
    IFileOperation *op = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&op));
    if (FAILED(hr) || !op) {
        if (needUninit)
            CoUninitialize();
        if (code)
            *code = QStringLiteral("io_error");
        if (message)
            *message = QStringLiteral("无法创建 IFileOperation");
        return false;
    }
    op->SetOperationFlags(FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOF_SILENT | FOF_NOERRORUI
                          | FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR);
    QString shellPath = QDir::toNativeSeparators(stripTrailingSep(path));
    if (shellPath.startsWith(QStringLiteral("\\\\?\\")))
        shellPath = shellPath.mid(4);
    const std::wstring w = shellPath.toStdWString();
    IShellItem *item = nullptr;
    hr = SHCreateItemFromParsingName(w.c_str(), nullptr, IID_PPV_ARGS(&item));
    if (SUCCEEDED(hr) && item) {
        hr = op->DeleteItem(item, nullptr);
        item->Release();
    }
    BOOL aborted = FALSE;
    if (SUCCEEDED(hr))
        hr = op->PerformOperations();
    op->GetAnyOperationsAborted(&aborted);
    op->Release();
    if (needUninit)
        CoUninitialize();

    if (FAILED(hr) || aborted) {
        DWORD e = 0;
        if (HRESULT_FACILITY(hr) == FACILITY_WIN32)
            e = DWORD(HRESULT_CODE(hr));
        else if (hr == E_ACCESSDENIED)
            e = ERROR_ACCESS_DENIED;
        if (e == 0 && attrsOf(path) != INVALID_FILE_ATTRIBUTES)
            e = ERROR_SHARING_VIOLATION;
        if (code)
            *code = e != 0 ? codeForWin32(e) : QStringLiteral("io_error");
        if (message)
            *message = e != 0 ? win32Message(e) : QStringLiteral("移入回收站失败");
        return false;
    }
    if (attrsOf(path) != INVALID_FILE_ATTRIBUTES) {
        if (code)
            *code = QStringLiteral("busy");
        if (message)
            *message = QStringLiteral("移入回收站后路径仍存在（可能被占用）");
        return false;
    }
    return true;
}

// ---- Tool result wrapper ------------------------------------------------

struct ToolOutcome {
    QJsonObject json;
    QString path;
    qint64 bytes = 0;
    QString backupPath;
};

QString effectiveConfigDir(const AwayToolContext &ctx)
{
    return ctx.configDir.trimmed().isEmpty() ? Settings::configDir() : ctx.configDir;
}

void appendAudit(const AwayToolContext &ctx, const QString &op, const QString &path, bool ok,
                 qint64 bytes, const QString &error)
{
    AwayStore store(effectiveConfigDir(ctx));
    QString ignored;
    store.appendAudit(ctx.peer, ctx.exchangeId, op, path, ok, bytes, error, &ignored);
}

bool ensureBackup(const QString &path, const QString &op, const AwayToolContext &ctx,
                  QString *backupPathOut, QString *code, QString *message)
{
    if (backupPathOut)
        backupPathOut->clear();
    if (!ctx.backupBeforeWrite)
        return true;
    AwayBackup backup(effectiveConfigDir(ctx));
    AwayBackupItem item;
    QString err;
    if (!backup.backup(path, op, ctx.exchangeId, &item, &err)) {
        if (code)
            *code = QStringLiteral("backup_failed");
        if (message)
            *message = err.isEmpty() ? QStringLiteral("写前备份失败，操作已中止") : err;
        return false;
    }
    if (backupPathOut)
        *backupPathOut = item.backupPath;
    QStringList removed;
    if (backup.cleanup(QDateTime::currentMSecsSinceEpoch(), 7, 2ULL * 1024 * 1024 * 1024,
                       &removed)
        > 0) {
        appendAudit(ctx, QStringLiteral("backup_cleanup"), backup.rootDir(), true, 0, QString());
    }
    return true;
}

QString resolveOrError(const QJsonObject &args, const QString &key, QString *code,
                       QString *message)
{
    const QJsonValue value = args.value(key);
    if (!value.isString()) {
        if (code)
            *code = QStringLiteral("invalid_argument");
        if (message)
            *message = QStringLiteral("缺少参数 %1").arg(key);
        return QString();
    }
    QString err;
    const QString resolved = AwayTools::resolvePath(value.toString(), &err);
    if (resolved.isEmpty()) {
        if (code)
            *code = QStringLiteral("invalid_path");
        if (message)
            *message = err.isEmpty() ? QStringLiteral("非法路径") : err;
        return QString();
    }
    return resolved;
}

ToolOutcome errorOutcome(const QString &code, const QString &message)
{
    ToolOutcome out;
    out.json = makeError(code, message);
    return out;
}

// ---- Tool implementations ----------------------------------------------

ToolOutcome toolSearchFiles(const QJsonObject &args, const AwayToolContext &ctx)
{
    const QString query = args.value(QStringLiteral("query")).toString().trimmed();
    if (query.isEmpty())
        return errorOutcome(QStringLiteral("invalid_argument"), QStringLiteral("query 不能为空"));
    int limit = 50;
    if (args.contains(QStringLiteral("limit")))
        limit = int(args.value(QStringLiteral("limit")).toDouble(50));
    limit = qBound(1, limit, kMaxSearchLimit);

    QVector<FileSearchEntry> hits;
    QString source;
    bool truncated = false;
    if (!ctx.forceSearchFallback && everythingSearchSync(query, limit, &hits, &truncated)) {
        source = QStringLiteral("everything");
    } else {
        source = QStringLiteral("fallback");
        fallbackSearch(query, limit, ctx, &hits, &truncated);
    }
    if (hits.size() > limit) {
        hits.resize(limit);
        truncated = true;
    }
    QJsonArray results;
    for (const FileSearchEntry &entry : hits) {
        QJsonObject item;
        item.insert(QStringLiteral("name"), entry.name);
        item.insert(QStringLiteral("parent"), entry.parent);
        item.insert(QStringLiteral("fullPath"), entry.fullPath);
        item.insert(QStringLiteral("isDir"), entry.isDir);
        results.append(item);
    }
    ToolOutcome out;
    out.path = query;
    out.json = makeOk();
    out.json.insert(QStringLiteral("query"), query);
    out.json.insert(QStringLiteral("source"), source);
    out.json.insert(QStringLiteral("count"), results.size());
    out.json.insert(QStringLiteral("truncated"), truncated);
    out.json.insert(QStringLiteral("results"), results);
    return out;
}

ToolOutcome toolListDirectory(const QJsonObject &args, const AwayToolContext &ctx)
{
    Q_UNUSED(ctx);
    QString code;
    QString message;
    const QString path = resolveOrError(args, QStringLiteral("path"), &code, &message);
    if (path.isEmpty())
        return errorOutcome(code, message);
    const DWORD attrs = attrsOf(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        ToolOutcome out;
        out.path = path;
        out.json = winErrorResult(GetLastError(), path);
        return out;
    }
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
        return errorOutcome(QStringLiteral("not_a_directory"),
                            QStringLiteral("不是目录：%1").arg(path));

    bool truncated = false;
    QVector<ChildEntry> children;
    DWORD listErr = 0;
    if (!listChildrenRaw(path, &children, &listErr, kListLimit, &truncated)) {
        ToolOutcome out;
        out.path = path;
        out.json = winErrorResult(listErr, path);
        return out;
    }
    std::sort(children.begin(), children.end(), [](const ChildEntry &a, const ChildEntry &b) {
        const int cmp = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        if (cmp != 0)
            return cmp < 0;
        return a.name < b.name;
    });
    QJsonArray entries;
    for (const ChildEntry &child : children) {
        QJsonObject item;
        item.insert(QStringLiteral("name"), child.name);
        item.insert(QStringLiteral("type"), typeWord(child.attrs));
        item.insert(QStringLiteral("size"), double(child.size));
        item.insert(QStringLiteral("mtime"), fileTimeToIso(child.mtime));
        entries.append(item);
    }
    ToolOutcome out;
    out.path = path;
    out.json = makeOk();
    out.json.insert(QStringLiteral("path"), path);
    out.json.insert(QStringLiteral("count"), entries.size());
    out.json.insert(QStringLiteral("truncated"), truncated);
    out.json.insert(QStringLiteral("entries"), entries);
    return out;
}

ToolOutcome toolStatPath(const QJsonObject &args, const AwayToolContext &ctx)
{
    Q_UNUSED(ctx);
    QString code;
    QString message;
    const QString path = resolveOrError(args, QStringLiteral("path"), &code, &message);
    if (path.isEmpty())
        return errorOutcome(code, message);
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(toFsPath(path).c_str(), GetFileExInfoStandard, &fad)) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND
            || err == ERROR_INVALID_NAME) {
            ToolOutcome out;
            out.path = path;
            out.json = makeOk();
            out.json.insert(QStringLiteral("exists"), false);
            out.json.insert(QStringLiteral("path"), path);
            return out;
        }
        ToolOutcome out;
        out.path = path;
        out.json = winErrorResult(err, path);
        return out;
    }
    const DWORD attrs = fad.dwFileAttributes;
    const bool isDir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const quint64 size =
        isDir ? 0 : ((quint64(fad.nFileSizeHigh) << 32) | quint64(fad.nFileSizeLow));
    ToolOutcome out;
    out.path = path;
    out.json = makeOk();
    out.json.insert(QStringLiteral("exists"), true);
    out.json.insert(QStringLiteral("path"), path);
    out.json.insert(QStringLiteral("type"), entryTypeFromAttrs(attrs));
    out.json.insert(QStringLiteral("size"), double(size));
    out.json.insert(QStringLiteral("mtime"), fileTimeToIso(fad.ftLastWriteTime));
    out.json.insert(QStringLiteral("readonly"), (attrs & FILE_ATTRIBUTE_READONLY) != 0);
    out.json.insert(QStringLiteral("hidden"), (attrs & FILE_ATTRIBUTE_HIDDEN) != 0);
    out.json.insert(QStringLiteral("system"), (attrs & FILE_ATTRIBUTE_SYSTEM) != 0);
    out.json.insert(QStringLiteral("archive"), (attrs & FILE_ATTRIBUTE_ARCHIVE) != 0);
    out.json.insert(QStringLiteral("reparsePoint"), (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
    out.json.insert(QStringLiteral("isDir"), isDir);
    return out;
}

/// Extract plain text from a .docx (OOXML zip -> word/document.xml).
/// Mirrors Fungi's docx reader: namespace-agnostic XML walk, one line per
/// non-empty paragraph, tab/line-break elements preserved, deleted text and
/// field instructions skipped (only w:t carries visible text).
bool extractDocxText(const QString &path, QString *textOut, QString *error)
{
    QZipReader zip(path);
    if (!zip.isReadable() || zip.status() != QZipReader::NoError) {
        if (error)
            *error = QStringLiteral("无法读取 .docx（不是有效的 Word 文档包）");
        return false;
    }
    bool hasDocument = false;
    const QList<QZipReader::FileInfo> entries = zip.fileInfoList();
    for (const QZipReader::FileInfo &info : entries) {
        if (info.filePath == QLatin1String("word/document.xml")) {
            hasDocument = true;
            break;
        }
    }
    if (!hasDocument) {
        if (error)
            *error = QStringLiteral("不是标准的 .docx：缺少 word/document.xml");
        return false;
    }
    const QByteArray xml = zip.fileData(QStringLiteral("word/document.xml"));
    if (xml.isEmpty()) {
        textOut->clear();
        return true;
    }
    QXmlStreamReader reader(xml);
    reader.setNamespaceProcessing(true);
    QString out;
    QString paragraph;
    bool inText = false;
    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const auto name = reader.name();
            if (name == QLatin1String("tab"))
                paragraph += QLatin1Char('\t');
            else if (name == QLatin1String("br") || name == QLatin1String("cr"))
                paragraph += QLatin1Char('\n');
            else if (name == QLatin1String("t"))
                inText = true;
        } else if (token == QXmlStreamReader::EndElement) {
            const auto name = reader.name();
            if (name == QLatin1String("t")) {
                inText = false;
            } else if (name == QLatin1String("p")) {
                if (!paragraph.trimmed().isEmpty()) {
                    if (!out.isEmpty())
                        out += QLatin1Char('\n');
                    out += paragraph;
                }
                paragraph.clear();
            }
        } else if (token == QXmlStreamReader::Characters && inText) {
            paragraph += reader.text();
        }
    }
    if (reader.hasError()) {
        if (error)
            *error = QStringLiteral("解析 word/document.xml 失败：%1").arg(reader.errorString());
        return false;
    }
    *textOut = out;
    return true;
}

ToolOutcome toolReadFile(const QJsonObject &args, const AwayToolContext &ctx)
{
    Q_UNUSED(ctx);
    QString code;
    QString message;
    const QString path = resolveOrError(args, QStringLiteral("path"), &code, &message);
    if (path.isEmpty())
        return errorOutcome(code, message);
    if (args.contains(QStringLiteral("offset"))) {
        const double raw = args.value(QStringLiteral("offset")).toDouble(0);
        if (!std::isfinite(raw) || raw < 0)
            return errorOutcome(QStringLiteral("invalid_argument"),
                                QStringLiteral("offset 必须是非负整数"));
    }
    qint64 offset = args.contains(QStringLiteral("offset"))
                        ? qint64(args.value(QStringLiteral("offset")).toDouble(0))
                        : 0;
    qint64 maxBytes = kMaxReadBytes;
    if (args.contains(QStringLiteral("maxBytes"))) {
        const double raw = args.value(QStringLiteral("maxBytes")).toDouble(kMaxReadBytes);
        if (!std::isfinite(raw) || raw < 0)
            return errorOutcome(QStringLiteral("invalid_argument"),
                                QStringLiteral("maxBytes 必须是非负整数"));
        maxBytes = raw > 0 ? qint64(raw) : kMaxReadBytes;
    }
    maxBytes = qBound<qint64>(1, maxBytes, kMaxReadBytes);

    const DWORD attrs = attrsOf(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        ToolOutcome out;
        out.path = path;
        out.json = winErrorResult(GetLastError(), path);
        return out;
    }
    if (attrs & FILE_ATTRIBUTE_DIRECTORY)
        return errorOutcome(QStringLiteral("is_directory"),
                            QStringLiteral("是目录，不能当文件读取：%1").arg(path));

    if (path.endsWith(QStringLiteral(".docx"), Qt::CaseInsensitive)) {
        QString docxText;
        QString docxError;
        if (!extractDocxText(path, &docxText, &docxError))
            return errorOutcome(QStringLiteral("invalid_docx"), docxError);
        const QByteArray utf8 = docxText.toUtf8();
        const qint64 total = utf8.size();
        if (offset > total)
            offset = total;
        const qint64 got = qBound<qint64>(0, maxBytes, total - offset);
        const bool eof = offset + got >= total;
        ToolOutcome out;
        out.path = path;
        out.bytes = got;
        out.json = makeOk();
        out.json.insert(QStringLiteral("format"), QStringLiteral("docx"));
        out.json.insert(QStringLiteral("path"), path);
        out.json.insert(QStringLiteral("size"), double(total));
        out.json.insert(QStringLiteral("sourceSize"), double(fileSizeOf(path)));
        out.json.insert(QStringLiteral("offset"), double(offset));
        out.json.insert(QStringLiteral("bytesRead"), double(got));
        out.json.insert(QStringLiteral("truncated"), !eof);
        out.json.insert(QStringLiteral("eof"), eof);
        out.json.insert(QStringLiteral("encoding"), QStringLiteral("utf8"));
        out.json.insert(QStringLiteral("text"), QString::fromUtf8(utf8.mid(int(offset), int(got))));
        return out;
    }

    const quint64 size = fileSizeOf(path);
    if (quint64(offset) > size)
        offset = qint64(size);
    const qint64 want = qMin<qint64>(maxBytes, qint64(size) - offset);

    HANDLE h = CreateFileW(toFsPath(path).c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        ToolOutcome out;
        out.path = path;
        out.json = winErrorResult(GetLastError(), path);
        return out;
    }
    if (offset > 0) {
        LARGE_INTEGER li{};
        li.QuadPart = offset;
        if (!SetFilePointerEx(h, li, nullptr, FILE_BEGIN)) {
            const DWORD err = GetLastError();
            CloseHandle(h);
            ToolOutcome out;
            out.path = path;
            out.json = winErrorResult(err, path);
            return out;
        }
    }
    QByteArray data;
    data.resize(int(want));
    qint64 got = 0;
    DWORD readErr = 0;
    while (got < want) {
        DWORD n = 0;
        if (!ReadFile(h, data.data() + got, DWORD(qMin<qint64>(want - got, 1024 * 1024)), &n,
                      nullptr)) {
            readErr = GetLastError();
            break;
        }
        if (n == 0)
            break;
        got += n;
    }
    CloseHandle(h);
    if (readErr != 0) {
        ToolOutcome out;
        out.path = path;
        out.json = winErrorResult(readErr, path);
        return out;
    }
    data.resize(int(got));
    const bool binary = looksBinary(data);
    const bool eof = quint64(offset) + quint64(got) >= size;

    ToolOutcome out;
    out.path = path;
    out.bytes = got;
    out.json = makeOk();
    out.json.insert(QStringLiteral("path"), path);
    out.json.insert(QStringLiteral("size"), double(size));
    out.json.insert(QStringLiteral("offset"), double(offset));
    out.json.insert(QStringLiteral("bytesRead"), double(got));
    out.json.insert(QStringLiteral("truncated"), !eof);
    out.json.insert(QStringLiteral("eof"), eof);
    out.json.insert(QStringLiteral("encoding"),
                    binary ? QStringLiteral("base64") : QStringLiteral("utf8"));
    if (binary)
        out.json.insert(QStringLiteral("base64"), QString::fromLatin1(data.toBase64()));
    else
        out.json.insert(QStringLiteral("text"), QString::fromUtf8(data));
    return out;
}

ToolOutcome toolWriteFile(const QJsonObject &args, const AwayToolContext &ctx)
{
    QString code;
    QString message;
    const QString path = resolveOrError(args, QStringLiteral("path"), &code, &message);
    if (path.isEmpty())
        return errorOutcome(code, message);

    QString encoding = args.value(QStringLiteral("encoding")).toString().trimmed().toLower();
    if (encoding.isEmpty())
        encoding = QStringLiteral("utf8");
    if (encoding != QLatin1String("utf8") && encoding != QLatin1String("base64"))
        return errorOutcome(QStringLiteral("invalid_argument"),
                            QStringLiteral("encoding 只能是 utf8 或 base64"));
    const QString content = args.value(QStringLiteral("content")).toString();
    QByteArray bytes;
    if (encoding == QLatin1String("base64")) {
        const auto decoded = QByteArray::fromBase64Encoding(
            content.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (decoded.decodingStatus != QByteArray::Base64DecodingStatus::Ok)
            return errorOutcome(QStringLiteral("invalid_argument"),
                                QStringLiteral("content 不是合法 base64"));
        bytes = decoded.decoded;
    } else {
        bytes = content.toUtf8();
    }

    QString mode = args.value(QStringLiteral("mode")).toString().trimmed().toLower();
    if (mode.isEmpty())
        mode = QStringLiteral("create");
    if (mode != QLatin1String("create") && mode != QLatin1String("overwrite")
        && mode != QLatin1String("append"))
        return errorOutcome(QStringLiteral("invalid_argument"),
                            QStringLiteral("mode 只能是 create / overwrite / append"));
    const bool createParents = args.value(QStringLiteral("createParents")).toBool(false);

    const QString parent = parentPathOf(path);
    DWORD parentAttrs = parent.isEmpty() ? INVALID_FILE_ATTRIBUTES : attrsOf(parent);
    if (parentAttrs == INVALID_FILE_ATTRIBUTES || !(parentAttrs & FILE_ATTRIBUTE_DIRECTORY)) {
        if (!createParents || parent.isEmpty())
            return errorOutcome(QStringLiteral("parent_missing"),
                                QStringLiteral("父目录不存在：%1").arg(parent));
        DWORD mkErr = 0;
        if (!createDirRecursive(parent, &mkErr)) {
            ToolOutcome out;
            out.path = path;
            out.json = winErrorResult(mkErr, parent);
            return out;
        }
    }

    const DWORD targetAttrs = attrsOf(path);
    const bool targetExists = targetAttrs != INVALID_FILE_ATTRIBUTES;
    if (targetExists && (targetAttrs & FILE_ATTRIBUTE_DIRECTORY))
        return errorOutcome(QStringLiteral("is_directory"),
                            QStringLiteral("目标是目录，不能当文件写入：%1").arg(path));

    ToolOutcome out;
    out.path = path;
    if (mode == QLatin1String("create")) {
        if (targetExists)
            return errorOutcome(QStringLiteral("exists"),
                                QStringLiteral("目标已存在：%1").arg(path));
        DWORD err = 0;
        if (!writeAtomic(path, bytes, false, &err)) {
            out.json = (err == ERROR_ALREADY_EXISTS || err == ERROR_FILE_EXISTS)
                           ? makeError(QStringLiteral("exists"),
                                       QStringLiteral("目标已存在：%1").arg(path))
                           : winErrorResult(err, path);
            return out;
        }
    } else if (mode == QLatin1String("overwrite")) {
        if (targetExists) {
            if (!ensureBackup(path, QStringLiteral("write_file:overwrite"), ctx, &out.backupPath,
                              &code, &message))
                return errorOutcome(code, message);
        }
        DWORD err = 0;
        if (!writeAtomic(path, bytes, targetExists, &err)) {
            out.json = winErrorResult(err, path);
            return out;
        }
    } else { // append
        if (targetExists) {
            if (!ensureBackup(path, QStringLiteral("write_file:append"), ctx, &out.backupPath,
                              &code, &message))
                return errorOutcome(code, message);
            HANDLE h = CreateFileW(toFsPath(path).c_str(), FILE_APPEND_DATA,
                                   FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                out.json = winErrorResult(GetLastError(), path);
                return out;
            }
            DWORD err = 0;
            const bool wrote = writeAllHandle(h, bytes, &err);
            CloseHandle(h);
            if (!wrote) {
                out.json = winErrorResult(err, path);
                return out;
            }
        } else {
            DWORD err = 0;
            if (!writeAtomic(path, bytes, false, &err)) {
                out.json = (err == ERROR_ALREADY_EXISTS || err == ERROR_FILE_EXISTS)
                               ? makeError(QStringLiteral("exists"),
                                           QStringLiteral("目标已存在：%1").arg(path))
                               : winErrorResult(err, path);
                return out;
            }
        }
    }

    const quint64 finalSize = fileSizeOf(path);
    out.bytes = bytes.size();
    out.json = makeOk();
    out.json.insert(QStringLiteral("path"), path);
    out.json.insert(QStringLiteral("mode"), mode);
    out.json.insert(QStringLiteral("encoding"), encoding);
    out.json.insert(QStringLiteral("bytesWritten"), double(bytes.size()));
    out.json.insert(QStringLiteral("size"), double(finalSize));
    if (!out.backupPath.isEmpty())
        out.json.insert(QStringLiteral("backupPath"), out.backupPath);
    return out;
}

ToolOutcome toolCreateDirectory(const QJsonObject &args, const AwayToolContext &ctx)
{
    Q_UNUSED(ctx);
    QString code;
    QString message;
    const QString path = resolveOrError(args, QStringLiteral("path"), &code, &message);
    if (path.isEmpty())
        return errorOutcome(code, message);
    const DWORD attrs = attrsOf(path);
    const bool existed = attrs != INVALID_FILE_ATTRIBUTES;
    if (existed && !(attrs & FILE_ATTRIBUTE_DIRECTORY))
        return errorOutcome(QStringLiteral("exists"),
                            QStringLiteral("同名路径已存在且不是目录：%1").arg(path));
    if (!existed) {
        DWORD err = 0;
        if (!createDirRecursive(path, &err)) {
            ToolOutcome out;
            out.path = path;
            if (err == ERROR_ALREADY_EXISTS || err == ERROR_FILE_EXISTS)
                out.json = makeError(QStringLiteral("exists"),
                                     QStringLiteral("目标已存在：%1").arg(path));
            else
                out.json = winErrorResult(err, path);
            return out;
        }
    }
    ToolOutcome out;
    out.path = path;
    out.json = makeOk();
    out.json.insert(QStringLiteral("path"), path);
    out.json.insert(QStringLiteral("created"), !existed);
    return out;
}

ToolOutcome toolMovePath(const QJsonObject &args, const AwayToolContext &ctx)
{
    QString code;
    QString message;
    const QString src = resolveOrError(args, QStringLiteral("src"), &code, &message);
    if (src.isEmpty())
        return errorOutcome(code, message);
    const QString dst = resolveOrError(args, QStringLiteral("dst"), &code, &message);
    if (dst.isEmpty())
        return errorOutcome(code, message);
    const bool overwrite = args.value(QStringLiteral("overwrite")).toBool(false);

    const DWORD srcAttrs = attrsOf(src);
    if (srcAttrs == INVALID_FILE_ATTRIBUTES) {
        ToolOutcome out;
        out.path = src + QStringLiteral(" -> ") + dst;
        out.json = winErrorResult(GetLastError(), src);
        return out;
    }
    ToolOutcome out;
    out.path = src + QStringLiteral(" -> ") + dst;
    if (src.compare(dst, Qt::CaseInsensitive) == 0) {
        out.json = makeOk();
        out.json.insert(QStringLiteral("src"), src);
        out.json.insert(QStringLiteral("dst"), dst);
        out.json.insert(QStringLiteral("size"), double(treeSizeOf(src)));
        out.json.insert(QStringLiteral("noop"), true);
        return out;
    }
    const QString parent = parentPathOf(dst);
    const DWORD parentAttrs = parent.isEmpty() ? INVALID_FILE_ATTRIBUTES : attrsOf(parent);
    if (parentAttrs == INVALID_FILE_ATTRIBUTES || !(parentAttrs & FILE_ATTRIBUTE_DIRECTORY))
        return errorOutcome(QStringLiteral("parent_missing"),
                            QStringLiteral("目标父目录不存在：%1").arg(parent));

    const DWORD dstAttrs = attrsOf(dst);
    const bool dstExists = dstAttrs != INVALID_FILE_ATTRIBUTES;
    if (dstExists && !overwrite)
        return errorOutcome(QStringLiteral("exists"),
                            QStringLiteral("目标已存在：%1").arg(dst));
    const bool dstIsDir = dstExists && (dstAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (dstExists && overwrite) {
        if (!ensureBackup(dst, QStringLiteral("move_path:overwrite"), ctx, &out.backupPath, &code,
                          &message))
            return errorOutcome(code, message);
        if (dstIsDir) {
            DWORD rmErr = 0;
            if (!removeTreeRaw(dst, &rmErr)) {
                out.json = winErrorResult(rmErr, dst);
                return out;
            }
        }
    }
    const quint64 size = treeSizeOf(src);
    DWORD flags = MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH;
    if (dstExists && overwrite && !dstIsDir)
        flags |= MOVEFILE_REPLACE_EXISTING;
    if (!MoveFileExW(toFsPath(src).c_str(), toFsPath(dst).c_str(), flags)) {
        const DWORD err = GetLastError();
        if (err == ERROR_ALREADY_EXISTS || err == ERROR_FILE_EXISTS)
            out.json = makeError(QStringLiteral("exists"),
                                 QStringLiteral("目标已存在：%1").arg(dst));
        else
            out.json = winErrorResult(err, dst);
        return out;
    }
    out.bytes = qint64(qMin<quint64>(size, quint64(std::numeric_limits<qint64>::max())));
    out.json = makeOk();
    out.json.insert(QStringLiteral("src"), src);
    out.json.insert(QStringLiteral("dst"), dst);
    out.json.insert(QStringLiteral("size"), double(size));
    if (!out.backupPath.isEmpty())
        out.json.insert(QStringLiteral("backupPath"), out.backupPath);
    return out;
}

ToolOutcome toolCopyPath(const QJsonObject &args, const AwayToolContext &ctx)
{
    QString code;
    QString message;
    const QString src = resolveOrError(args, QStringLiteral("src"), &code, &message);
    if (src.isEmpty())
        return errorOutcome(code, message);
    const QString dst = resolveOrError(args, QStringLiteral("dst"), &code, &message);
    if (dst.isEmpty())
        return errorOutcome(code, message);
    const bool overwrite = args.value(QStringLiteral("overwrite")).toBool(false);

    const DWORD srcAttrs = attrsOf(src);
    if (srcAttrs == INVALID_FILE_ATTRIBUTES) {
        ToolOutcome out;
        out.path = src + QStringLiteral(" -> ") + dst;
        out.json = winErrorResult(GetLastError(), src);
        return out;
    }
    ToolOutcome out;
    out.path = src + QStringLiteral(" -> ") + dst;
    if (src.compare(dst, Qt::CaseInsensitive) == 0)
        return errorOutcome(QStringLiteral("invalid_argument"),
                            QStringLiteral("源与目标相同：%1").arg(src));
    if ((srcAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        const QString srcPrefix = stripTrailingSep(src).toLower() + QLatin1Char('\\');
        if (stripTrailingSep(dst).toLower().startsWith(srcPrefix))
            return errorOutcome(QStringLiteral("invalid_argument"),
                                QStringLiteral("不能把目录复制到自身内部"));
    }
    const QString parent = parentPathOf(dst);
    const DWORD parentAttrs = parent.isEmpty() ? INVALID_FILE_ATTRIBUTES : attrsOf(parent);
    if (parentAttrs == INVALID_FILE_ATTRIBUTES || !(parentAttrs & FILE_ATTRIBUTE_DIRECTORY))
        return errorOutcome(QStringLiteral("parent_missing"),
                            QStringLiteral("目标父目录不存在：%1").arg(parent));

    const DWORD dstAttrs = attrsOf(dst);
    const bool dstExists = dstAttrs != INVALID_FILE_ATTRIBUTES;
    if (dstExists && !overwrite)
        return errorOutcome(QStringLiteral("exists"),
                            QStringLiteral("目标已存在：%1").arg(dst));
    if (dstExists && overwrite) {
        if (!ensureBackup(dst, QStringLiteral("copy_path:overwrite"), ctx, &out.backupPath, &code,
                          &message))
            return errorOutcome(code, message);
        if (dstAttrs & FILE_ATTRIBUTE_DIRECTORY) {
            DWORD rmErr = 0;
            if (!removeTreeRaw(dst, &rmErr)) {
                out.json = winErrorResult(rmErr, dst);
                return out;
            }
        }
    }
    int files = 0;
    quint64 bytes = 0;
    DWORD err = 0;
    if (!copyTreeRaw(src, dst, &files, &bytes, &err)) {
        out.json = winErrorResult(err, dst);
        return out;
    }
    out.bytes = qint64(qMin<quint64>(bytes, quint64(std::numeric_limits<qint64>::max())));
    out.json = makeOk();
    out.json.insert(QStringLiteral("src"), src);
    out.json.insert(QStringLiteral("dst"), dst);
    out.json.insert(QStringLiteral("size"), double(bytes));
    out.json.insert(QStringLiteral("files"), files);
    if (!out.backupPath.isEmpty())
        out.json.insert(QStringLiteral("backupPath"), out.backupPath);
    return out;
}

ToolOutcome toolRenamePath(const QJsonObject &args, const AwayToolContext &ctx)
{
    Q_UNUSED(ctx);
    QString code;
    QString message;
    const QString path = resolveOrError(args, QStringLiteral("path"), &code, &message);
    if (path.isEmpty())
        return errorOutcome(code, message);
    const QString newName = args.value(QStringLiteral("newName")).toString().trimmed();
    if (newName.isEmpty())
        return errorOutcome(QStringLiteral("invalid_argument"),
                            QStringLiteral("newName 不能为空"));
    if (newName == QLatin1String(".") || newName == QLatin1String("..")
        || newName.endsWith(QLatin1Char('.')) || newName.endsWith(QLatin1Char(' '))) {
        return errorOutcome(QStringLiteral("invalid_argument"),
                            QStringLiteral("非法文件名：%1").arg(newName));
    }
    for (const QChar ch : newName) {
        if (ch.unicode() < 0x20 || QStringLiteral("/\\:*?\"<>|").contains(ch))
            return errorOutcome(QStringLiteral("invalid_argument"),
                                QStringLiteral("文件名含非法字符：%1").arg(newName));
    }
    const DWORD attrs = attrsOf(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        ToolOutcome out;
        out.path = path;
        out.json = winErrorResult(GetLastError(), path);
        return out;
    }
    ToolOutcome out;
    out.path = path;
    const QString parent = parentPathOf(path);
    const QString dst = joinPath(parent, newName);
    const QString oldName = QFileInfo(stripTrailingSep(path)).fileName();
    if (oldName == newName) {
        out.json = makeOk();
        out.json.insert(QStringLiteral("from"), path);
        out.json.insert(QStringLiteral("to"), path);
        out.json.insert(QStringLiteral("noop"), true);
        return out;
    }
    const bool caseOnly = dst.compare(path, Qt::CaseInsensitive) == 0;
    if (!caseOnly && attrsOf(dst) != INVALID_FILE_ATTRIBUTES)
        return errorOutcome(QStringLiteral("exists"),
                            QStringLiteral("目标已存在：%1").arg(dst));
    if (!MoveFileExW(toFsPath(path).c_str(), toFsPath(dst).c_str(), MOVEFILE_WRITE_THROUGH)) {
        const DWORD err = GetLastError();
        if (err == ERROR_ALREADY_EXISTS || err == ERROR_FILE_EXISTS)
            out.json = makeError(QStringLiteral("exists"),
                                 QStringLiteral("目标已存在：%1").arg(dst));
        else
            out.json = winErrorResult(err, dst);
        return out;
    }
    out.json = makeOk();
    out.json.insert(QStringLiteral("from"), path);
    out.json.insert(QStringLiteral("to"), dst);
    return out;
}

ToolOutcome toolDeletePath(const QJsonObject &args, const AwayToolContext &ctx)
{
    QString code;
    QString message;
    const QString path = resolveOrError(args, QStringLiteral("path"), &code, &message);
    if (path.isEmpty())
        return errorOutcome(code, message);
    const DWORD attrs = attrsOf(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        ToolOutcome out;
        out.path = path;
        out.json = winErrorResult(GetLastError(), path);
        return out;
    }
    const bool permanent = args.value(QStringLiteral("permanent")).toBool(false);
    ToolOutcome out;
    out.path = path;
    const quint64 size = treeSizeOf(path);
    if (permanent) {
        if (!ensureBackup(path, QStringLiteral("delete_path:permanent"), ctx, &out.backupPath,
                          &code, &message))
            return errorOutcome(code, message);
        DWORD err = 0;
        if (!removeTreeRaw(path, &err)) {
            out.json = winErrorResult(err, path);
            return out;
        }
        out.bytes = qint64(qMin<quint64>(size, quint64(std::numeric_limits<qint64>::max())));
        out.json = makeOk();
        out.json.insert(QStringLiteral("path"), path);
        out.json.insert(QStringLiteral("permanent"), true);
        out.json.insert(QStringLiteral("recycled"), false);
        if (!out.backupPath.isEmpty())
            out.json.insert(QStringLiteral("backupPath"), out.backupPath);
        return out;
    }
    QString recycleCode;
    QString recycleMessage;
    if (!recyclePath(path, &recycleCode, &recycleMessage)) {
        out.json = makeError(recycleCode, recycleMessage);
        return out;
    }
    out.json = makeOk();
    out.json.insert(QStringLiteral("path"), path);
    out.json.insert(QStringLiteral("permanent"), false);
    out.json.insert(QStringLiteral("recycled"), true);
    return out;
}

ToolOutcome toolSendFiles(const QJsonObject &args, const AwayToolContext &ctx)
{
    QStringList rawPaths;
    const QJsonValue pathsValue = args.value(QStringLiteral("paths"));
    if (pathsValue.isArray()) {
        for (const QJsonValue &value : pathsValue.toArray()) {
            if (value.isString() && !value.toString().trimmed().isEmpty())
                rawPaths.push_back(value.toString());
        }
    } else if (pathsValue.isString() && !pathsValue.toString().trimmed().isEmpty()) {
        rawPaths.push_back(pathsValue.toString());
    }
    if (rawPaths.isEmpty() && args.value(QStringLiteral("path")).isString()
        && !args.value(QStringLiteral("path")).toString().trimmed().isEmpty())
        rawPaths.push_back(args.value(QStringLiteral("path")).toString());
    if (rawPaths.isEmpty())
        return errorOutcome(QStringLiteral("invalid_argument"),
                            QStringLiteral("paths 不能为空"));

    QStringList resolved;
    quint64 totalSize = 0;
    for (const QString &raw : rawPaths) {
        QString err;
        const QString path = AwayTools::resolvePath(raw, &err);
        if (path.isEmpty())
            return errorOutcome(QStringLiteral("invalid_path"),
                                err.isEmpty() ? QStringLiteral("非法路径：%1").arg(raw) : err);
        const DWORD attrs = attrsOf(path);
        if (attrs == INVALID_FILE_ATTRIBUTES)
            return errorOutcome(QStringLiteral("not_found"),
                                QStringLiteral("文件不存在：%1").arg(path));
        if (attrs & FILE_ATTRIBUTE_DIRECTORY)
            return errorOutcome(QStringLiteral("is_directory"),
                                QStringLiteral("是目录，请先列举后逐文件发送：%1").arg(path));
        resolved.push_back(path);
        totalSize += fileSizeOf(path);
    }
    if (!ctx.session && ctx.queueSendFiles) {
        const QString queueError = ctx.queueSendFiles(resolved);
        if (!queueError.isEmpty())
            return errorOutcome(QStringLiteral("send_failed"), queueError);
        ToolOutcome out;
        out.path = resolved.join(QStringLiteral("; "));
        out.bytes = qint64(qMin<quint64>(totalSize, quint64(std::numeric_limits<qint64>::max())));
        out.json = makeOk();
        out.json.insert(QStringLiteral("queued"), true);
        out.json.insert(QStringLiteral("count"), resolved.size());
        QJsonArray files;
        for (const QString &path : resolved) {
            QJsonObject item;
            item.insert(QStringLiteral("name"), QFileInfo(path).fileName());
            item.insert(QStringLiteral("path"), path);
            item.insert(QStringLiteral("size"), double(fileSizeOf(path)));
            files.append(item);
        }
        out.json.insert(QStringLiteral("files"), files);
        return out;
    }
    if (!ctx.session)
        return errorOutcome(QStringLiteral("no_session"),
                            QStringLiteral("当前不在会话连接中，无法发送文件"));

    QVector<AwayFileTransferResult> results;
    QString error;
    const bool ok = ctx.session->sendFiles(resolved, &results, &error);
    ToolOutcome out;
    out.path = resolved.join(QStringLiteral("; "));
    if (!ok)
        return errorOutcome(QStringLiteral("send_failed"),
                            error.isEmpty() ? QStringLiteral("发送文件失败") : error);
    QJsonArray files;
    quint64 wire = 0;
    for (const AwayFileTransferResult &result : results) {
        QJsonObject item;
        item.insert(QStringLiteral("fileId"), double(result.fileId));
        item.insert(QStringLiteral("name"), result.name);
        item.insert(QStringLiteral("size"), double(result.size));
        item.insert(QStringLiteral("resumedFrom"), double(result.resumedFrom));
        item.insert(QStringLiteral("bytesOnWire"), double(result.bytesOnWire));
        item.insert(QStringLiteral("sha256"), result.sha256);
        item.insert(QStringLiteral("path"), result.path);
        item.insert(QStringLiteral("ok"), result.ok);
        if (!result.error.isEmpty())
            item.insert(QStringLiteral("error"), result.error);
        files.append(item);
        wire += result.bytesOnWire;
    }
    out.bytes = qint64(qMin<quint64>(totalSize, quint64(std::numeric_limits<qint64>::max())));
    Q_UNUSED(wire);
    out.json = makeOk();
    out.json.insert(QStringLiteral("count"), files.size());
    out.json.insert(QStringLiteral("files"), files);
    return out;
}

ToolOutcome toolAskPeer(const QJsonObject &args, const AwayToolContext &ctx)
{
    if (!ctx.askPeer)
        return errorOutcome(QStringLiteral("forbidden"),
                            QStringLiteral("ask_peer 仅请求方可用"));
    const QString text = args.value(QStringLiteral("text")).toString().trimmed();
    if (text.isEmpty())
        return errorOutcome(QStringLiteral("invalid_argument"),
                            QStringLiteral("text 不能为空"));
    const QString peer = args.value(QStringLiteral("peer")).toString().trimmed();
    ToolOutcome out;
    out.path = peer;
    out.json = ctx.askPeer(peer, text);
    if (!out.json.contains(QStringLiteral("ok")))
        out.json.insert(QStringLiteral("ok"), false);
    return out;
}

} // namespace

QString AwayTools::resolvePath(const QString &raw, QString *error)
{
    if (error)
        error->clear();
    QString s = raw.trimmed();
    if (s.isEmpty()) {
        if (error)
            *error = QStringLiteral("路径为空");
        return QString();
    }
    if (s.contains(QChar(0))) {
        if (error)
            *error = QStringLiteral("路径包含 NUL 字符");
        return QString();
    }
    if (s.startsWith(QStringLiteral("\\\\?\\")) || s.startsWith(QStringLiteral("//?/"))) {
        const QString rest = QDir::toNativeSeparators(s.mid(4));
        if (rest.isEmpty()) {
            if (error)
                *error = QStringLiteral("非法长路径");
            return QString();
        }
        return QStringLiteral("\\\\?\\") + rest;
    }
    if (s.contains(QLatin1Char('%'))) {
        const std::wstring w = s.toStdWString();
        const DWORD needed = ExpandEnvironmentStringsW(w.c_str(), nullptr, 0);
        if (needed > 0) {
            std::wstring buffer(needed, L'\0');
            const DWORD written = ExpandEnvironmentStringsW(w.c_str(), buffer.data(), needed);
            if (written > 0 && written <= needed)
                s = QString::fromWCharArray(buffer.c_str());
        }
    }
    if (s == QLatin1String("~") || s.startsWith(QStringLiteral("~/"))
        || s.startsWith(QStringLiteral("~\\"))) {
        s = homeDir() + (s.size() > 1 ? s.mid(1) : QString());
    }
    QString native = QDir::toNativeSeparators(s);
    if (!QDir::isAbsolutePath(native))
        native = QDir::toNativeSeparators(QDir(homeDir()).filePath(native));
    native = QDir::cleanPath(native);
    native = QDir::toNativeSeparators(native);
    native = stripTrailingSep(native);
    if (native.isEmpty()) {
        if (error)
            *error = QStringLiteral("非法路径");
        return QString();
    }
    return native;
}

QStringList AwayTools::toolNames()
{
    return {QStringLiteral("search_files"),    QStringLiteral("list_directory"),
            QStringLiteral("stat_path"),      QStringLiteral("read_file"),
            QStringLiteral("write_file"),     QStringLiteral("create_directory"),
            QStringLiteral("move_path"),      QStringLiteral("copy_path"),
            QStringLiteral("rename_path"),    QStringLiteral("delete_path"),
            QStringLiteral("send_files"),     QStringLiteral("ask_peer")};
}

bool AwayTools::isKnownTool(const QString &name)
{
    return toolNames().contains(name);
}

QJsonObject AwayTools::execute(const QString &name, const QJsonObject &arguments,
                               const AwayToolContext &context,
                               AwayProtocol::AwayAction *actionOut)
{
    const QString tool = name.trimmed();
    ToolOutcome out;
    if (tool == QLatin1String("search_files"))
        out = toolSearchFiles(arguments, context);
    else if (tool == QLatin1String("list_directory"))
        out = toolListDirectory(arguments, context);
    else if (tool == QLatin1String("stat_path"))
        out = toolStatPath(arguments, context);
    else if (tool == QLatin1String("read_file"))
        out = toolReadFile(arguments, context);
    else if (tool == QLatin1String("write_file"))
        out = toolWriteFile(arguments, context);
    else if (tool == QLatin1String("create_directory"))
        out = toolCreateDirectory(arguments, context);
    else if (tool == QLatin1String("move_path"))
        out = toolMovePath(arguments, context);
    else if (tool == QLatin1String("copy_path"))
        out = toolCopyPath(arguments, context);
    else if (tool == QLatin1String("rename_path"))
        out = toolRenamePath(arguments, context);
    else if (tool == QLatin1String("delete_path"))
        out = toolDeletePath(arguments, context);
    else if (tool == QLatin1String("send_files"))
        out = toolSendFiles(arguments, context);
    else if (tool == QLatin1String("ask_peer"))
        out = toolAskPeer(arguments, context);
    else
        out = errorOutcome(QStringLiteral("unknown_tool"),
                           QStringLiteral("未知工具：%1").arg(tool));

    // Deep-copy via JSON round-trip is unnecessary: `out` already owns `json`.
    const bool ok = out.json.value(QStringLiteral("ok")).toBool(false);
    QString errorText;
    if (!ok) {
        errorText = out.json.value(QStringLiteral("message")).toString();
        if (errorText.isEmpty())
            errorText = out.json.value(QStringLiteral("code")).toString();
    }
    if (actionOut) {
        actionOut->op = tool;
        actionOut->path = out.path;
        actionOut->backupPath = out.backupPath;
        actionOut->ok = ok;
        actionOut->error = errorText;
    }
    appendAudit(context, tool.isEmpty() ? QStringLiteral("unknown") : tool, out.path, ok, out.bytes,
                errorText);
    return out.json;
}
