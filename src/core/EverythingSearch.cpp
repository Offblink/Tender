#include "core/EverythingSearch.h"

#include "core/SearchService.h"

#include <windows.h>
#include <shellapi.h>

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <cstring>
#include <string>

// Wire structures from the Everything IPC protocol (Everything 1.4.1+ / 1.5).
// Layout documented by voidtools' everything_ipc.h (MIT licensed).
namespace {

constexpr wchar_t kEverythingWindowClass[] = L"EVERYTHING_TASKBAR_NOTIFICATION";
constexpr wchar_t kReplyWindowClass[] = L"TenderEverythingReply";
constexpr DWORD kCopyDataQuery2W = 18;
constexpr DWORD kQueryFlagFolder = 0x00000001;      // EVERYTHING_IPC_FOLDER
constexpr DWORD kQueryRequestName = 0x00000001;     // NAME
constexpr DWORD kQueryRequestPath = 0x00000002;     // PATH
constexpr DWORD kSortNameAscending = 1;
constexpr DWORD kEverythingMaxResults = 80;
constexpr UINT kSendTimeoutMs = 250;
constexpr ULONGLONG kReplyWaitMs = 400;
constexpr int kDisplayLimit = 24;
constexpr int kList2HeaderSize = 20; // 5 packed DWORDs
constexpr int kList2ItemSize = 8;    // flags + data_offset

quint32 readU32(const char *base, int offset)
{
    quint32 value = 0;
    std::memcpy(&value, base + offset, sizeof(value));
    return value;
}

QString findEverythingExe()
{
    auto existing = [](const QString &path) {
        return !path.isEmpty() && QFileInfo::exists(path);
    };
    const QStringList roots = {
        qEnvironmentVariable("ProgramFiles"),
        qEnvironmentVariable("ProgramFiles(x86)"),
        qEnvironmentVariable("LocalAppData") + QStringLiteral("\\Programs"),
    };
    for (const QString &root : roots) {
        if (root.isEmpty())
            continue;
        const QString path = root + QStringLiteral("\\Everything\\Everything.exe");
        if (existing(path))
            return QDir::toNativeSeparators(path);
    }

    const wchar_t *keys[] = {
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Everything",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Everything",
    };
    for (const wchar_t *key : keys) {
        HKEY hkey = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &hkey) != ERROR_SUCCESS)
            continue;
        wchar_t buf[1024];
        DWORD size = sizeof(buf);
        DWORD type = 0;
        if (RegQueryValueExW(hkey, L"InstallLocation", nullptr, &type,
                             reinterpret_cast<LPBYTE>(buf), &size) == ERROR_SUCCESS
            && (type == REG_SZ || type == REG_EXPAND_SZ)) {
            QString loc = QString::fromWCharArray(buf).trimmed();
            if (loc.startsWith(QLatin1Char('"')) && loc.endsWith(QLatin1Char('"')))
                loc = loc.mid(1, loc.size() - 2);
            const QString path = loc + QStringLiteral("\\Everything.exe");
            if (existing(path)) {
                RegCloseKey(hkey);
                return QDir::toNativeSeparators(path);
            }
        }
        size = sizeof(buf);
        type = 0;
        if (RegQueryValueExW(hkey, L"DisplayIcon", nullptr, &type,
                             reinterpret_cast<LPBYTE>(buf), &size) == ERROR_SUCCESS
            && (type == REG_SZ || type == REG_EXPAND_SZ)) {
            QString icon = QString::fromWCharArray(buf).trimmed();
            if (icon.startsWith(QLatin1Char('"')) && icon.endsWith(QLatin1Char('"')))
                icon = icon.mid(1, icon.size() - 2);
            if (existing(icon)) {
                RegCloseKey(hkey);
                return QDir::toNativeSeparators(icon);
            }
        }
        RegCloseKey(hkey);
    }
    return {};
}

bool waitForEverythingReady(HWND hwnd, int timeoutMs, const std::atomic<bool> &stop)
{
    // EVERYTHING_IPC_IS_DB_LOADED = 401, sent as WM_USER with wParam = command.
    const ULONGLONG deadline = GetTickCount64() + quint64(timeoutMs);
    for (;;) {
        if (stop.load())
            return false;
        DWORD_PTR result = 0;
        const LRESULT ok = SendMessageTimeoutW(hwnd, WM_USER, 401, 0,
                                               SMTO_NORMAL | SMTO_ABORTIFHUNG, 400, &result);
        if (ok) {
            if (result != 0)
                return true;
        } else {
            // Older Everything without DB_LOADED or a hung window: let the query decide.
            return true;
        }
        if (GetTickCount64() >= deadline)
            return false;
        Sleep(80);
    }
}

} // namespace

