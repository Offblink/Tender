#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <restartmanager.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include "core/UnlockService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QMetaObject>
#include <QThread>
#include <QUuid>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

using NTSTATUS = LONG;
extern "C" {
__declspec(dllimport) NTSTATUS NTAPI NtQuerySystemInformation(ULONG, PVOID, ULONG, PULONG);
__declspec(dllimport) NTSTATUS NTAPI NtQueryObject(HANDLE, ULONG, PVOID, ULONG, PULONG);
__declspec(dllimport) NTSTATUS NTAPI NtQueryInformationProcess(HANDLE, ULONG, PVOID, ULONG, PULONG);
}

namespace {

constexpr int kOk = 0;
constexpr int kCancelled = 1;
constexpr int kBadArguments = 2;
constexpr int kStillLocked = 3;
constexpr int kScheduled = 4;
constexpr int kNeedAdmin = 5;

constexpr DWORD kErrorSharingViolation = 32;
constexpr DWORD kErrorAccessDenied = 5;

struct Holder
{
    int pid = 0;
    QString name;
    QString imagePath;
    int sessionId = 0;
    bool restartable = false;
    QString source;
    QString heldPath;
    bool critical = false;
    bool self = false;
};

struct ScanResult
{
    QList<Holder> holders;
    bool timedOut = false;
    QString note;
};

struct OpResult
{
    int code = kOk;
    QString message;
};

struct Target
{
    QString fullPath;
    QString root;
    QString name;
    QString parent;
    bool isDir = false;
    bool isReparse = false;
    long long size = 0;
};

struct ScanTarget
{
    QString fullPath;
    bool isDir = false;

    bool matches(const QString &candidate) const
    {
        if (candidate.isEmpty())
            return false;
        const QString target = fullPath.endsWith(QLatin1Char('\\'))
            ? fullPath.left(fullPath.size() - 1) : fullPath;
        if (isDir) {
            const QString c = candidate.endsWith(QLatin1Char('\\'))
                ? candidate.left(candidate.size() - 1) : candidate;
            if (c.compare(target, Qt::CaseInsensitive) == 0)
                return true;
            return c.startsWith(target + QLatin1Char('\\'), Qt::CaseInsensitive);
        }
        return candidate.compare(fullPath, Qt::CaseInsensitive) == 0;
    }
};

struct ScheduleEntry
{
    QString source;
    QString destination; // empty = delete
};

QString extPath(const QString &path)
{
    if (path.startsWith(QStringLiteral("\\\\?\\")) || path.startsWith(QStringLiteral("\\\\.\\")))
        return QDir::toNativeSeparators(path);
    QString native = QDir::toNativeSeparators(path);
    if (native.startsWith(QStringLiteral("\\\\")))
        return QStringLiteral("\\\\?\\UNC\\") + native.mid(2);
    return QStringLiteral("\\\\?\\") + native;
}

bool isShareError(DWORD error)
{
    return error == kErrorSharingViolation || error == kErrorAccessDenied;
}

QString formatError(DWORD error)
{
    switch (error) {
    case kErrorSharingViolation: return QStringLiteral("文件正被占用 (32)");
    case kErrorAccessDenied: return QStringLiteral("拒绝访问 (5)");
    case 2:
    case 3: return QStringLiteral("对象不存在 (%1)").arg(error);
    case 183: return QStringLiteral("目标已存在 (183)");
    default: return QStringLiteral("Win32 错误 %1").arg(error);
    }
}

bool samePath(const QString &a, const QString &b)
{
    QString x = a;
    QString y = b;
    while (x.endsWith(QLatin1Char('\\'))) x.chop(1);
    while (y.endsWith(QLatin1Char('\\'))) y.chop(1);
    return x.compare(y, Qt::CaseInsensitive) == 0;
}

void clearReadOnly(const QString &path)
{
    const QString ext = extPath(path);
    const DWORD attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(ext.utf16()));
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return;
    if ((attrs & FILE_ATTRIBUTE_READONLY) == 0)
        return;
    SetFileAttributesW(reinterpret_cast<LPCWSTR>(ext.utf16()), attrs & ~FILE_ATTRIBUTE_READONLY);
}

bool tryPosixDelete(const QString &path, DWORD *error)
{
    const QString ext = extPath(path);
    HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(ext.utf16()), DELETE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (error) *error = GetLastError();
        return false;
    }
    struct FileDispositionInfoExData { DWORD Flags; };
    FILE_DISPOSITION_INFO_EX info{};
    info.Flags = 0x00000001 | 0x00000002;
    const BOOL ok = SetFileInformationByHandle(h, FileDispositionInfoEx, &info, sizeof(info));
    if (!ok && error)
        *error = GetLastError();
    CloseHandle(h);
    return ok != FALSE;
}

bool tryDelete(const QString &path, DWORD *error)
{
    if (error) *error = 0;
    clearReadOnly(path);
    const QString ext = extPath(path);
    if (DeleteFileW(reinterpret_cast<LPCWSTR>(ext.utf16())))
        return true;
    DWORD err = GetLastError();
    if (isShareError(err)) {
        DWORD posix = 0;
        if (tryPosixDelete(path, &posix))
            return true;
        if (posix != 0)
            err = posix;
    }
    if (error) *error = err;
    return false;
}

bool tryMove(const QString &source, const QString &destination, DWORD *error)
{
    const QString s = extPath(source);
    const QString d = extPath(destination);
    if (MoveFileExW(reinterpret_cast<LPCWSTR>(s.utf16()),
                    reinterpret_cast<LPCWSTR>(d.utf16()), 0)) {
        if (error) *error = 0;
        return true;
    }
    if (error) *error = GetLastError();
    return false;
}

bool tryRemoveDirectory(const QString &path, DWORD *error)
{
    const QString ext = extPath(path);
    if (RemoveDirectoryW(reinterpret_cast<LPCWSTR>(ext.utf16()))) {
        if (error) *error = 0;
        return true;
    }
    if (error) *error = GetLastError();
    return false;
}

bool trySchedule(const QString &source, const QString &destination, DWORD *error)
{
    const QString s = extPath(source);
    if (destination.isEmpty()) {
        if (MoveFileExW(reinterpret_cast<LPCWSTR>(s.utf16()), nullptr,
                        MOVEFILE_DELAY_UNTIL_REBOOT)) {
            if (error) *error = 0;
            return true;
        }
    } else {
        const QString d = extPath(destination);
        if (MoveFileExW(reinterpret_cast<LPCWSTR>(s.utf16()),
                        reinterpret_cast<LPCWSTR>(d.utf16()), MOVEFILE_DELAY_UNTIL_REBOOT)) {
            if (error) *error = 0;
            return true;
        }
    }
    if (error) *error = GetLastError();
    return false;
}

// ---------------- names / paths ----------------

bool isCriticalProcess(int pid, const QString &name)
{
    if (pid <= 4)
        return true;
    QString n = name.toLower();
    if (n.endsWith(QStringLiteral(".exe")))
        n.chop(4);
    static const QStringList critical = {QStringLiteral("system"), QStringLiteral("registry"),
                                         QStringLiteral("smss"), QStringLiteral("csrss"),
                                         QStringLiteral("wininit"), QStringLiteral("services"),
                                         QStringLiteral("lsass"), QStringLiteral("winlogon")};
    return critical.contains(n);
}

bool isUnder(const QString &path, const QString &directory)
{
    if (directory.isEmpty())
        return false;
    QString dir = QDir::fromNativeSeparators(directory);
    if (!dir.endsWith(QLatin1Char('/')))
        dir.append(QLatin1Char('/'));
    QString p = QDir::fromNativeSeparators(path);
    if (!p.endsWith(QLatin1Char('/')))
        p.append(QLatin1Char('/'));
    return p.startsWith(dir, Qt::CaseInsensitive);
}

