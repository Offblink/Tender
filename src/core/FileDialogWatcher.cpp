#include "core/FileDialogWatcher.h"

#include <QDateTime>
#include <QDir>
#include <QList>
#include <QStringList>

#include <vector>

namespace {

constexpr UINT kIdOk = 1;
constexpr UINT kIdCancel = 2;
constexpr int kEditOpen = 1148;   // IFileOpenDialog / GetOpenFileName
constexpr int kEditSave = 1001;   // IFileSaveDialog
constexpr int kEditFolder = 1152; // FOS_PICKFOLDERS
constexpr int kFilterComboOpen = 1136;

DWORD tokenIntegrityRid(HANDLE process)
{
    HANDLE token = nullptr;
    DWORD rid = 0;
    if (!process || !OpenProcessToken(process, TOKEN_QUERY, &token))
        return 0;
    DWORD size = 0;
    GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
    if (size > 0) {
        std::vector<BYTE> buffer(size);
        if (GetTokenInformation(token, TokenIntegrityLevel, buffer.data(), size, &size)) {
            const auto *tml = reinterpret_cast<const TOKEN_MANDATORY_LABEL *>(buffer.data());
            if (tml->Label.Sid) {
                const UCHAR count = *GetSidSubAuthorityCount(tml->Label.Sid);
                if (count > 0)
                    rid = *GetSidSubAuthority(tml->Label.Sid, count - 1);
            }
        }
    }
    CloseHandle(token);
    return rid;
}

} // namespace

FileDialogWatcher *FileDialogWatcher::s_active = nullptr;

FileDialogWatcher::FileDialogWatcher(QObject *parent)
    : QObject(parent)
{
    m_pollTimer.setInterval(10);
    connect(&m_pollTimer, &QTimer::timeout, this, &FileDialogWatcher::pollPending);
}

FileDialogWatcher::~FileDialogWatcher()
{
    stop();
}

void FileDialogWatcher::start()
{
    if (m_hook)
        return;
    s_active = this;
    m_hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE, nullptr,
                             &FileDialogWatcher::winEventProc, 0, 0,
                             WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!m_hook && s_active == this)
        s_active = nullptr;
}

void FileDialogWatcher::stop()
{
    if (m_hook) {
        UnhookWinEvent(m_hook);
        m_hook = nullptr;
    }
    if (s_active == this)
        s_active = nullptr;
    m_pollTimer.stop();
    m_pending.clear();
    m_tracked.clear();
    m_ignored.clear();
}

void FileDialogWatcher::ensurePollTimer()
{
    if (!m_hook)
        return;
    if (!m_pollTimer.isActive())
        m_pollTimer.start(10);
    else if (!m_pending.isEmpty() && m_pollTimer.interval() != 10)
        m_pollTimer.start(10);
}

void CALLBACK FileDialogWatcher::winEventProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject,
                                              LONG idChild, DWORD, DWORD)
{
    Q_UNUSED(idObject);
    Q_UNUSED(idChild);
    FileDialogWatcher *self = s_active;
    if (!self || !hwnd)
        return;
    self->onWinEvent(event, hwnd);
}

void FileDialogWatcher::onWinEvent(DWORD event, HWND hwnd)
{
    if (!hwnd)
        return;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid || pid == GetCurrentProcessId())
        return;
    const quintptr key = reinterpret_cast<quintptr>(hwnd);

    if (event == EVENT_OBJECT_DESTROY) {
        m_pending.remove(key);
        m_ignored.remove(key);
        if (m_tracked.remove(key))
            emit dialogGone(key);
        return;
    }
    if (event != EVENT_OBJECT_CREATE && event != EVENT_OBJECT_SHOW)
        return;

    if (m_tracked.contains(key)) {
        if (event == EVENT_OBJECT_SHOW)
            onDialogShown(key);
        return;
    }
    if (m_ignored.contains(key))
        return;

    wchar_t cls[32] = {};
    const int n = GetClassNameW(hwnd, cls, 32);
    const bool isDialogClass = (n > 0 && wcscmp(cls, L"#32770") == 0);
    const bool topLevel = (GetAncestor(hwnd, GA_ROOT) == hwnd);

    if (isDialogClass && topLevel) {
        if (event == EVENT_OBJECT_CREATE) {
            if (!m_pending.contains(key))
                addCandidate(hwnd);
        } else { // SHOW
            auto it = m_pending.find(key);
            if (it != m_pending.end()) {
                if (!classify(key)) {
                    // It became visible before we could identify it as a
                    // takeover target: never cover a dialog late.
                    m_pending.remove(key);
                    m_ignored.insert(key);
                }
            }
        }
        return;
    }

    // Child window event: the pending dialog's controls are being created.
    if (m_pending.isEmpty())
        return;
    const HWND root = GetAncestor(hwnd, GA_ROOT);
    if (!root)
        return;
    const quintptr rootKey = reinterpret_cast<quintptr>(root);
    if (m_pending.contains(rootKey))
        classify(rootKey);
}