struct EverythingSearch::ReplyContext {
    quint32 replyId = 0;
    QByteArray data;
    bool gotReply = false;
};

EverythingSearch::EverythingSearch(QObject *parent)
    : QObject(parent)
{
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(120);
    connect(m_debounce, &QTimer::timeout, this, &EverythingSearch::dispatchPending);
    m_worker = std::thread([this]() { workerMain(); });
}

EverythingSearch::~EverythingSearch()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
        m_hasPending = false;
    }
    m_cv.notify_all();
    if (m_worker.joinable())
        m_worker.join();
}

void EverythingSearch::searchFiles(const QString &query)
{
    const QString trimmed = query.trimmed();
    ++m_latestId;
    m_debounce->stop();

    if (trimmed.isEmpty()) {
        m_pendingQuery.clear();
        const bool hadResults = !m_results.isEmpty();
        const bool wasBusy = m_busy;
        const bool hadStatus = !m_status.isEmpty();
        m_results.clear();
        m_busy = false;
        m_status.clear();
        if (hadResults)
            emit resultsChanged();
        if (wasBusy || hadStatus)
            emit stateChanged();
        return;
    }

    m_pendingQuery = trimmed;
    const bool hadResults = !m_results.isEmpty();
    m_results.clear();
    m_busy = true;
    m_status.clear();
    if (hadResults)
        emit resultsChanged();
    emit stateChanged();
    m_debounce->start();
}

QByteArray EverythingSearch::buildQueryPacket(quintptr replyHwnd, quint32 replyId,
                                              const QString &query, int maxResults)
{
    const int units = query.size(); // UTF-16 code units
    QByteArray packet(28 + (units + 1) * 2, Qt::Uninitialized);
    char *p = packet.data();
    auto put32 = [&](int offset, quint32 value) {
        std::memcpy(p + offset, &value, sizeof(value));
    };
    put32(0, quint32(replyHwnd));
    put32(4, replyId);
    put32(8, 0); // search_flags
    put32(12, 0); // offset
    put32(16, quint32(maxResults));
    put32(20, kQueryRequestName | kQueryRequestPath);
    put32(24, kSortNameAscending);
    if (units > 0)
        std::memcpy(p + 28, query.utf16(), size_t(units) * 2);
    p[28 + units * 2] = 0;
    p[28 + units * 2 + 1] = 0;
    return packet;
}

QVector<FileSearchEntry> EverythingSearch::parseList2(const QByteArray &buffer)
{
    QVector<FileSearchEntry> out;
    const char *base = buffer.constData();
    const int size = buffer.size();
    if (size < kList2HeaderSize)
        return out;

    const quint32 numItems = readU32(base, 4);
    const quint32 requestFlags = readU32(base, 12);
    if (numItems > 200000u)
        return out;
    const qint64 itemsEnd = kList2HeaderSize + qint64(numItems) * kList2ItemSize;
    if (itemsEnd > size)
        return out;
    if ((requestFlags & (kQueryRequestName | kQueryRequestPath))
        != (kQueryRequestName | kQueryRequestPath))
        return out;

    out.reserve(int(numItems));
    for (quint32 i = 0; i < numItems; ++i) {
        const int itemOffset = kList2HeaderSize + int(i) * kList2ItemSize;
        const quint32 flags = readU32(base, itemOffset);
        const quint32 dataOffset = readU32(base, itemOffset + 4);
        if (dataOffset + 8u > quint32(size))
            continue;

        int p = int(dataOffset);
        auto readString = [&](QString &text) -> bool {
            if (p + 4 > size)
                return false;
            const quint32 len = readU32(base, p);
            p += 4;
            if (len > (1u << 20) || qint64(p) + qint64(len) * 2 + 2 > size)
                return false;
            text = QString::fromUtf16(reinterpret_cast<const char16_t *>(base + p), int(len));
            p += int(len) * 2 + 2;
            return true;
        };

        FileSearchEntry entry;
        if (!readString(entry.name) || !readString(entry.parent))
            continue;
        if (entry.name.isEmpty())
            continue;
        if (flags & kQueryFlagFolder)
            entry.isDir = true;
        if (entry.parent.isEmpty() || entry.parent.compare(entry.name, Qt::CaseInsensitive) == 0)
            entry.fullPath = entry.name;
        else if (entry.parent.endsWith(QLatin1Char('\\')))
            entry.fullPath = entry.parent + entry.name;
        else
            entry.fullPath = entry.parent + QLatin1Char('\\') + entry.name;
        out.push_back(entry);
    }
    return out;
}