bool makeTarget(const QString &raw, const QString &action, bool allowSystem,
                Target *out, QString *error)
{
    if (!out || !error)
        return false;
    *error = QString();
    QString text = raw.trimmed();
    if (text.startsWith(QLatin1Char('"')) && text.endsWith(QLatin1Char('"')))
        text = text.mid(1, text.size() - 2).trimmed();
    if (text.isEmpty()) {
        *error = QStringLiteral("路径为空");
        return false;
    }
    const QFileInfo fi(text);
    QString full = QDir::toNativeSeparators(QDir::cleanPath(fi.absoluteFilePath()));
    const QString ext = extPath(full);
    const DWORD attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(ext.utf16()));
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        *error = (err == kErrorAccessDenied)
            ? QStringLiteral("无权访问: %1").arg(full)
            : QStringLiteral("对象不存在: %1").arg(full);
        return false;
    }
    const bool isDir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    QString root;
    if (full.size() >= 3 && full.at(1) == QLatin1Char(':') && full.at(2) == QLatin1Char('\\'))
        root = full.left(3);
    else if (full.size() >= 2 && full.at(1) == QLatin1Char(':'))
        root = full.left(2) + QStringLiteral("\\");
    if (root.isEmpty()) {
        *error = QStringLiteral("无法确定所在卷: %1").arg(full);
        return false;
    }
    QString trimmedFull = full;
    while (trimmedFull.size() > 1 && trimmedFull.endsWith(QLatin1Char('\\')))
        trimmedFull.chop(1);
    QString trimmedRoot = root;
    while (trimmedRoot.size() > 1 && trimmedRoot.endsWith(QLatin1Char('\\')))
        trimmedRoot.chop(1);
    if (trimmedFull.compare(trimmedRoot, Qt::CaseInsensitive) == 0) {
        *error = QStringLiteral("不能操作卷根目录: %1").arg(full);
        return false;
    }
    if (full.startsWith(QStringLiteral("\\\\"))) {
        *error = QStringLiteral("不支持网络路径: %1").arg(full);
        return false;
    }
    if (GetDriveTypeW(reinterpret_cast<LPCWSTR>(root.utf16())) == DRIVE_REMOTE) {
        *error = QStringLiteral("不支持网络路径: %1").arg(full);
        return false;
    }
    if (action == QStringLiteral("delete") && !allowSystem) {
        const QString win = qEnvironmentVariable("SystemRoot");
        const QString pf = qEnvironmentVariable("ProgramFiles");
        const QString pf86 = qEnvironmentVariable("ProgramFiles(x86)");
        if (isUnder(full, win) || isUnder(full, pf) || isUnder(full, pf86)) {
            *error = QStringLiteral("拒绝删除系统目录下的对象（确有必要请开启「允许系统目录」）: %1").arg(full);
            return false;
        }
    }
    Target t;
    t.fullPath = trimmedFull;
    t.root = root;
    t.isDir = isDir;
    t.isReparse = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    t.parent = QDir::toNativeSeparators(fi.absolutePath());
    while (t.parent.size() > 1 && t.parent.endsWith(QLatin1Char('\\')))
        t.parent.chop(1);
    QString name = fi.fileName();
    if (name.isEmpty())
        name = QFileInfo(trimmedFull).fileName();
    t.name = name;
    *out = t;
    return true;
}

// ---------------- processes ----------------

QString processImagePath(int pid)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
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

bool processAlive(int pid)
{
    if (pid <= 0)
        return false;
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                           static_cast<DWORD>(pid));
    if (!h)
        return GetLastError() != ERROR_INVALID_PARAMETER;
    const bool alive = WaitForSingleObject(h, 0) != WAIT_OBJECT_0;
    CloseHandle(h);
    return alive;
}

bool postCloseToWindows(int pid)
{
    struct Ctx { DWORD pid; bool posted; } ctx{static_cast<DWORD>(pid), false};
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto *c = reinterpret_cast<Ctx *>(param);
        DWORD owner = 0;
        GetWindowThreadProcessId(hwnd, &owner);
        if (owner != c->pid || !IsWindowVisible(hwnd))
            return TRUE;
        if (PostMessageW(hwnd, WM_CLOSE, 0, 0))
            c->posted = true;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.posted;
}

bool terminateProcess(int pid)
{
    HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!h)
        return false;
    const BOOL ok = TerminateProcess(h, 1);
    if (ok)
        WaitForSingleObject(h, 2000);
    CloseHandle(h);
    return ok != FALSE;
}

int sessionIdFor(int pid)
{
    DWORD sid = 0;
    if (ProcessIdToSessionId(static_cast<DWORD>(pid), &sid))
        return static_cast<int>(sid);
    return -1;
}

// ---------------- Restart Manager ----------------

void scanRestartManager(const QList<ScanTarget> &targets, QList<Holder> *out, QString *note)
{
    if (!out || targets.isEmpty())
        return;
    std::vector<std::wstring> storage;
    storage.reserve(static_cast<size_t>(targets.size()));
    for (const ScanTarget &t : targets)
        storage.push_back(t.fullPath.toStdWString());
    if (storage.size() > 4096)
        storage.resize(4096);
    std::vector<LPCWSTR> pointers;
    pointers.reserve(storage.size());
    for (const std::wstring &s : storage)
        pointers.push_back(s.c_str());

    DWORD session = 0;
    WCHAR key[CCH_RM_SESSION_KEY + 1] = {0};
    DWORD rc = RmStartSession(&session, 0, key);
    if (rc != ERROR_SUCCESS) {
        if (note) *note = QStringLiteral("RmStartSession 失败: %1").arg(rc);
        return;
    }
    rc = RmRegisterResources(session, static_cast<UINT>(pointers.size()), pointers.data(),
                             0, nullptr, 0, nullptr);
    if (rc != ERROR_SUCCESS) {
        if (note) *note = QStringLiteral("RmRegisterResources 失败: %1").arg(rc);
        RmEndSession(session);
        return;
    }
    UINT needed = 0, count = 0;
    DWORD reasons = 0;
    rc = RmGetList(session, &needed, &count, nullptr, &reasons);
    std::vector<RM_PROCESS_INFO> infos;
    if (rc == ERROR_MORE_DATA && needed > 0) {
        infos.resize(needed);
        count = needed;
        rc = RmGetList(session, &needed, &count, infos.data(), &reasons);
    }
    if (rc != ERROR_SUCCESS) {
        if (note) *note = QStringLiteral("RmGetList 失败: %1").arg(rc);
        RmEndSession(session);
        return;
    }
    QSet<int> seen;
    const UINT limit = std::min<UINT>(count, static_cast<UINT>(infos.size()));
    for (UINT i = 0; i < limit; ++i) {
        const int pid = static_cast<int>(infos[i].Process.dwProcessId);
        if (pid <= 0 || seen.contains(pid))
            continue;
        seen.insert(pid);
        Holder holder;
        holder.pid = pid;
        holder.imagePath = processImagePath(pid);
        holder.name = holder.imagePath.isEmpty()
            ? QString::fromWCharArray(infos[i].strAppName)
            : QFileInfo(holder.imagePath).fileName();
        holder.sessionId = static_cast<int>(infos[i].TSSessionId);
        if (holder.sessionId == 0)
            holder.sessionId = sessionIdFor(pid);
        holder.restartable = infos[i].bRestartable != FALSE;
        holder.source = QStringLiteral("restart-manager");
        holder.self = pid == int(GetCurrentProcessId());
        holder.critical = holder.self || isCriticalProcess(pid, holder.name);
        out->append(holder);
    }
    RmEndSession(session);
}

