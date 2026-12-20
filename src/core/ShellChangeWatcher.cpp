#include "core/ShellChangeWatcher.h"

#include <QDir>

#include <objbase.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <knownfolders.h>

namespace {

constexpr wchar_t kShellChangeClass[] = L"TenderShellChangeNotifyWindow";

} // namespace

ShellChangeWatcher::ShellChangeWatcher(QObject *parent)
    : QObject(parent)
{
    // A shell rename broadcasts SHCNE_RENAMEFOLDER plus SHCNE_RMDIR for the
    // old path (sometimes in either order). Hold removals briefly so a rename
    // can cancel them and the FileWindow follows the new path instead of
    // relocating to the fallback folder.
    m_removeTimer.setSingleShot(true);
    m_removeTimer.setInterval(200);
    connect(&m_removeTimer, &QTimer::timeout, this, &ShellChangeWatcher::flushPendingRemoved);
}

ShellChangeWatcher::~ShellChangeWatcher()
{
    stop();
}

void ShellChangeWatcher::flushPendingRemoved()
{
    const QHash<QString, QString> pending = m_pendingRemoved;
    m_pendingRemoved.clear();
    for (auto it = pending.constBegin(); it != pending.constEnd(); ++it)
        emit pathRemoved(it.value());
}

QString ShellChangeWatcher::pidlToPath(const void *pidl)
{
    if (!pidl)
        return {};
    auto absolute = reinterpret_cast<PCIDLIST_ABSOLUTE>(pidl);
    wchar_t buffer[MAX_PATH * 4] = {};
    if (SHGetPathFromIDListW(absolute, buffer)) {
        const QString text = QString::fromWCharArray(buffer);
        if (!text.isEmpty())
            return QDir::cleanPath(QDir::toNativeSeparators(text));
    }
    PWSTR name = nullptr;
    if (SUCCEEDED(SHGetNameFromIDList(absolute, SIGDN_FILESYSPATH, &name)) && name) {
        const QString text = QString::fromWCharArray(name);
        CoTaskMemFree(name);
        if (!text.isEmpty())
            return QDir::cleanPath(QDir::toNativeSeparators(text));
    }
    return {};
}

void ShellChangeWatcher::parseNotification(quintptr wParam, const void *lParam,
                                           QString *oldPath, QString *newPath, bool *removed)
{
    if (oldPath)
        oldPath->clear();
    if (newPath)
        newPath->clear();
    if (removed)
        *removed = false;
    if (!lParam)
        return;
    const LONG event = static_cast<LONG>(wParam);
    // SHCNRF_ShellLevel/InterruptLevel delivery passes lParam as a pointer to
    // an array of PIDL pointers (verified live: two 8-byte pointers for
    // rename, one + NULL for remove).
    const void *const *pidls = reinterpret_cast<const void *const *>(lParam);
    if (event & (SHCNE_RENAMEITEM | SHCNE_RENAMEFOLDER)) {
        if (oldPath)
            *oldPath = pidlToPath(pidls ? pidls[0] : nullptr);
        if (newPath)
            *newPath = pidlToPath(pidls ? pidls[1] : nullptr);
        return;
    }
    if (event & (SHCNE_RMDIR | SHCNE_DELETE)) {
        if (removed)
            *removed = true;
        if (oldPath)
            *oldPath = pidlToPath(pidls ? pidls[0] : nullptr);
    }
}

void ShellChangeWatcher::start()
{
    if (m_hwnd)
        return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &ShellChangeWatcher::wndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kShellChangeClass;
    RegisterClassExW(&wc);
    m_hwnd = CreateWindowExW(0, kShellChangeClass, L"", 0, 0, 0, 0, 0,
                             nullptr, nullptr, wc.hInstance, this);
    if (!m_hwnd)
        return;
    // SHChangeNotifyRegister wants an application message (WM_APP range).
    m_msg = WM_APP + 0x123;
    QVector<PIDLIST_ABSOLUTE> roots;
    auto addRoot = [&roots](const QString &path) {
        if (path.isEmpty())
            return;
        const QString native = QDir::toNativeSeparators(path);
        PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(native.toStdWString().c_str());
        if (pidl)
            roots.append(pidl);
    };
    {
        wchar_t drives[512]{};
        const DWORD len = GetLogicalDriveStringsW(static_cast<DWORD>(std::size(drives) - 1), drives);
        if (len > 0) {
            for (const wchar_t *p = drives; *p; p += wcslen(p) + 1)
                addRoot(QString::fromWCharArray(p));
        }
    }
    PIDLIST_ABSOLUTE desktop = nullptr;
    if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_Desktop, 0, nullptr, &desktop)) && desktop)
        roots.append(desktop);
    SHChangeNotifyEntry entries[32]{};
    int count = 0;
    for (PIDLIST_ABSOLUTE root : roots) {
        if (count >= 32)
            break;
        entries[count].pidl = root;
        entries[count].fRecursive = TRUE;
        ++count;
    }
    if (count > 0) {
        const LONG events = SHCNE_RENAMEITEM | SHCNE_RENAMEFOLDER | SHCNE_RMDIR | SHCNE_DELETE;
        const int sources = SHCNRF_InterruptLevel | SHCNRF_ShellLevel | SHCNRF_RecursiveInterrupt;
        m_reg = SHChangeNotifyRegister(m_hwnd, sources, events, m_msg, count, entries);
    }
    for (PIDLIST_ABSOLUTE root : roots)
        CoTaskMemFree(root);
    if (!m_reg) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

void ShellChangeWatcher::stop()
{
    if (m_reg) {
        SHChangeNotifyDeregister(m_reg);
        m_reg = 0;
    }
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_msg = 0;
    m_removeTimer.stop();
    m_pendingRemoved.clear();
}

LRESULT CALLBACK ShellChangeWatcher::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    auto *self = reinterpret_cast<ShellChangeWatcher *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && self->m_msg != 0 && msg == self->m_msg) {
        // Shell delivery: wParam points to an array of PIDL pointers, lParam
        // carries the SHCNE_* event id (verified live).
        QString oldPath;
        QString newPath;
        bool removed = false;
        parseNotification(static_cast<quintptr>(lParam),
                          reinterpret_cast<const void *>(wParam),
                          &oldPath, &newPath, &removed);
        if (!oldPath.isEmpty()) {
            if (!newPath.isEmpty()
                && newPath.compare(oldPath, Qt::CaseInsensitive) != 0) {
                self->m_pendingRemoved.remove(oldPath.toLower());
                emit self->pathRenamed(oldPath, newPath);
            } else if (removed || newPath.isEmpty()) {
                self->m_pendingRemoved.insert(oldPath.toLower(), oldPath);
                self->m_removeTimer.start();
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