QVector<FileSearchEntry> EverythingSearch::rankResults(const QVector<FileSearchEntry> &entries,
                                                       const QString &query, int limit)
{
    struct Row {
        FileSearchEntry entry;
        int score;
        int order;
    };
    QVector<Row> rows;
    rows.reserve(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        int score = SearchService::score(entries.at(i).name, QString(), query);
        if (score < 0)
            score = 8; // Everything matched via multi-term/other syntax; keep it after name/pinyin hits.
        rows.push_back({entries.at(i), score, i});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.score != b.score)
            return a.score < b.score;
        const int cmp = QString::localeAwareCompare(a.entry.name, b.entry.name);
        if (cmp != 0)
            return cmp < 0;
        return a.order < b.order;
    });
    if (limit > 0 && rows.size() > limit)
        rows.resize(limit);
    QVector<FileSearchEntry> out;
    out.reserve(rows.size());
    for (const Row &row : rows)
        out.push_back(row.entry);
    return out;
}

LRESULT CALLBACK EverythingSearch::replyWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_COPYDATA) {
        auto *cds = reinterpret_cast<COPYDATASTRUCT *>(lParam);
        auto *ctx = reinterpret_cast<ReplyContext *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (ctx && cds && cds->dwData == ctx->replyId && cds->lpData && cds->cbData > 0) {
            ctx->data = QByteArray(static_cast<const char *>(cds->lpData), int(cds->cbData));
            ctx->gotReply = true;
            return TRUE;
        }
        return FALSE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void EverythingSearch::workerMain()
{
    static std::once_flag classOnce;
    std::call_once(classOnce, []() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &EverythingSearch::replyWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kReplyWindowClass;
        RegisterClassExW(&wc);
    });

    HWND replyHwnd = CreateWindowExW(0, kReplyWindowClass, L"", WS_POPUP, 0, 0, 0, 0,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (replyHwnd)
        ChangeWindowMessageFilterEx(replyHwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);

    ReplyContext ctx;
    if (replyHwnd)
        SetWindowLongPtrW(replyHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&ctx));

    for (;;) {
        WorkerRequest request;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [this]() { return m_stop || m_hasPending; });
            if (m_stop)
                break;
            request = m_pending;
            m_hasPending = false;
        }
        if (!replyHwnd) {
            submitResult(request.id, request.query, {}, QueryStatus::Unavailable);
            continue;
        }
        runQuery(replyHwnd, ctx, request.id, request.query);
    }

    if (replyHwnd)
        DestroyWindow(replyHwnd);
}