// ---------------- handle table scanner ----------------

struct UString
{
    USHORT Length;
    USHORT MaximumLength;
    PWSTR Buffer;
};

struct HandleState
{
    std::mutex mutex;
    QList<Holder> found;
    std::atomic<bool> done{false};
};

QString queryObjectName(HANDLE handle)
{
    ULONG size = 0x1000;
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::vector<unsigned char> buffer(size);
        ULONG returned = 0;
        const NTSTATUS st = NtQueryObject(handle, 1 /*ObjectNameInformation*/,
                                          buffer.data(), size, &returned);
        if (st == static_cast<NTSTATUS>(0xC0000004L)) { // STATUS_INFO_LENGTH_MISMATCH
            size = std::max<ULONG>(size, returned);
            continue;
        }
        if (st != 0 || buffer.size() < sizeof(UString))
            return {};
        const UString *name = reinterpret_cast<const UString *>(buffer.data());
        if (!name->Buffer || name->Length == 0)
            return {};
        return QString::fromWCharArray(name->Buffer, name->Length / 2);
    }
    return {};
}

QMap<QString, QString> buildDriveMap()
{
    QMap<QString, QString> map;
    const DWORD len = GetLogicalDriveStringsW(0, nullptr);
    if (len == 0)
        return map;
    std::wstring drives(len, L'\0');
    GetLogicalDriveStringsW(len, drives.data());
    const wchar_t *p = drives.c_str();
    while (*p) {
        std::wstring drive(p, 2); // "C:"
        wchar_t target[1024];
        if (QueryDosDeviceW(drive.c_str(), target, 1024) > 0) {
            const QString device = QString::fromWCharArray(target);
            if (!device.isEmpty())
                map.insert(device, QString::fromWCharArray(drive.c_str()));
        }
        p += wcslen(p) + 1;
    }
    return map;
}

QString toDosPath(QString devicePath, const QMap<QString, QString> &driveMap)
{
    if (devicePath.startsWith(QStringLiteral("\\??\\")))
        devicePath = devicePath.mid(4);
    QString best;
    QString bestDrive;
    for (auto it = driveMap.cbegin(); it != driveMap.cend(); ++it) {
        if (!devicePath.startsWith(it.key(), Qt::CaseInsensitive))
            continue;
        if (best.size() >= it.key().size())
            continue;
        best = it.key();
        bestDrive = it.value();
    }
    if (best.isEmpty())
        return {};
    return bestDrive + devicePath.mid(best.size());
}

void scanHandlesCore(const QList<ScanTarget> &targets, const std::shared_ptr<HandleState> &state)
{
    if (targets.isEmpty()) {
        state->done = true;
        return;
    }
    // Open the probe handle BEFORE taking the handle-table snapshot: the probe
    // is used to learn the File object-type index by locating its own entry in
    // the snapshot, so it must already exist when the snapshot is taken.
    const QString firstExt = extPath(targets.first().fullPath);
    HANDLE probe = CreateFileW(reinterpret_cast<LPCWSTR>(firstExt.utf16()), FILE_READ_ATTRIBUTES,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);

    ULONG size = 1u << 20;
    const ULONG maxSize = 256u * 1024u * 1024u;
    unsigned char *buffer = nullptr;
    while (size <= maxSize) {
        buffer = static_cast<unsigned char *>(malloc(size));
        if (!buffer)
            break;
        ULONG returned = 0;
        const NTSTATUS st = NtQuerySystemInformation(64 /*SystemExtendedHandleInformation*/,
                                                     buffer, size, &returned);
        if (st == 0)
            break;
        free(buffer);
        buffer = nullptr;
        if (st != static_cast<NTSTATUS>(0xC0000004L))
            break;
        size = std::max<ULONG>(size * 2, returned);
    }
    if (!buffer) {
        if (probe != INVALID_HANDLE_VALUE)
            CloseHandle(probe);
        state->done = true;
        return;
    }

    constexpr int kEntrySize = 40;   // x64 SYSTEM_HANDLE_TABLE_ENTRY_INFO_EX
    constexpr int kOffsetPid = 8;
    constexpr int kOffsetHandle = 16;
    constexpr int kOffsetTypeIndex = 30;
    constexpr int kOffsetEntries = 16;

    const ULONG_PTR count = *reinterpret_cast<const ULONG_PTR *>(buffer);
    const ULONG_PTR entries = reinterpret_cast<ULONG_PTR>(buffer) + kOffsetEntries;
    USHORT fileTypeIndex = 0;
    bool hasFileType = false;
    if (probe != INVALID_HANDLE_VALUE) {
        const DWORD self = GetCurrentProcessId();
        const ULONG_PTR probeValue = reinterpret_cast<ULONG_PTR>(probe);
        for (ULONG_PTR i = 0; i < count; ++i) {
            const ULONG_PTR entry = entries + i * kEntrySize;
            const ULONG_PTR pid = *reinterpret_cast<const ULONG_PTR *>(entry + kOffsetPid);
            const ULONG_PTR handle = *reinterpret_cast<const ULONG_PTR *>(entry + kOffsetHandle);
            if (pid == self && handle == probeValue) {
                fileTypeIndex = *reinterpret_cast<const USHORT *>(entry + kOffsetTypeIndex);
                hasFileType = true;
                break;
            }
        }
        CloseHandle(probe);
    }

    const QMap<QString, QString> driveMap = hasFileType ? buildDriveMap() : QMap<QString, QString>();
    QMap<DWORD, HANDLE> processCache;
    if (hasFileType) {
        for (ULONG_PTR i = 0; i < count; ++i) {
            const ULONG_PTR entry = entries + i * kEntrySize;
            const DWORD pid = static_cast<DWORD>(*reinterpret_cast<const ULONG_PTR *>(entry + kOffsetPid));
            if (pid <= 4)
                continue;
            const USHORT typeIndex = *reinterpret_cast<const USHORT *>(entry + kOffsetTypeIndex);
            if (typeIndex != fileTypeIndex)
                continue;
            HANDLE process = processCache.value(pid, nullptr);
            if (!process) {
                process = OpenProcess(PROCESS_DUP_HANDLE, FALSE, pid);
                if (!process) {
                    processCache.insert(pid, reinterpret_cast<HANDLE>(1)); // mark failed
                    continue;
                }
                processCache.insert(pid, process);
            } else if (process == reinterpret_cast<HANDLE>(1)) {
                continue;
            }
            const ULONG_PTR handleValue = *reinterpret_cast<const ULONG_PTR *>(entry + kOffsetHandle);
            HANDLE dup = nullptr;
            if (!DuplicateHandle(process, reinterpret_cast<HANDLE>(handleValue),
                                 GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS))
                continue;
            if (GetFileType(dup) != FILE_TYPE_DISK) {
                CloseHandle(dup);
                continue;
            }
            const QString devicePath = queryObjectName(dup);
            CloseHandle(dup);
            if (devicePath.isEmpty())
                continue;
            const QString dosPath = toDosPath(devicePath, driveMap);
            if (dosPath.isEmpty())
                continue;
            for (const ScanTarget &target : targets) {
                if (!target.matches(dosPath))
                    continue;
                std::lock_guard<std::mutex> lock(state->mutex);
                bool exists = false;
                for (const Holder &h : state->found) {
                    if (h.pid == static_cast<int>(pid)
                        && h.heldPath.compare(dosPath, Qt::CaseInsensitive) == 0) {
                        exists = true;
                        break;
                    }
                }
                if (!exists) {
                    Holder holder;
                    holder.pid = static_cast<int>(pid);
                    holder.heldPath = dosPath;
                    holder.source = QStringLiteral("handle-table");
                    state->found.append(holder);
                }
                break;
            }
        }
    }
    for (HANDLE h : processCache) {
        if (h && h != reinterpret_cast<HANDLE>(1))
            CloseHandle(h);
    }
    free(buffer);
    state->done = true;
}

