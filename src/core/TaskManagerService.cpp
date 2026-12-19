#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include "core/TaskManagerService.h"

#include "core/IconProvider.h"
#include "core/Win32Util.h"

#include <QFileInfo>
#include <QSet>
#include <QVariantMap>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace {

quint64 fileTimeValue(const FILETIME &ft)
{
    ULARGE_INTEGER value{};
    value.LowPart = ft.dwLowDateTime;
    value.HighPart = ft.dwHighDateTime;
    return value.QuadPart;
}

HANDLE openProcessForQuery(DWORD pid)
{
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!handle)
        handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    return handle;
}

QVector<DWORD> collectDescendants(DWORD rootPid)
{
    QVector<DWORD> result;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return result;

    QHash<DWORD, QVector<DWORD>> children;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            const DWORD pid = entry.th32ProcessID;
            const DWORD ppid = entry.th32ParentProcessID;
            if (pid != 0 && ppid != 0 && pid != ppid)
                children[ppid].push_back(pid);
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);

    QSet<DWORD> seen;
    seen.insert(rootPid);
    QVector<DWORD> stack;
    const QVector<DWORD> direct = children.value(rootPid);
    for (DWORD child : direct) {
        if (!seen.contains(child)) {
            seen.insert(child);
            stack.push_back(child);
        }
    }
    while (!stack.isEmpty()) {
        const DWORD pid = stack.takeLast();
        result.push_back(pid);
        const QVector<DWORD> nested = children.value(pid);
        for (DWORD child : nested) {
            if (!seen.contains(child)) {
                seen.insert(child);
                stack.push_back(child);
            }
        }
    }
    return result;
}

} // namespace

TaskManagerService::TaskManagerService(IconStore *icons, QObject *parent)
    : QObject(parent)
    , m_icons(icons)
{
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &TaskManagerService::refresh);
}

void TaskManagerService::setError(const QString &message)
{
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

QString TaskManagerService::iconKeyForExe(const QString &exe)
{
    if (!m_icons || exe.isEmpty())
        return {};
    const QString cacheKey = exe.toLower();
    const auto it = m_iconKeys.constFind(cacheKey);
    if (it != m_iconKeys.constEnd())
        return it.value();
    const QString key = QStringLiteral("tm2_%1").arg(qHash(cacheKey), 0, 16);
    const QImage image = winutil::exeIcon(exe, 256);
    if (image.isNull()) {
        m_iconKeys.insert(cacheKey, QString());
        return {};
    }
    m_icons->setImage(key, image);
    m_iconKeys.insert(cacheKey, key);
    return key;
}

void TaskManagerService::setActive(bool active)
{
    if (m_active == active) {
        if (active)
            refresh();
        return;
    }
    m_active = active;
    if (active) {
        m_havePrevSystem = false;
        m_prevProcTimes.clear();
        setError(QString());
        refresh();
        m_timer.start();
    } else {
        m_timer.stop();
        m_havePrevSystem = false;
        m_prevProcTimes.clear();
    }
}

void TaskManagerService::refresh()
{
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        m_memoryTotalMb = int(memory.ullTotalPhys / (1024ULL * 1024ULL));
        m_memoryUsedMb = int((memory.ullTotalPhys - memory.ullAvailPhys) / (1024ULL * 1024ULL));
    }

    FILETIME idleFt{}, kernelFt{}, userFt{};
    quint64 systemDelta = 0;
    int systemCpu = 0;
    if (GetSystemTimes(&idleFt, &kernelFt, &userFt)) {
        const quint64 idle = fileTimeValue(idleFt);
        const quint64 kernel = fileTimeValue(kernelFt);
        const quint64 user = fileTimeValue(userFt);
        if (m_havePrevSystem) {
            const quint64 dIdle = idle >= m_prevSystemIdle ? idle - m_prevSystemIdle : 0;
            const quint64 dKernel = kernel >= m_prevSystemKernel ? kernel - m_prevSystemKernel : 0;
            const quint64 dUser = user >= m_prevSystemUser ? user - m_prevSystemUser : 0;
            systemDelta = dKernel + dUser;
            if (systemDelta > 0) {
                const quint64 busy = systemDelta > dIdle ? systemDelta - dIdle : 0;
                systemCpu = qBound(0, int(busy * 100 / systemDelta), 100);
            }
        }
        m_prevSystemIdle = idle;
        m_prevSystemKernel = kernel;
        m_prevSystemUser = user;
        m_havePrevSystem = true;
    }

    struct Row {
        int pid = 0;
        int parentPid = 0;
        QString name;
        QString iconKey;
        double cpu = 0.0;
        int memoryMb = 0;
    };
    QVector<Row> rows;
    QHash<quint32, ProcSample> nextSamples;

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        setError(QStringLiteral("无法枚举进程（错误 %1）").arg(GetLastError()));
    } else {
        const DWORD selfPid = GetCurrentProcessId();
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (Process32FirstW(snapshot, &entry)) {
            do {
                const DWORD pid = entry.th32ProcessID;
                if (pid == 0)
                    continue;
                const QString processName = QString::fromWCharArray(entry.szExeFile).toLower();
                if (pid == selfPid || processName == QStringLiteral("tender.exe")
                    || processName == QStringLiteral("tongque.exe"))
                    continue;

                QString exePath;
                quint64 kernelTime = 0;
                quint64 userTime = 0;
                quint64 workingSet = 0;
                bool hasTimes = false;

                HANDLE process = openProcessForQuery(pid);
                if (process) {
                    wchar_t pathBuf[MAX_PATH * 4]{};
                    DWORD pathSize = static_cast<DWORD>(std::size(pathBuf));
                    if (QueryFullProcessImageNameW(process, 0, pathBuf, &pathSize))
                        exePath = QString::fromWCharArray(pathBuf, static_cast<int>(pathSize));

                    FILETIME creation{}, exit{}, kernel{}, user{};
                    if (GetProcessTimes(process, &creation, &exit, &kernel, &user)) {
                        kernelTime = fileTimeValue(kernel);
                        userTime = fileTimeValue(user);
                        hasTimes = true;
                    }

                    PROCESS_MEMORY_COUNTERS_EX counters{};
                    counters.cb = sizeof(counters);
                    if (K32GetProcessMemoryInfo(
                            process,
                            reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                            sizeof(counters))) {
                        workingSet = counters.WorkingSetSize;
                    }
                    CloseHandle(process);
                }

                QString name = QString::fromWCharArray(entry.szExeFile);
                if (!exePath.isEmpty()) {
                    const QString fileName = QFileInfo(exePath).fileName();
                    if (!fileName.isEmpty())
                        name = fileName;
                }
                if (name.isEmpty())
                    name = QStringLiteral("PID %1").arg(pid);

                double cpu = 0.0;
                const auto prev = m_prevProcTimes.constFind(pid);
                if (hasTimes && m_havePrevSystem && systemDelta > 0
                    && prev != m_prevProcTimes.constEnd()) {
                    const quint64 now = kernelTime + userTime;
                    const quint64 before = prev->kernel + prev->user;
                    if (now >= before) {
                        const double pct = double(now - before) * 100.0 / double(systemDelta);
                        cpu = std::round(qBound(0.0, pct, 100.0) * 10.0) / 10.0;
                    }
                }
                if (hasTimes)
                    nextSamples.insert(pid, ProcSample{kernelTime, userTime});

                Row row;
                row.pid = int(pid);
                row.parentPid = int(entry.th32ParentProcessID);
                row.name = name;
                row.iconKey = iconKeyForExe(exePath);
                row.cpu = cpu;
                row.memoryMb = int((workingSet + 512ULL * 1024ULL) / (1024ULL * 1024ULL));
                rows.push_back(row);
            } while (Process32NextW(snapshot, &entry));
        }
        CloseHandle(snapshot);
    }

    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.cpu != b.cpu)
            return a.cpu > b.cpu;
        if (a.memoryMb != b.memoryMb)
            return a.memoryMb > b.memoryMb;
        const int cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        if (cmp != 0)
            return cmp < 0;
        return a.pid < b.pid;
    });

    QVariantList tasks;
    tasks.reserve(rows.size());
    for (const Row &row : rows) {
        QVariantMap map;
        map.insert(QStringLiteral("pid"), row.pid);
        map.insert(QStringLiteral("parentPid"), row.parentPid);
        map.insert(QStringLiteral("name"), row.name);
        map.insert(QStringLiteral("iconKey"), row.iconKey);
        map.insert(QStringLiteral("cpu"), row.cpu);
        map.insert(QStringLiteral("memoryMb"), row.memoryMb);
        tasks.push_back(map);
    }

    m_tasks = tasks;
    m_systemCpuPercent = systemCpu;
    m_prevProcTimes = nextSamples;
    emit tasksChanged();
}