bool FileDialogWatcher::processAccessible(DWORD pid)
{
    const DWORD ours = tokenIntegrityRid(GetCurrentProcess());
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h)
        return false;
    const DWORD theirs = tokenIntegrityRid(h);
    CloseHandle(h);
    if (theirs == 0)
        return false;
    // Higher-integrity (elevated) processes reject our UIPI-blocked messages.
    return theirs <= ours;
}

void FileDialogWatcher::addCandidate(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    const quintptr key = reinterpret_cast<quintptr>(hwnd);
    if (!pid || pid == GetCurrentProcessId() || !processAccessible(pid))
        return;
    Candidate c;
    c.hwnd = key;
    c.pid = pid;
    c.createdAt = QDateTime::currentMSecsSinceEpoch();
    m_pending.insert(key, c);
    ensurePollTimer();
    classify(key);
}

QString FileDialogWatcher::readControlText(HWND hwnd, UINT timeoutMs)
{
    if (!hwnd)
        return {};
    wchar_t buffer[1024] = {};
    DWORD_PTR copied = 0;
    if (!SendMessageTimeoutW(hwnd, WM_GETTEXT, 1024,
                             reinterpret_cast<LPARAM>(buffer),
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, timeoutMs, &copied))
        return {};
    buffer[1023] = 0;
    return QString::fromWCharArray(buffer);
}

bool FileDialogWatcher::inspectDialog(HWND dlg, DialogParts &out, bool readFilter)
{
    out = DialogParts();
    struct Collected {
        HWND editOpen = nullptr;
        HWND editSave = nullptr;
        HWND editFolder = nullptr;
        HWND ok = nullptr;
        HWND cancel = nullptr;
        HWND filterCombo = nullptr;
        HWND fallbackCombo = nullptr;
        bool shellView = false;
    } c;
    EnumChildWindows(
        dlg,
        [](HWND h, LPARAM lp) -> BOOL {
            auto *col = reinterpret_cast<Collected *>(lp);
            wchar_t cls[64] = {};
            if (GetClassNameW(h, cls, 64) <= 0)
                return TRUE;
            if (wcscmp(cls, L"DUIViewWndClassName") == 0)
                col->shellView = true;
            else if (wcscmp(cls, L"Edit") == 0) {
                const int id = GetDlgCtrlID(h);
                if (id == kEditOpen && !col->editOpen)
                    col->editOpen = h;
                else if (id == kEditSave && !col->editSave)
                    col->editSave = h;
                else if (id == kEditFolder && !col->editFolder)
                    col->editFolder = h;
            } else if (wcscmp(cls, L"ComboBox") == 0) {
                const int id = GetDlgCtrlID(h);
                if (id == kFilterComboOpen && !col->filterCombo)
                    col->filterCombo = h;
                else if (!col->fallbackCombo)
                    col->fallbackCombo = h;
            } else if (wcscmp(cls, L"Button") == 0) {
                const int id = GetDlgCtrlID(h);
                if (id == static_cast<int>(kIdOk) && !col->ok)
                    col->ok = h;
                else if (id == static_cast<int>(kIdCancel) && !col->cancel)
                    col->cancel = h;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&c));
    if (!c.shellView)
        return false;
    out.shellView = true;
    if (c.editOpen) {
        out.kind = QStringLiteral("openFile");
        out.edit = c.editOpen;
        out.editId = kEditOpen;
        out.filterCombo = c.filterCombo;
    } else if (c.editFolder) {
        out.kind = QStringLiteral("pickFolder");
        out.edit = c.editFolder;
        out.editId = kEditFolder;
    } else if (c.editSave) {
        out.kind = QStringLiteral("saveFile");
        out.edit = c.editSave;
        out.editId = kEditSave;
        out.filterCombo = c.fallbackCombo;
    }
    out.ok = c.ok;
    out.cancel = c.cancel;
    if (readFilter && out.filterCombo && out.kind == QStringLiteral("openFile"))
        out.filter = parseFilterSpec(readControlText(out.filterCombo));
    return true;
}

QString FileDialogWatcher::parseFilterSpec(const QString &comboText)
{
    const QString text = comboText.trimmed();
    const int open = text.indexOf(QLatin1Char('('));
    const int close = text.lastIndexOf(QLatin1Char(')'));
    if (open < 0 || close <= open + 1)
        return {};
    const QString inner = text.mid(open + 1, close - open - 1).trimmed();
    if (inner.isEmpty())
        return {};
    const QStringList specs = inner.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    QStringList kept;
    for (QString spec : specs) {
        spec = spec.trimmed();
        if (spec.isEmpty() || spec == QStringLiteral("*") || spec == QStringLiteral("*.*"))
            continue;
        if (!spec.contains(QLatin1Char('.')))
            continue;
        kept.append(spec);
    }
    if (kept.isEmpty())
        return {};
    return kept.join(QLatin1Char(';'));
}

bool FileDialogWatcher::classify(quintptr key)
{
    auto it = m_pending.find(key);
    if (it == m_pending.end())
        return true;
    const HWND dlg = reinterpret_cast<HWND>(key);
    if (!dlg || !IsWindow(dlg)) {
        m_pending.remove(key);
        return true;
    }
    DialogParts parts;
    if (!inspectDialog(dlg, parts, false))
        return false;
    if (parts.kind.isEmpty())
        return false;
    const quint32 pid = it->pid;
    m_pending.remove(key);
    if (parts.kind == QStringLiteral("saveFile")) {
        // Save dialogs need a filename input Tender's picker does not have
        // yet: leave them native.
        m_ignored.insert(key);
        return true;
    }
    m_tracked.insert(key);
    emit dialogDetected(key, pid, parts.kind);
    return true;
}

void FileDialogWatcher::onDialogShown(quintptr key)
{
    const HWND dlg = reinterpret_cast<HWND>(key);
    if (!dlg || !IsWindow(dlg))
        return;
    DialogParts parts;
    QString filter;
    if (inspectDialog(dlg, parts, true))
        filter = parts.filter;
    emit dialogShown(key, filter);
}

void FileDialogWatcher::pollPending()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QList<quintptr> keys = m_pending.keys();
    for (quintptr key : keys) {
        if (!m_pending.contains(key))
            continue;
        const HWND dlg = reinterpret_cast<HWND>(key);
        if (!dlg || !IsWindow(dlg)) {
            m_pending.remove(key);
            continue;
        }
        if (now - m_pending.value(key).createdAt > 5000) {
            m_pending.remove(key);
            m_ignored.insert(key);
            continue;
        }
        classify(key);
    }
    // EVENT_OBJECT_DESTROY can be missed while a dialog is torn down.
    const QList<quintptr> tracked = m_tracked.values();
    for (quintptr key : tracked) {
        const HWND dlg = reinterpret_cast<HWND>(key);
        if (!dlg || !IsWindow(dlg)) {
            if (m_tracked.remove(key))
                emit dialogGone(key);
        }
    }
    for (auto it = m_ignored.begin(); it != m_ignored.end();) {
        const HWND dlg = reinterpret_cast<HWND>(*it);
        if (!dlg || !IsWindow(dlg))
            it = m_ignored.erase(it);
        else
            ++it;
    }
    if (!m_pending.isEmpty())
        m_pollTimer.start(10);
    else if (!m_tracked.isEmpty() || !m_ignored.isEmpty())
        m_pollTimer.start(200);
    else
        m_pollTimer.stop();
}