void scanHandleTable(const QList<ScanTarget> &targets, int timeoutMs,
                     QList<Holder> *out, bool *timedOut)
{
    auto state = std::make_shared<HandleState>();
    std::thread worker([state, targets]() { scanHandlesCore(targets, state); });
    const int step = 20;
    int waited = 0;
    while (waited < timeoutMs && !state->done.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        waited += step;
    }
    if (state->done.load()) {
        worker.join();
        *timedOut = false;
    } else {
        worker.detach();
        *timedOut = true;
    }
    std::lock_guard<std::mutex> lock(state->mutex);
    *out = state->found;
}

// A directory rename also fails with ERROR_ACCESS_DENIED while any process has
// its current working directory inside it. Such processes do not necessarily
// own an open file handle, so read each process PEB's CurrentDirectory.
QString processWorkingDirectory(DWORD pid)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process)
        process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process)
        return {};
    struct ProcessBasicInfo
    {
        PVOID Reserved1;
        PVOID PebBaseAddress;
        PVOID Reserved2[2];
        ULONG_PTR UniqueProcessId;
        PVOID Reserved3;
    } pbi{};
    ULONG returned = 0;
    const NTSTATUS st = NtQueryInformationProcess(process, 7 /*ProcessBasicInformation*/, &pbi,
                                                 sizeof(pbi), &returned);
    QString result;
    if (st == 0 && pbi.PebBaseAddress) {
        SIZE_T params = 0;
#ifdef _WIN64
        constexpr SIZE_T kPebProcessParameters = 0x20;
        constexpr SIZE_T kCurDirOffset = 0x38;
#else
        constexpr SIZE_T kPebProcessParameters = 0x10;
        constexpr SIZE_T kCurDirOffset = 0x24;
#endif
        const SIZE_T peb = reinterpret_cast<SIZE_T>(pbi.PebBaseAddress);
        if (ReadProcessMemory(process, reinterpret_cast<LPCVOID>(peb + kPebProcessParameters),
                              &params, sizeof(params), nullptr)
            && params != 0) {
            struct CurDirString
            {
                USHORT Length;
                USHORT MaximumLength;
#ifdef _WIN64
                ULONG Padding;
#endif
                ULONG_PTR Buffer;
            } us{};
            if (ReadProcessMemory(process, reinterpret_cast<LPCVOID>(params + kCurDirOffset), &us,
                                  sizeof(us), nullptr)
                && us.Length > 0 && us.Length < 4096 * 2 && us.Buffer != 0) {
                std::wstring buf(us.Length / 2, L'\0');
                SIZE_T bytesRead = 0;
                if (ReadProcessMemory(process, reinterpret_cast<LPCVOID>(us.Buffer), buf.data(),
                                      us.Length, &bytesRead)
                    && bytesRead >= 2) {
                    result = QDir::toNativeSeparators(QString::fromWCharArray(
                        buf.data(), int(bytesRead / 2)));
                }
            }
        }
    }
    CloseHandle(process);
    return result;
}