bool TaskManagerService::endTask(int pid)
{
    setError(QString());
    if (pid <= 0) {
        setError(QStringLiteral("无效的进程 ID"));
        return false;
    }
    if (pid == int(GetCurrentProcessId())) {
        setError(QStringLiteral("不能结束 Tender 本身"));
        return false;
    }
    {
        HANDLE probe = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                   static_cast<DWORD>(pid));
        if (probe) {
            wchar_t buf[MAX_PATH * 4]{};
            DWORD len = static_cast<DWORD>(std::size(buf));
            const bool named = QueryFullProcessImageNameW(probe, 0, buf, &len);
            CloseHandle(probe);
            if (named) {
                const QString base =
                    QFileInfo(QString::fromWCharArray(buf, static_cast<int>(len))).fileName().toLower();
                if (base == QStringLiteral("tender.exe") || base == QStringLiteral("tongque.exe")) {
                    setError(QStringLiteral("不能结束 Tender 或铜雀进程"));
                    return false;
                }
            }
        }
    }

    const QVector<DWORD> descendants = collectDescendants(static_cast<DWORD>(pid));

    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!process) {
        const DWORD code = GetLastError();
        if (code == ERROR_ACCESS_DENIED) {
            setError(QStringLiteral("拒绝访问（系统保护或需要管理员权限）"));
        } else {
            setError(QStringLiteral("无法打开进程（错误 %1）").arg(code));
        }
        return false;
    }

    const BOOL ok = TerminateProcess(process, 1);
    const DWORD code = ok ? 0 : GetLastError();
    CloseHandle(process);
    if (!ok) {
        if (code == ERROR_ACCESS_DENIED)
            setError(QStringLiteral("拒绝访问（系统保护或需要管理员权限）"));
        else
            setError(QStringLiteral("结束进程失败（错误 %1）").arg(code));
        return false;
    }

    int failedChildren = 0;
    for (DWORD child : descendants) {
        if (child == GetCurrentProcessId())
            continue;
        HANDLE childHandle = OpenProcess(PROCESS_TERMINATE, FALSE, child);
        if (!childHandle) {
            ++failedChildren;
            continue;
        }
        if (!TerminateProcess(childHandle, 1))
            ++failedChildren;
        CloseHandle(childHandle);
    }
    if (failedChildren > 0) {
        setError(QStringLiteral("已结束主进程，但有 %1 个子进程无法结束（拒绝访问）")
                     .arg(failedChildren));
    }

    if (m_active)
        refresh();
    return true;
}