void FileDialogWatcher::ignore(quintptr hwnd)
{
    if (!hwnd)
        return;
    m_pending.remove(hwnd);
    m_tracked.remove(hwnd);
    m_ignored.insert(hwnd);
    if (!m_pollTimer.isActive() && m_hook)
        m_pollTimer.start(200);
}

bool FileDialogWatcher::isDialogAlive(quintptr hwnd) const
{
    const HWND dlg = reinterpret_cast<HWND>(hwnd);
    return dlg && IsWindow(dlg);
}

bool FileDialogWatcher::acceptDialog(quintptr hwnd, const QString &path)
{
    const HWND dlg = reinterpret_cast<HWND>(hwnd);
    if (!dlg || !IsWindow(dlg) || path.trimmed().isEmpty())
        return false;
    DialogParts parts;
    if (!inspectDialog(dlg, parts, false) || !parts.edit || !parts.ok)
        return false;
    if (parts.kind != QStringLiteral("openFile")
        && parts.kind != QStringLiteral("pickFolder"))
        return false;
    const QString nativePath = QDir::toNativeSeparators(path);
    const std::wstring wide = nativePath.toStdWString();
    DWORD_PTR result = 0;
    if (!SendMessageTimeoutW(parts.edit, WM_SETTEXT, 0,
                             reinterpret_cast<LPARAM>(wide.c_str()),
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &result))
        return false;
    if (!result)
        return false;
    if (parts.kind == QStringLiteral("pickFolder")) {
        // The folder picker ignores WM_COMMAND IDOK; clicking its button works.
        SendMessageTimeoutW(parts.ok, BM_CLICK, 0, 0,
                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500, &result);
    } else {
        PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(kIdOk, BN_CLICKED), 0);
    }
    return true;
}

bool FileDialogWatcher::cancelDialog(quintptr hwnd)
{
    const HWND dlg = reinterpret_cast<HWND>(hwnd);
    if (!dlg || !IsWindow(dlg))
        return false;
    PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(kIdCancel, BN_CLICKED), 0);
    return true;
}