void scanWorkingDirectories(const QList<ScanTarget> &targets, QList<Holder> *out)
{
    if (!out || targets.isEmpty())
        return;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;
    const DWORD self = GetCurrentProcessId();
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            const DWORD pid = pe.th32ProcessID;
            if (pid <= 4)
                continue;
            const QString cwd = processWorkingDirectory(pid);
            if (cwd.isEmpty())
                continue;
            for (const ScanTarget &target : targets) {
                if (!target.isDir || !target.matches(cwd))
                    continue;
                Holder holder;
                holder.pid = static_cast<int>(pid);
                holder.name = QString::fromWCharArray(pe.szExeFile);
                holder.imagePath = processImagePath(pid);
                if (!holder.imagePath.isEmpty())
                    holder.name = QFileInfo(holder.imagePath).fileName();
                holder.sessionId = sessionIdFor(holder.pid);
                holder.source = QStringLiteral("working-directory");
                holder.heldPath = cwd;
                holder.self = pid == self;
                holder.critical = holder.self || isCriticalProcess(holder.pid, holder.name);
                out->append(holder);
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

ScanResult scanTargets(const QList<ScanTarget> &targets, int timeoutMs)
{
    ScanResult result;
    scanRestartManager(targets, &result.holders, &result.note);
    bool hasDir = false;
    for (const ScanTarget &t : targets) {
        if (t.isDir) {
            hasDir = true;
            break;
        }
    }
    if (result.holders.isEmpty() || hasDir) {
        QList<Holder> fromHandles;
        bool timedOut = false;
        scanHandleTable(targets, timeoutMs, &fromHandles, &timedOut);
        result.timedOut = timedOut;
        for (const Holder &h : fromHandles) {
            bool merged = false;
            for (Holder &existing : result.holders) {
                if (existing.pid == h.pid) {
                    if (existing.heldPath.isEmpty())
                        existing.heldPath = h.heldPath;
                    merged = true;
                    break;
                }
            }
            if (!merged)
                result.holders.append(h);
        }
    }
    if (hasDir) {
        QList<Holder> cwdHolders;
        scanWorkingDirectories(targets, &cwdHolders);
        for (const Holder &h : cwdHolders) {
            bool merged = false;
            for (Holder &existing : result.holders) {
                if (existing.pid == h.pid) {
                    if (existing.heldPath.isEmpty())
                        existing.heldPath = h.heldPath;
                    merged = true;
                    break;
                }
            }
            if (!merged)
                result.holders.append(h);
        }
    }
    for (Holder &h : result.holders) {
        if (h.imagePath.isEmpty())
            h.imagePath = processImagePath(h.pid);
        if (h.name.isEmpty() || h.name == QStringLiteral("?")) {
            h.name = h.imagePath.isEmpty() ? QStringLiteral("?") : QFileInfo(h.imagePath).fileName();
        }
        if (h.sessionId == 0)
            h.sessionId = sessionIdFor(h.pid);
        h.self = h.pid == int(GetCurrentProcessId());
        h.critical = h.self || isCriticalProcess(h.pid, h.name);
    }
    std::sort(result.holders.begin(), result.holders.end(), [](const Holder &a, const Holder &b) {
        if (a.sessionId != b.sessionId)
            return a.sessionId < b.sessionId;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return result;
}

// ---------------- directory ops ----------------

void walkTree(const QString &root, QStringList &files, QStringList &dirs)
{
    std::vector<QString> stack;
    stack.push_back(root);
    while (!stack.empty()) {
        const QString dir = stack.back();
        stack.pop_back();
        dirs.append(dir);
        const QString pattern = extPath(dir + QStringLiteral("\\*"));
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(reinterpret_cast<LPCWSTR>(pattern.utf16()), &fd);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        do {
            const QString name = QString::fromWCharArray(fd.cFileName);
            if (name == QStringLiteral(".") || name == QStringLiteral(".."))
                continue;
            const QString full = dir + QStringLiteral("\\") + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                    dirs.append(full);
                else
                    stack.push_back(full);
            } else {
                files.append(full);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

bool copyTree(const QString &sourceRoot, const QString &destinationRoot, QString *error)
{
    QStringList files, dirs;
    walkTree(sourceRoot, files, dirs);
    QString source = sourceRoot;
    while (source.endsWith(QLatin1Char('\\'))) source.chop(1);
    QString destination = destinationRoot;
    while (destination.endsWith(QLatin1Char('\\'))) destination.chop(1);

    const QString destExt = extPath(destination);
    if (!CreateDirectoryW(reinterpret_cast<LPCWSTR>(destExt.utf16()), nullptr)
        && GetLastError() != ERROR_ALREADY_EXISTS) {
        *error = QStringLiteral("创建目标目录失败");
        return false;
    }
    std::sort(dirs.begin(), dirs.end(), [](const QString &a, const QString &b) {
        return a.size() < b.size();
    });
    for (const QString &dir : dirs) {
        if (dir.size() <= source.size())
            continue;
        const QString relative = dir.mid(source.size()).mid(1);
        if (relative.isEmpty())
            continue;
        const QString target = destination + QStringLiteral("\\") + relative;
        const QString te = extPath(target);
        if (!CreateDirectoryW(reinterpret_cast<LPCWSTR>(te.utf16()), nullptr)
            && GetLastError() != ERROR_ALREADY_EXISTS) {
            *error = QStringLiteral("创建目录失败 %1").arg(target);
            return false;
        }
    }
    for (const QString &file : files) {
        const QString relative = file.mid(source.size()).mid(1);
        const QString target = destination + QStringLiteral("\\") + relative;
        const QString se = extPath(file);
        const QString te = extPath(target);
        if (!CopyFileW(reinterpret_cast<LPCWSTR>(se.utf16()),
                       reinterpret_cast<LPCWSTR>(te.utf16()), FALSE)) {
            *error = QStringLiteral("复制 %1 失败: %2").arg(file).arg(GetLastError());
            return false;
        }
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (GetFileAttributesExW(reinterpret_cast<LPCWSTR>(se.utf16()),
                                 GetFileExInfoStandard, &data)) {
            HANDLE out = CreateFileW(reinterpret_cast<LPCWSTR>(te.utf16()),
                                     FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE
                                         | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                     FILE_ATTRIBUTE_NORMAL, nullptr);
            if (out != INVALID_HANDLE_VALUE) {
                SetFileTime(out, nullptr, nullptr, &data.ftLastWriteTime);
                CloseHandle(out);
            }
        }
    }
    return true;
}

void deleteTreeQuiet(const QString &root)
{
    if (root.isEmpty())
        return;
    QStringList files, dirs;
    walkTree(root, files, dirs);
    for (const QString &file : files) {
        const QString ext = extPath(file);
        SetFileAttributesW(reinterpret_cast<LPCWSTR>(ext.utf16()), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(reinterpret_cast<LPCWSTR>(ext.utf16()));
    }
    std::sort(dirs.begin(), dirs.end(), [](const QString &a, const QString &b) {
        return a.size() > b.size();
    });
    for (const QString &dir : dirs)
        RemoveDirectoryW(reinterpret_cast<LPCWSTR>(extPath(dir).utf16()));
}

// ---------------- engine ----------------

class Engine
{
public:
    Engine(const std::atomic_bool *cancel) : m_cancel(cancel) {}

    OpResult run(const Target &target, const QString &action, const QString &argument,
                 bool allowSystem, bool destIsTarget = false)
    {
        if (action == QStringLiteral("delete"))
            return deleteTarget(target);
        if (action == QStringLiteral("move"))
            return moveTarget(target, argument, destIsTarget);
        if (action == QStringLiteral("rename"))
            return renameTarget(target, argument);
        return {kBadArguments, QStringLiteral("未知动作")};
    }

private:
    bool cancelled() const { return m_cancel && m_cancel->load(); }

    void sleep100() const
    {
        for (int i = 0; i < 5 && !cancelled(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    ScanResult scan(const Target &target, int timeoutMs = 5000) const
    {
        QList<ScanTarget> targets;
        ScanTarget st;
        st.fullPath = target.fullPath;
        st.isDir = target.isDir;
        targets.append(st);
        return scanTargets(targets, target.isDir ? 8000 : timeoutMs);
    }

    bool releaseHolders(const QList<Holder> &holders, int *terminated)
    {
        *terminated = 0;
        for (const Holder &holder : holders) {
            if (cancelled())
                return false;
            if (holder.critical || !processAlive(holder.pid))
                continue;
            if (postCloseToWindows(holder.pid)) {
                for (int i = 0; i < 10; ++i) {
                    if (!processAlive(holder.pid))
                        break;
                    if (cancelled())
                        return false;
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
            }
            if (!processAlive(holder.pid))
                continue;
            if (terminateProcess(holder.pid))
                ++(*terminated);
        }
        return true;
    }

    bool deleteWithGrace(const QString &path, DWORD *error)
    {
        *error = 0;
        for (int i = 0; i < 20; ++i) {
            if (tryDelete(path, error))
                return true;
            if (!isShareError(*error))
                return false;
            if (cancelled())
                return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return false;
    }

    bool moveWithGrace(const QString &source, const QString &destination, DWORD *error)
    {
        *error = 0;
        for (int i = 0; i < 20; ++i) {
            if (tryMove(source, destination, error))
                return true;
            if (!isShareError(*error))
                return false;
            if (cancelled())
                return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return false;
    }

    static QString killedText(int terminated)
    {
        return terminated > 0 ? QStringLiteral("，结束了 %1 个进程").arg(terminated) : QString();
    }

    OpResult deleteTarget(const Target &target)
    {
        return target.isDir ? deleteDirectory(target, true) : deleteFile(target);
    }

    OpResult deleteFile(const Target &target)
    {
        DWORD err = 0;
        if (tryDelete(target.fullPath, &err))
            return {kOk, QStringLiteral("已删除")};
        if (!isShareError(err))
            return {kStillLocked, QStringLiteral("删除失败: %1").arg(formatError(err))};
        const ScanResult s = scan(target);
        int terminated = 0;
        if (!releaseHolders(s.holders, &terminated))
            return {kCancelled, QStringLiteral("已取消")};
        QString extra = killedText(terminated);
        if (deleteWithGrace(target.fullPath, &err))
            return {kOk, QStringLiteral("已删除") + extra};
        const ScanResult again = scan(target);
        int more = 0;
        if (!releaseHolders(again.holders, &more))
            return {kCancelled, QStringLiteral("已取消")};
        extra += killedText(more);
        if (deleteWithGrace(target.fullPath, &err))
            return {kOk, QStringLiteral("已删除") + extra};
        return scheduleAfterFailure({{target.fullPath, QString()}},
                                    QStringLiteral("仍被占用（%1）").arg(formatError(err)));
    }

    OpResult deleteDirectory(const Target &target, bool allowSchedule)
    {
        QStringList files, dirs;
        walkTree(target.fullPath, files, dirs);
        QStringList failedFiles, failedDirs;
        for (const QString &file : files) {
            if (cancelled())
                return {kCancelled, QStringLiteral("已取消（已删除的部分保留）")};
            DWORD err = 0;
            if (!tryDelete(file, &err))
                failedFiles.append(file);
        }
        QStringList sortedDirs = dirs;
        std::sort(sortedDirs.begin(), sortedDirs.end(), [](const QString &a, const QString &b) {
            return a.size() > b.size();
        });
        for (const QString &dir : sortedDirs) {
            DWORD err = 0;
            if (!tryRemoveDirectory(dir, &err))
                failedDirs.append(dir);
        }
        if (failedFiles.isEmpty() && failedDirs.isEmpty())
            return {kOk, QStringLiteral("已删除 %1 个文件 / %2 个目录").arg(files.size()).arg(dirs.size())};
        const ScanResult s = scan(target);
        int terminated = 0;
        if (!releaseHolders(s.holders, &terminated))
            return {kCancelled, QStringLiteral("已取消")};
        retryFailed(failedFiles, failedDirs, &failedFiles, &failedDirs);
        if (!failedFiles.isEmpty() || !failedDirs.isEmpty()) {
            const ScanResult again = scan(target);
            int more = 0;
            if (!releaseHolders(again.holders, &more))
                return {kCancelled, QStringLiteral("已取消")};
            terminated += more;
            retryFailed(failedFiles, failedDirs, &failedFiles, &failedDirs);
        }
        if (failedFiles.isEmpty() && failedDirs.isEmpty())
            return {kOk, QStringLiteral("已删除 %1 个文件 / %2 个目录%3")
                               .arg(files.size()).arg(dirs.size()).arg(killedText(terminated))};
        const QString reason = QStringLiteral("仍有 %1 个文件 / %2 个目录无法删除")
                                   .arg(failedFiles.size()).arg(failedDirs.size());
        if (!allowSchedule)
            return {kStillLocked, reason};
        QList<ScheduleEntry> entries;
        for (const QString &f : failedFiles)
            entries.append({f, QString()});
        std::sort(failedDirs.begin(), failedDirs.end(), [](const QString &a, const QString &b) {
            return a.size() > b.size();
        });
        for (const QString &d : failedDirs)
            entries.append({d, QString()});
        return scheduleAfterFailure(entries, reason);
    }

    void retryFailed(const QStringList &failedFiles, const QStringList &failedDirs,
                     QStringList *stillFiles, QStringList *stillDirs)
    {
        stillFiles->clear();
        for (const QString &f : failedFiles) {
            DWORD err = 0;
            if (!deleteWithGrace(f, &err))
                stillFiles->append(f);
        }
        stillDirs->clear();
        QStringList sorted = failedDirs;
        std::sort(sorted.begin(), sorted.end(), [](const QString &a, const QString &b) {
            return a.size() > b.size();
        });
        for (const QString &d : sorted) {
            DWORD err = 0;
            if (!tryRemoveDirectory(d, &err))
                stillDirs->append(d);
        }
    }

    bool tryDeleteWithForce(const QString &path, const Target &target, DWORD *error, QString *extra)
    {
        extra->clear();
        if (tryDelete(path, error))
            return true;
        if (cancelled() || !isShareError(*error))
            return false;
        const ScanResult s = scan(target);
        int terminated = 0;
        if (!releaseHolders(s.holders, &terminated))
            return false;
        *extra = killedText(terminated);
        if (deleteWithGrace(path, error))
            return true;
        if (cancelled())
            return false;
        const ScanResult again = scan(target);
        if (!again.holders.isEmpty()) {
            int more = 0;
            if (!releaseHolders(again.holders, &more))
                return false;
            *extra += killedText(more);
            if (deleteWithGrace(path, error))
                return true;
        }
        return false;
    }

    OpResult moveTarget(const Target &target, const QString &destArg, bool destIsTarget = false)
    {
        if (destArg.trimmed().isEmpty())
            return {kBadArguments, QStringLiteral("缺少目标目录")};
        const QString cleaned =
            QDir::cleanPath(QDir::fromNativeSeparators(destArg.trimmed()));
        QString destination;
        if (destIsTarget) {
            const QFileInfo fi(cleaned);
            if (fi.fileName().isEmpty())
                return {kBadArguments, QStringLiteral("缺少目标文件名")};
            const QString parent = QDir::toNativeSeparators(QDir::cleanPath(fi.absolutePath()));
            if (!QFileInfo(parent).isDir())
                return {kBadArguments, QStringLiteral("目标目录不存在: %1").arg(parent)};
            destination = QDir::toNativeSeparators(QDir::cleanPath(fi.absoluteFilePath()));
        } else {
            const QFileInfo di(cleaned);
            const QString root = QDir::toNativeSeparators(QDir::cleanPath(di.absoluteFilePath()));
            if (!QFileInfo(root).isDir())
                return {kBadArguments, QStringLiteral("目标目录不存在: %1").arg(root)};
            destination = root + QStringLiteral("\\") + target.name;
        }
        if (samePath(destination, target.fullPath))
            return {kOk, QStringLiteral("源与目标相同，未移动")};
        if (QFileInfo::exists(destination))
            return {kBadArguments, QStringLiteral("目标已存在同名对象: %1").arg(destination)};
        const bool sameVolume =
            target.root.compare(destination.left(target.root.size()), Qt::CaseInsensitive) == 0;
        if (!sameVolume) {
            return target.isDir ? crossVolumeMoveDir(target, destination)
                                : crossVolumeMoveFile(target, destination);
        }
        DWORD err = 0;
        if (tryMove(target.fullPath, destination, &err))
            return {kOk, QStringLiteral("已移动")};
        if (!isShareError(err))
            return {kStillLocked, QStringLiteral("移动失败: %1").arg(formatError(err))};
        const ScanResult s = scan(target);
        int terminated = 0;
        if (!releaseHolders(s.holders, &terminated))
            return {kCancelled, QStringLiteral("已取消")};
        if (moveWithGrace(target.fullPath, destination, &err))
            return {kOk, QStringLiteral("已移动") + killedText(terminated)};
        return scheduleAfterFailure({{target.fullPath, destination}},
                                    QStringLiteral("移动失败: %1").arg(formatError(err)));
    }

    OpResult crossVolumeMoveFile(const Target &target, const QString &destination)
    {
        const QString se = extPath(target.fullPath);
        const QString de = extPath(destination);
        auto copy = [&]() { return CopyFileW(reinterpret_cast<LPCWSTR>(se.utf16()),
                                             reinterpret_cast<LPCWSTR>(de.utf16()), FALSE) != FALSE; };
        if (!copy()) {
            const ScanResult s = scan(target);
            int terminated = 0;
            releaseHolders(s.holders, &terminated);
            if (!copy()) {
                DeleteFileW(reinterpret_cast<LPCWSTR>(de.utf16()));
                return {kStillLocked, QStringLiteral("跨卷复制失败: %1").arg(formatError(GetLastError()))};
            }
        }
        DWORD err = 0;
        QString extra;
        if (tryDeleteWithForce(target.fullPath, target, &err, &extra))
            return {kOk, QStringLiteral("已移动（跨卷：复制后删除源）") + extra};
        DeleteFileW(reinterpret_cast<LPCWSTR>(de.utf16()));
        return {kStillLocked, QStringLiteral("已复制但无法删除源，副本已回滚: %1").arg(formatError(err))};
    }

    OpResult crossVolumeMoveDir(const Target &target, const QString &destination)
    {
        QString error;
        if (!copyTree(target.fullPath, destination, &error)) {
            deleteTreeQuiet(destination);
            return {kStillLocked, QStringLiteral("复制失败，已回滚: %1").arg(error)};
        }
        const OpResult deleted = deleteDirectory(target, false);
        if (deleted.code != kOk) {
            deleteTreeQuiet(destination);
            return {deleted.code, QStringLiteral("已复制但无法删除源，副本已回滚: %1").arg(deleted.message)};
        }
        return {kOk, QStringLiteral("已移动（跨卷：复制后删除源）")};
    }

    OpResult renameTarget(const Target &target, const QString &newName)
    {
        QString error;
        if (!UnlockService::validateName(newName, &error))
            return {kBadArguments, error};
        const QString destination = target.parent + QStringLiteral("\\") + newName;
        if (destination.compare(target.fullPath, Qt::CaseSensitive) == 0)
            return {kOk, QStringLiteral("名称未改变")};
        if (samePath(destination, target.fullPath))
            return renameCaseOnly(target, destination);
        if (QFileInfo::exists(destination))
            return {kBadArguments, QStringLiteral("目标已存在同名对象: %1").arg(destination)};
        DWORD code = 0;
        if (tryMove(target.fullPath, destination, &code))
            return {kOk, QStringLiteral("已重命名")};
        if (!isShareError(code))
            return {kStillLocked, QStringLiteral("重命名失败: %1").arg(formatError(code))};
        const ScanResult s = scan(target);
        int terminated = 0;
        if (!releaseHolders(s.holders, &terminated))
            return {kCancelled, QStringLiteral("已取消")};
        if (moveWithGrace(target.fullPath, destination, &code))
            return {kOk, QStringLiteral("已重命名") + killedText(terminated)};
        return scheduleAfterFailure({{target.fullPath, destination}},
                                    QStringLiteral("重命名失败: %1").arg(formatError(code)));
    }

    OpResult renameCaseOnly(const Target &target, const QString &destination)
    {
        const QString temporary = target.parent + QStringLiteral("\\tender-")
            + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
        DWORD error = 0;
        if (!moveWithGrace(target.fullPath, temporary, &error)) {
            const ScanResult s = scan(target);
            int terminated = 0;
            releaseHolders(s.holders, &terminated);
            if (!moveWithGrace(target.fullPath, temporary, &error))
                return {kStillLocked, QStringLiteral("重命名失败: %1").arg(formatError(error))};
        }
        if (!tryMove(temporary, destination, &error)) {
            DWORD ignored = 0;
            tryMove(temporary, target.fullPath, &ignored);
            return {kStillLocked, QStringLiteral("大小写重命名失败，已回滚")};
        }
        return {kOk, QStringLiteral("已重命名")};
    }

    OpResult scheduleAfterFailure(const QList<ScheduleEntry> &entries, const QString &reason)
    {
        QString error;
        const int rc = runScheduleElevated(entries, &error);
        if (rc == kOk)
            return {kScheduled, reason + QStringLiteral(" → 已排入重启队列，重启后生效")};
        if (rc == kNeedAdmin)
            return {kNeedAdmin, reason + QStringLiteral("；需要管理员权限才能排入重启队列")};
        return {kStillLocked, reason + QStringLiteral("；排入重启队列失败: %1").arg(error)};
    }

    static int runScheduleElevated(const QList<ScheduleEntry> &entries, QString *error)
    {
        if (entries.isEmpty())
            return kOk;
        const QString manifest = QDir(QDir::tempPath()).filePath(
            QStringLiteral("tender-unlock-%1.txt")
                .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        const QString log = manifest + QStringLiteral(".log");
        QFile mf(manifest);
        if (!mf.open(QIODevice::WriteOnly | QIODevice::Text)) {
            *error = QStringLiteral("无法写入重启队列清单");
            return kStillLocked;
        }
        for (const ScheduleEntry &entry : entries) {
            if (entry.source.isEmpty())
                continue;
            if (entry.destination.isEmpty())
                mf.write(QStringLiteral("D\t%1\n").arg(entry.source).toUtf8());
            else
                mf.write(QStringLiteral("R\t%1\t%2\n").arg(entry.source, entry.destination).toUtf8());
        }
        mf.close();

        const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        const QString params = QStringLiteral("--unlock-schedule \"%1\" --log \"%2\"").arg(manifest, log);
        const std::wstring exeW = exe.toStdWString();
        const std::wstring paramsW = params.toStdWString();
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        sei.lpVerb = L"runas";
        sei.lpFile = exeW.c_str();
        sei.lpParameters = paramsW.c_str();
        sei.nShow = SW_HIDE;
        const BOOL launched = ShellExecuteExW(&sei);
        int result = kOk;
        if (!launched || !sei.hProcess) {
            const DWORD last = GetLastError();
            if (last == ERROR_CANCELLED) {
                *error = QStringLiteral("已取消管理员权限请求");
                result = kNeedAdmin;
            } else {
                *error = QStringLiteral("提权失败: %1").arg(last);
                result = kStillLocked;
            }
        } else {
            WaitForSingleObject(sei.hProcess, 60000);
            DWORD code = 1;
            GetExitCodeProcess(sei.hProcess, &code);
            CloseHandle(sei.hProcess);
            if (code != 0) {
                QString detail;
                QFile lf(log);
                if (lf.open(QIODevice::ReadOnly | QIODevice::Text))
                    detail = QString::fromUtf8(lf.readAll()).trimmed();
                *error = QStringLiteral("提权子进程失败 (exit %1)").arg(code);
                if (!detail.isEmpty())
                    *error += QStringLiteral(": ") + detail;
                result = kStillLocked;
            }
        }
        QFile::remove(manifest);
        QFile::remove(log);
        return result;
    }

    const std::atomic_bool *m_cancel = nullptr;
};

// ---------------- Legacy Explorer context menu cleanup ----------------
// Unlock is triggered automatically on conflicts, so the old right-click
// "Unlock" submenu (Tender and Explorer) is retired; remove stale keys once.

const wchar_t *const kUnlockMounts[] = {
    L"Software\\Classes\\*\\shell\\Unlock",
    L"Software\\Classes\\Directory\\shell\\Unlock",
    L"Software\\Classes\\lnkfile\\shell\\Unlock",
};
const wchar_t *const kUnlockSubMenu = L"Software\\Classes\\Unlock.Menu";

void regDeleteTree(const wchar_t *subKey)
{
    RegDeleteTreeW(HKEY_CURRENT_USER, subKey);
}

bool regKeyExists(const wchar_t *subKey)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    RegCloseKey(key);
    return true;
}

void removeLegacyUnlockContextMenu()
{
    bool any = false;
    for (const wchar_t *mount : kUnlockMounts) {
        if (regKeyExists(mount))
            any = true;
        regDeleteTree(mount);
    }
    if (regKeyExists(kUnlockSubMenu))
        any = true;
    regDeleteTree(kUnlockSubMenu);
    if (any)
        SHChangeNotify(0x08000000, 0, nullptr, nullptr);
}

} // namespace

// ---------------- public static helpers ----------------

bool UnlockService::validateName(const QString &name, QString *error)
{
    auto fail = [&](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    if (name.trimmed().isEmpty())
        return fail(QStringLiteral("名称不能为空"));
    if (name == QStringLiteral(".") || name == QStringLiteral(".."))
        return fail(QStringLiteral("名称非法"));
    for (const QChar c : name) {
        if (QStringLiteral("\\/:*?\"<>|").contains(c))
            return fail(QStringLiteral("名称含非法字符 \\ / : * ? \" < > |"));
        if (c.unicode() < 32)
            return fail(QStringLiteral("名称含控制字符"));
    }
    if (name.size() > 255)
        return fail(QStringLiteral("名称超过 255 个字符"));
    if (name.endsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char('.')))
        return fail(QStringLiteral("名称不能以空格或点结尾"));
    QString base = name;
    const int dot = base.indexOf(QLatin1Char('.'));
    if (dot >= 0)
        base = base.left(dot);
    static const QStringList reserved = {
        QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"), QStringLiteral("NUL"),
        QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
        QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
        QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"),
        QStringLiteral("LPT4"), QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"),
        QStringLiteral("LPT8"), QStringLiteral("LPT9")};
    if (reserved.contains(base, Qt::CaseInsensitive))
        return fail(QStringLiteral("保留设备名不能用作名称: %1").arg(base));
    if (error) error->clear();
    return true;
}

QVariantMap UnlockService::scanSync(const QString &path, int timeoutMs)
{
    QVariantMap out;
    out.insert(QStringLiteral("ok"), false);
    out.insert(QStringLiteral("error"), QString());
    out.insert(QStringLiteral("note"), QString());
    out.insert(QStringLiteral("timedOut"), false);
    out.insert(QStringLiteral("holders"), QVariantList());
    out.insert(QStringLiteral("path"), QString());
    out.insert(QStringLiteral("name"), QString());
    out.insert(QStringLiteral("isDir"), false);

    Target target;
    QString error;
    if (!makeTarget(path, QStringLiteral("scan"), true, &target, &error)) {
        out.insert(QStringLiteral("error"), error);
        return out;
    }
    QList<ScanTarget> targets;
    ScanTarget st;
    st.fullPath = target.fullPath;
    st.isDir = target.isDir;
    targets.append(st);
    const ScanResult result = scanTargets(targets, timeoutMs);

    QVariantList holders;
    for (const Holder &h : result.holders) {
        QVariantMap m;
        m.insert(QStringLiteral("pid"), h.pid);
        m.insert(QStringLiteral("name"), h.name);
        m.insert(QStringLiteral("imagePath"), h.imagePath);
        m.insert(QStringLiteral("sessionId"), h.sessionId);
        m.insert(QStringLiteral("restartable"), h.restartable);
        m.insert(QStringLiteral("source"), h.source);
        m.insert(QStringLiteral("heldPath"), h.heldPath);
        m.insert(QStringLiteral("critical"), h.critical);
        m.insert(QStringLiteral("self"), h.self);
        holders.append(m);
    }
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("note"), result.note);
    out.insert(QStringLiteral("timedOut"), result.timedOut);
    out.insert(QStringLiteral("holders"), holders);
    out.insert(QStringLiteral("path"), target.fullPath);
    out.insert(QStringLiteral("name"), target.name);
    out.insert(QStringLiteral("isDir"), target.isDir);
    return out;
}

int UnlockService::runSync(const QString &action, const QString &path, const QString &dest,
                           bool allowSystem, QString *message, bool destIsTarget)
{
    Target target;
    QString error;
    if (!makeTarget(path, action, allowSystem, &target, &error)) {
        if (message) *message = error;
        return kBadArguments;
    }
    if ((action == QStringLiteral("move") || action == QStringLiteral("rename"))
        && dest.trimmed().isEmpty()) {
        if (message)
            *message = action == QStringLiteral("move") ? QStringLiteral("缺少目标目录")
                                                        : QStringLiteral("缺少新名称");
        return kBadArguments;
    }
    Engine engine(nullptr);
    const OpResult result = engine.run(target, action, dest, allowSystem, destIsTarget);
    if (message) *message = result.message;
    return result.code;
}

int UnlockService::runScheduleSync(const QString &manifestPath, const QString &logPath,
                                   QString *error)
{
    QFile mf(manifestPath);
    if (!mf.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = QStringLiteral("读取清单失败");
        return 1;
    }
    QStringList logLines;
    int failures = 0;
    const QStringList lines = QString::fromUtf8(mf.readAll()).split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        const QStringList parts = line.split(QLatin1Char('\t'));
        if (parts.size() < 2) {
            ++failures;
            continue;
        }
        const QString kind = parts.at(0);
        const QString source = parts.at(1);
        const QString destination = parts.size() > 2 ? parts.at(2) : QString();
        DWORD err = 0;
        if (kind == QStringLiteral("D")) {
            if (!trySchedule(source, QString(), &err)) {
                logLines.append(QStringLiteral("排失败(删除) %1 => %2").arg(source, formatError(err)));
                ++failures;
            }
        } else if (kind == QStringLiteral("R")) {
            if (!trySchedule(source, destination, &err)) {
                logLines.append(QStringLiteral("排失败(改名) %1 => %2").arg(source, formatError(err)));
                ++failures;
            }
        } else {
            ++failures;
        }
    }
    logLines.append(failures == 0 ? QStringLiteral("已全部排入重启队列")
                                  : QStringLiteral("%1 项排入失败").arg(failures));
    if (!logPath.isEmpty()) {
        QFile lf(logPath);
        if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            lf.write(logLines.join(QLatin1Char('\n')).toUtf8());
    }
    if (error) *error = failures == 0 ? QString() : logLines.join(QLatin1Char('\n'));
    return failures == 0 ? 0 : 1;
}

// ---------------- QObject wrapper for QML ----------------

UnlockService::UnlockService(QObject *parent)
    : QObject(parent)
{
    removeLegacyUnlockContextMenu();
}

void UnlockService::setContextPath(const QString &path, const QString &actionHint,
                                   const QString &dest)
{
    m_contextPath = path;
    m_contextActionHint = actionHint;
    m_contextDest = dest.trimmed();
    const QString normalized = QDir::fromNativeSeparators(m_contextDest);
    m_contextDestIsTarget = actionHint == QStringLiteral("move") && !m_contextDest.isEmpty()
        && !QFileInfo(normalized).isDir()
        && !m_contextDest.endsWith(QLatin1Char('\\'))
        && !m_contextDest.endsWith(QLatin1Char('/'));
    emit changed();
}

void UnlockService::pickFile()
{
    emit pickerRequested(QStringLiteral("openFile"), QString(), QString(),
                         QStringLiteral("unlock.file"));
}

void UnlockService::pickFolder()
{
    emit pickerRequested(QStringLiteral("pickFolder"), QString(), QString(),
                         QStringLiteral("unlock.folder"));
}

void UnlockService::clearResult()
{
    m_lastMessage.clear();
    m_lastOk = false;
    m_error.clear();
    emit changed();
}

void UnlockService::cancel()
{
    m_cancel.store(true);
}

void UnlockService::scan(const QString &path)
{
    if (m_busy)
        return;
    m_busy = true;
    m_cancel.store(false);
    m_error.clear();
    m_note.clear();
    m_holders.clear();
    m_scanTimedOut = false;
    m_status = QStringLiteral("正在扫描占用进程…");
    emit changed();
    QThread *thread = QThread::create([this, path]() {
        const QVariantMap result = scanSync(path, 6000);
        QMetaObject::invokeMethod(this, [this, result]() {
            m_busy = false;
            m_scanTimedOut = result.value(QStringLiteral("timedOut")).toBool();
            m_note = result.value(QStringLiteral("note")).toString();
            m_scannedPath = result.value(QStringLiteral("path")).toString();
            m_scannedIsDir = result.value(QStringLiteral("isDir")).toBool();
            if (!result.value(QStringLiteral("ok")).toBool()) {
                m_error = result.value(QStringLiteral("error")).toString();
                m_status = QStringLiteral("扫描失败");
            } else {
                m_holders = result.value(QStringLiteral("holders")).toList();
                m_status = m_holders.isEmpty()
                    ? QStringLiteral("未发现占用进程")
                    : QStringLiteral("发现 %1 个占用进程").arg(m_holders.size());
            }
            emit changed();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void UnlockService::execute(const QString &action, const QString &path, const QString &dest,
                            bool allowSystem, bool destIsTarget)
{
    if (m_busy)
        return;
    m_busy = true;
    m_cancel.store(false);
    m_error.clear();
    m_lastMessage.clear();
    m_lastOk = false;
    m_status = QStringLiteral("正在处理…");
    emit changed();
    QThread *thread = QThread::create([this, action, path, dest, allowSystem, destIsTarget]() {
        QString message;
        const int code = runSync(action, path, dest, allowSystem, &message, destIsTarget);
        QMetaObject::invokeMethod(this, [this, code, message, action]() {
            m_busy = false;
            m_lastMessage = message;
            m_lastOk = (code == kOk || code == kScheduled);
            if (!m_lastOk)
                m_error = message;
            if (code == kOk) {
                if (action == QStringLiteral("delete")) {
                    m_holders.clear();
                    m_status = QStringLiteral("已删除");
                } else {
                    m_status = message;
                }
            } else if (code == kScheduled) {
                m_status = QStringLiteral("已排入重启队列");
            } else if (code == kCancelled) {
                m_status = QStringLiteral("已取消");
            } else {
                m_status = QStringLiteral("未完成");
            }
            emit changed();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}