void EverythingSearch::runQuery(void *replyHwndPtr, ReplyContext &ctx, quint64 id,
                                const QString &query)
{
    HWND replyHwnd = static_cast<HWND>(replyHwndPtr);
    HWND everythingHwnd = FindWindowW(kEverythingWindowClass, nullptr);
    bool launched = false;
    if (!everythingHwnd) {
        const ULONGLONG now = GetTickCount64();
        if (m_lastLaunchTick == 0 || now - m_lastLaunchTick >= 8000) {
            const QString exe = findEverythingExe();
            if (!exe.isEmpty()) {
                m_lastLaunchTick = now;
                const std::wstring path = exe.toStdWString();
                const std::wstring args = QStringLiteral("-startup").toStdWString();
                // -startup keeps Everything tray-only so it never steals focus from Tender.
                ShellExecuteW(nullptr, L"open", path.c_str(), args.c_str(), nullptr, SW_HIDE);
                launched = true;
            }
        }
        if (launched) {
            const ULONGLONG deadline = GetTickCount64() + 4000;
            while (!m_stop.load() && GetTickCount64() < deadline) {
                everythingHwnd = FindWindowW(kEverythingWindowClass, nullptr);
                if (everythingHwnd)
                    break;
                Sleep(50);
            }
        }
        if (!everythingHwnd) {
            submitResult(id, query, {}, QueryStatus::Unavailable);
            return;
        }
    }

    if (!waitForEverythingReady(everythingHwnd, launched ? 10000 : 1200, m_stop)) {
        submitResult(id, query, {}, QueryStatus::Busy);
        return;
    }

    auto makeReplyId = [ID = id](int attempt) -> quint32 {
        quint32 rid = 0x57470000u | static_cast<quint32>(((ID << 1) + quint64(attempt)) & 0x7FFFu);
        return rid ? rid : 1u;
    };

    auto queryOnce = [&](const QString &text, int maxResults, quint32 replyId,
                         QByteArray &data) -> bool {
        ctx.replyId = replyId;
        ctx.gotReply = false;
        ctx.data.clear();

        QByteArray packet = buildQueryPacket(reinterpret_cast<quintptr>(replyHwnd), replyId,
                                             text, maxResults);
        COPYDATASTRUCT cds{};
        cds.dwData = kCopyDataQuery2W;
        cds.cbData = DWORD(packet.size());
        cds.lpData = packet.data();

        DWORD_PTR sendResult = 0;
        const LRESULT sent = SendMessageTimeoutW(
            everythingHwnd, WM_COPYDATA, reinterpret_cast<WPARAM>(replyHwnd),
            reinterpret_cast<LPARAM>(&cds), SMTO_NORMAL | SMTO_ABORTIFHUNG, kSendTimeoutMs,
            &sendResult);
        if (!sent)
            return false;

        const ULONGLONG deadline = GetTickCount64() + kReplyWaitMs;
        while (!m_stop.load()) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (ctx.gotReply) {
                data = ctx.data;
                return true;
            }
            const ULONGLONG now = GetTickCount64();
            if (now >= deadline)
                break;
            const DWORD waitMs = DWORD(std::min<ULONGLONG>(deadline - now, 20));
            MsgWaitForMultipleObjectsEx(0, nullptr, waitMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        return false;
    };

    // Phase 1: wildcard prefix query so strong "starts with" matches are not
    // drowned out by Everything's alphabetical truncation on broad queries.
    QString prefixQuery = query;
    prefixQuery.append(QLatin1Char('*'));
    QByteArray prefixData;
    if (!queryOnce(prefixQuery, 32, makeReplyId(0), prefixData)) {
        submitResult(id, query, {}, QueryStatus::Busy);
        return;
    }
    QVector<FileSearchEntry> merged = parseList2(prefixData);

    // Phase 2: general substring/AND query, merged without duplicates.
    QByteArray generalData;
    if (queryOnce(query, int(kEverythingMaxResults), makeReplyId(1), generalData)) {
        const QVector<FileSearchEntry> general = parseList2(generalData);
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
    }
    submitResult(id, query, merged, QueryStatus::Ok);
}

void EverythingSearch::submitResult(quint64 id, const QString &query,
                                    const QVector<FileSearchEntry> &entries, QueryStatus status)
{
    QMetaObject::invokeMethod(
        this,
        [this, id, query, entries, status]() { applyResult(id, query, entries, status); },
        Qt::QueuedConnection);
}

void EverythingSearch::applyResult(quint64 id, const QString &query,
                                   const QVector<FileSearchEntry> &entries, QueryStatus status)
{
    if (id != m_latestId || query != m_pendingQuery)
        return;

    m_busy = false;
    if (status == QueryStatus::Ok) {
        m_available = true;
        m_status.clear();
        const QVector<FileSearchEntry> ranked = rankResults(entries, query, kDisplayLimit);
        QVariantList rows;
        rows.reserve(ranked.size());
        for (const FileSearchEntry &entry : ranked) {
            QVariantMap map;
            map.insert(QStringLiteral("name"), entry.name);
            map.insert(QStringLiteral("parent"), entry.parent);
            map.insert(QStringLiteral("fullPath"), entry.fullPath);
            map.insert(QStringLiteral("isDir"), entry.isDir);
            rows.push_back(map);
        }
        m_results = rows;
    } else {
        m_results.clear();
        if (status == QueryStatus::Unavailable) {
            m_available = false;
            m_status = QStringLiteral("未检测到 Everything，无法搜索本机文件");
        } else {
            m_available = true;
            m_status = QStringLiteral("Everything 索引正忙，稍后再试");
        }
    }
    emit resultsChanged();
    emit stateChanged();
}

void EverythingSearch::dispatchPending()
{
    if (m_pendingQuery.isEmpty())
        return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stop)
            return;
        m_pending = WorkerRequest{m_latestId, m_pendingQuery};
        m_hasPending = true;
    }
    m_cv.notify_one();
}
