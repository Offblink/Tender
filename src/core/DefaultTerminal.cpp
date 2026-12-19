#include "core/DefaultTerminal.h"

#include "core/Settings.h"
#include "core/TerminalService.h"
#include "shell/ShellController.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QProcess>
#include <QStandardPaths>

#include <atomic>

namespace {

// Tender's DelegationTerminal CLSID (stable per-user registration).
const wchar_t kOurClsidStr[] = L"{D6E1F8E2-7C34-4B71-9A5C-3E2F4D5A6B7C}";
const GUID kOurClsid = {0xd6e1f8e2, 0x7c34, 0x4b71,
                        {0x9a, 0x5c, 0x3e, 0x2f, 0x4d, 0x5a, 0x6b, 0x7c}};
// Windows Terminal packaged OpenConsole (DelegationConsole) + its proxy stub.
const wchar_t kWtOpenConsoleClsid[] = L"{2EACA947-7F5F-4CFA-BA87-8F7FBEEFBE69}";
const wchar_t kWtProxyStubClsid[] = L"{3171DE52-6EFA-4AEF-8A9F-D02BD67E7A4F}";
const wchar_t kHandoffInterfaceIid[] = L"{6F23DA90-15C5-4203-9DB0-64E73F1B1B00}";
const GUID kHandoffIid = {0x6f23da90, 0x15c5, 0x4203,
                          {0x9d, 0xb0, 0x64, 0xe7, 0x3f, 0x1b, 0x1b, 0x00}};

const wchar_t kStartupSubKey[] = L"Console\\%%Startup";
const wchar_t kOurClsidSubKey[] = L"Software\\Classes\\CLSID\\{D6E1F8E2-7C34-4B71-9A5C-3E2F4D5A6B7C}";
const wchar_t kProxyClsidSubKey[] = L"Software\\Classes\\CLSID\\{3171DE52-6EFA-4AEF-8A9F-D02BD67E7A4F}";
const wchar_t kInterfaceSubKey[] = L"Software\\Classes\\Interface\\{6F23DA90-15C5-4203-9DB0-64E73F1B1B00}";

// Must match ITerminalHandoff.idl (TERMINAL_STARTUP_INFO).
struct TERMINAL_STARTUP_INFO {
    BSTR pszTitle;
    BSTR pszIconPath;
    LONG iconIndex;
    DWORD dwX;
    DWORD dwY;
    DWORD dwXSize;
    DWORD dwYSize;
    DWORD dwXCountChars;
    DWORD dwYCountChars;
    DWORD dwFillAttribute;
    DWORD dwFlags;
    WORD wShowWindow;
};

struct ITerminalHandoff3 : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE EstablishPtyHandoff(
        HANDLE *in, HANDLE *out, HANDLE signal, HANDLE reference,
        HANDLE server, HANDLE client, const TERMINAL_STARTUP_INFO *startupInfo) = 0;
};

std::atomic<ShellController *> g_controller{nullptr};
DWORD g_classCookie = 0;
bool g_comInitialized = false;

bool regSetString(HKEY root, const wchar_t *subKey, const wchar_t *valueName,
                  const QString &value)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr)
        != ERROR_SUCCESS)
        return false;
    const std::wstring w = value.toStdWString();
    const LONG rc = RegSetValueExW(key, valueName, 0, REG_SZ,
                                   reinterpret_cast<const BYTE *>(w.c_str()),
                                   static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool regQueryString(HKEY root, const wchar_t *subKey, const wchar_t *valueName,
                    QString *value, bool *exists)
{
    if (value)
        value->clear();
    if (exists)
        *exists = false;
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &size);
    if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > 0) {
        std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
        rc = RegQueryValueExW(key, valueName, nullptr, &type,
                              reinterpret_cast<LPBYTE>(buf.data()), &size);
        if (rc == ERROR_SUCCESS) {
            if (exists)
                *exists = true;
            if (value)
                *value = QString::fromWCharArray(buf.c_str());
        }
    }
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

void regDeleteValue(HKEY root, const wchar_t *subKey, const wchar_t *valueName)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        RegDeleteValueW(key, valueName);
        RegCloseKey(key);
    }
}

QString configDir()
{
    return Settings::configDir();
}

QString defTermDir()
{
    QString dir = QDir(configDir()).filePath(QStringLiteral("defterm"));
    QDir().mkpath(dir);
    return dir;
}

QString wtInstallDir()
{
    QDir apps(QStringLiteral("C:/Program Files/WindowsApps"));
    const QStringList dirs = apps.entryList(
        {QStringLiteral("Microsoft.WindowsTerminal_*_x64__8wekyb3d8bbwe")},
        QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &d : dirs) {
        const QString full = apps.filePath(d);
        if (QFileInfo::exists(full + QStringLiteral("/OpenConsoleProxy.dll")))
            return QDir::toNativeSeparators(full);
    }
    QProcess proc;
    proc.start(QStringLiteral("powershell.exe"),
               {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"),
                QStringLiteral("-Command"),
                QStringLiteral("(Get-AppxPackage Microsoft.WindowsTerminal).InstallLocation")});
    if (proc.waitForFinished(8000)) {
        const QString out = QString::fromLocal8Bit(proc.readAllStandardOutput())
                                .trimmed()
                                .section(QLatin1Char('\n'), -1)
                                .trimmed();
        if (!out.isEmpty() && QFileInfo::exists(out + QStringLiteral("/OpenConsoleProxy.dll")))
            return QDir::toNativeSeparators(out);
    }
    return {};
}

bool ensureProxyDll(QString *dllOut, QString *error)
{
    const QString wtDir = wtInstallDir();
    if (wtDir.isEmpty()) {
        if (error)
            *error = QStringLiteral("未检测到 Windows Terminal，无法启用系统默认终端接管。");
        return false;
    }
    const QString src = QDir(wtDir).filePath(QStringLiteral("OpenConsoleProxy.dll"));
    const QFileInfo srcInfo(src);
    if (!srcInfo.exists()) {
        if (error)
            *error = QStringLiteral("Windows Terminal 缺少 OpenConsoleProxy.dll。");
        return false;
    }
    const QString dst = QDir(defTermDir()).filePath(
        QStringLiteral("OpenConsoleProxy-%1.dll").arg(srcInfo.size()));
    if (!QFileInfo::exists(dst)) {
        QFile::copy(src, dst);
        if (!QFileInfo::exists(dst)) {
            if (error)
                *error = QStringLiteral("无法复制 Windows Terminal 的代理组件。");
            return false;
        }
    }
    // Verify the proxy/stub can actually be loaded before touching the registry.
    if (!GetModuleHandleW(reinterpret_cast<LPCWSTR>(dst.utf16()))) {
        const std::wstring wdst = QDir::toNativeSeparators(dst).toStdWString();
        HMODULE mod = LoadLibraryW(wdst.c_str());
        if (!mod) {
            if (error)
                *error = QStringLiteral("无法加载 Windows Terminal 代理组件（错误 %1）。")
                             .arg(static_cast<qulonglong>(GetLastError()));
            return false;
        }
    }
    if (dllOut)
        *dllOut = QDir::toNativeSeparators(dst);
    return true;
}

QString backupFile()
{
    return QDir(configDir()).filePath(QStringLiteral("defterm-backup.json"));
}

void deleteOurRegistryKeys()
{
    RegDeleteTreeW(HKEY_CURRENT_USER, kOurClsidSubKey);
    RegDeleteTreeW(HKEY_CURRENT_USER, kProxyClsidSubKey);
    RegDeleteTreeW(HKEY_CURRENT_USER, kInterfaceSubKey);
}

class HandoffObject : public ITerminalHandoff3
{
public:
    explicit HandoffObject(ShellController *controller)
        : m_controller(controller)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == kHandoffIid) {
            *ppv = static_cast<ITerminalHandoff3 *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ++m_ref;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG ref = --m_ref;
        if (ref == 0)
            delete this;
        return ref;
    }

    HRESULT STDMETHODCALLTYPE EstablishPtyHandoff(
        HANDLE *in, HANDLE *out, HANDLE signal, HANDLE reference,
        HANDLE server, HANDLE client, const TERMINAL_STARTUP_INFO *startupInfo) override
    {
        if (!in || !out)
            return E_POINTER;
        *in = nullptr;
        *out = nullptr;
        ShellController *controller = m_controller;
        if (!controller || !controller->canAcceptHandoff())
            return E_FAIL;

        auto dup = [](HANDLE h) -> HANDLE {
            if (!h || h == INVALID_HANDLE_VALUE)
                return nullptr;
            HANDLE d = nullptr;
            if (DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &d, 0,
                                FALSE, DUPLICATE_SAME_ACCESS))
                return d;
            return nullptr;
        };

        // COM frees the marshaled handles when the call returns; keep our own
        // duplicates for the terminal session.
        HANDLE signalDup = dup(signal);
        HANDLE refDup = dup(reference);
        HANDLE serverDup = dup(server);
        HANDLE clientDup = dup(client);

        static std::atomic<quint32> pipeSeq{0};
        HANDLE serverPipe = INVALID_HANDLE_VALUE;
        HANDLE clientPipe = INVALID_HANDLE_VALUE;
        for (int attempt = 0; attempt < 8 && serverPipe == INVALID_HANDLE_VALUE; ++attempt) {
            const QString name = QStringLiteral("\\\\.\\pipe\\TenderDefTerm-%1-%2")
                                     .arg(GetCurrentProcessId())
                                     .arg(++pipeSeq);
            const std::wstring wname = name.toStdWString();
            HANDLE s = CreateNamedPipeW(
                wname.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1,
                128 * 1024, 128 * 1024, 0, nullptr);
            if (s == INVALID_HANDLE_VALUE)
                continue;
            HANDLE c = CreateFileW(wname.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                   OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
            if (c == INVALID_HANDLE_VALUE) {
                CloseHandle(s);
                continue;
            }
            serverPipe = s;
            clientPipe = c;
        }
        if (serverPipe == INVALID_HANDLE_VALUE || clientPipe == INVALID_HANDLE_VALUE) {
            if (signalDup) CloseHandle(signalDup);
            if (refDup) CloseHandle(refDup);
            if (serverDup) CloseHandle(serverDup);
            if (clientDup) CloseHandle(clientDup);
            if (clientPipe != INVALID_HANDLE_VALUE) CloseHandle(clientPipe);
            return E_FAIL;
        }
        HANDLE clientClone = nullptr;
        DuplicateHandle(GetCurrentProcess(), clientPipe, GetCurrentProcess(), &clientClone,
                        0, FALSE, DUPLICATE_SAME_ACCESS);
        if (!clientClone) {
            CloseHandle(serverPipe);
            CloseHandle(clientPipe);
            if (signalDup) CloseHandle(signalDup);
            if (refDup) CloseHandle(refDup);
            if (serverDup) CloseHandle(serverDup);
            if (clientDup) CloseHandle(clientDup);
            return E_FAIL;
        }

        QString title;
        if (startupInfo && startupInfo->pszTitle) {
            const UINT len = SysStringLen(startupInfo->pszTitle);
            title = QString::fromWCharArray(startupInfo->pszTitle, static_cast<int>(len));
        }

        // OpenConsole takes ownership of *in / *out; Tender keeps serverPipe.
        *in = clientPipe;
        *out = clientClone;

        QMetaObject::invokeMethod(
            controller,
            [controller, serverPipe, signalDup, refDup, serverDup, clientDup, title]() {
                controller->openHandoffTerminal(
                    reinterpret_cast<quintptr>(serverPipe),
                    reinterpret_cast<quintptr>(signalDup),
                    reinterpret_cast<quintptr>(refDup),
                    reinterpret_cast<quintptr>(serverDup),
                    reinterpret_cast<quintptr>(clientDup),
                    title);
            },
            Qt::QueuedConnection);
        return S_OK;
    }

private:
    std::atomic<ULONG> m_ref{1};
    ShellController *m_controller = nullptr;
};

class HandoffFactory : public IClassFactory
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG ref = --m_ref;
        if (ref == 0)
            delete this;
        return ref;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *outer, REFIID riid, void **ppv) override
    {
        if (outer)
            return CLASS_E_NOAGGREGATION;
        ShellController *controller = g_controller.load();
        if (!controller)
            return E_FAIL;
        auto *obj = new HandoffObject(controller);
        const HRESULT hr = obj->QueryInterface(riid, ppv);
        obj->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override
    {
        m_ref += lock ? 1 : -1;
        return S_OK;
    }

private:
    std::atomic<ULONG> m_ref{1};
};

HandoffFactory *g_factory = nullptr;

} // namespace

bool DefaultTerminal::isSupported(QString *why)
{
    const QString wtDir = wtInstallDir();
    if (wtDir.isEmpty()) {
        if (why)
            *why = QStringLiteral("未检测到 Windows Terminal。");
        return false;
    }
    if (!QFileInfo::exists(QDir(wtDir).filePath(QStringLiteral("OpenConsoleProxy.dll")))) {
        if (why)
            *why = QStringLiteral("Windows Terminal 缺少 OpenConsoleProxy.dll。");
        return false;
    }
    if (why)
        why->clear();
    return true;
}

bool DefaultTerminal::backupExists()
{
    return QFileInfo::exists(backupFile());
}

QString DefaultTerminal::backupFile()
{
    return ::backupFile();
}

bool DefaultTerminal::applyEnabled(bool enable, QString *errorOut)
{
    if (!enable)
        return restoreNative(errorOut);

    QString proxyDll;
    QString err;
    if (!ensureProxyDll(&proxyDll, &err)) {
        if (errorOut)
            *errorOut = err;
        return false;
    }

    // Preserve the user's original default-terminal values in a backup file
    // (also the crash-recovery marker checked on next start).
    const QString backupPath = ::backupFile();
    if (!QFileInfo::exists(backupPath)) {
        QString consoleVal, terminalVal;
        bool consoleExists = false, terminalExists = false;
        regQueryString(HKEY_CURRENT_USER, kStartupSubKey, L"DelegationConsole",
                       &consoleVal, &consoleExists);
        regQueryString(HKEY_CURRENT_USER, kStartupSubKey, L"DelegationTerminal",
                       &terminalVal, &terminalExists);
        QJsonObject obj;
        obj.insert(QStringLiteral("consoleExists"), consoleExists);
        obj.insert(QStringLiteral("console"), consoleVal);
        obj.insert(QStringLiteral("terminalExists"), terminalExists);
        obj.insert(QStringLiteral("terminal"), terminalVal);
        obj.insert(QStringLiteral("proxyDll"), proxyDll);
        QFile f(backupPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (errorOut)
                *errorOut = QStringLiteral("无法写入默认终端备份文件。");
            return false;
        }
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        f.close();
    }

    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString localServer = QStringLiteral("\"%1\" --defterm-handoff").arg(exe);
    bool ok = true;
    ok = ok && regSetString(HKEY_CURRENT_USER, kOurClsidSubKey, nullptr,
                            QStringLiteral("Tender Default Terminal"));
    ok = ok && regSetString(HKEY_CURRENT_USER, kOurClsidSubKey, L"LocalServer32", localServer);
    ok = ok && regSetString(HKEY_CURRENT_USER, kInterfaceSubKey, L"ProxyStubClsid32",
                            QString::fromWCharArray(kWtProxyStubClsid));
    ok = ok && regSetString(HKEY_CURRENT_USER, kProxyClsidSubKey, nullptr, proxyDll);
    ok = ok && regSetString(HKEY_CURRENT_USER, kProxyClsidSubKey, L"ThreadingModel",
                            QStringLiteral("Both"));
    ok = ok && regSetString(HKEY_CURRENT_USER, kStartupSubKey, L"DelegationConsole",
                            QString::fromWCharArray(kWtOpenConsoleClsid));
    ok = ok && regSetString(HKEY_CURRENT_USER, kStartupSubKey, L"DelegationTerminal",
                            QString::fromWCharArray(kOurClsidStr));
    if (!ok) {
        restoreNative(nullptr);
        if (errorOut)
            *errorOut = QStringLiteral("无法写入系统默认终端注册表项。");
        return false;
    }

    // Ensure the COM class factory is registered in this process so
    // CoCreateInstance from OpenConsole connects straight to the running UI.
    if (g_controller.load()) {
        if (!g_classCookie) {
            if (!g_comInitialized) {
                const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                g_comInitialized = SUCCEEDED(hrInit);
            }
            if (!g_factory)
                g_factory = new HandoffFactory();
            g_factory->AddRef();
            const HRESULT hr = CoRegisterClassObject(
                kOurClsid, g_factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &g_classCookie);
            if (FAILED(hr)) {
                g_classCookie = 0;
                restoreNative(nullptr);
                if (errorOut)
                    *errorOut = QStringLiteral("无法向系统注册终端接管组件（HRESULT 0x%1）。")
                                    .arg(static_cast<qulonglong>(hr), 0, 16);
                return false;
            }
        }
    }
    if (errorOut)
        errorOut->clear();
    return true;
}

bool DefaultTerminal::restoreNative(QString *errorOut)
{
    const QString backupPath = ::backupFile();
    bool hasBackup = false;
    QJsonObject obj;
    if (QFileInfo::exists(backupPath)) {
        QFile f(backupPath);
        if (f.open(QIODevice::ReadOnly)) {
            obj = QJsonDocument::fromJson(f.readAll()).object();
            hasBackup = !obj.isEmpty();
            f.close();
        }
    }

    if (hasBackup) {
        if (obj.value(QStringLiteral("consoleExists")).toBool())
            regSetString(HKEY_CURRENT_USER, kStartupSubKey, L"DelegationConsole",
                         obj.value(QStringLiteral("console")).toString());
        else
            regDeleteValue(HKEY_CURRENT_USER, kStartupSubKey, L"DelegationConsole");
        if (obj.value(QStringLiteral("terminalExists")).toBool())
            regSetString(HKEY_CURRENT_USER, kStartupSubKey, L"DelegationTerminal",
                         obj.value(QStringLiteral("terminal")).toString());
        else
            regDeleteValue(HKEY_CURRENT_USER, kStartupSubKey, L"DelegationTerminal");
    }
    // Without a backup the registration was already restored (or never
    // applied); only remove our own class keys so a second restore is a no-op
    // and never clobbers a user's Windows Terminal default choice.
    deleteOurRegistryKeys();
    if (QFileInfo::exists(backupPath))
        QFile::remove(backupPath);
    if (errorOut)
        errorOut->clear();
    return true;
}

void DefaultTerminal::recoverStale()
{
    if (backupExists())
        restoreNative(nullptr);
}

void DefaultTerminal::registerServer(ShellController *controller)
{
    g_controller.store(controller);
    if (g_classCookie || !controller)
        return;
    if (!g_comInitialized) {
        const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        g_comInitialized = SUCCEEDED(hrInit);
    }
    if (!g_factory)
        g_factory = new HandoffFactory();
    g_factory->AddRef();
    const HRESULT hr = CoRegisterClassObject(
        kOurClsid, g_factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &g_classCookie);
    if (FAILED(hr))
        g_classCookie = 0;
}

void DefaultTerminal::unregisterServer()
{
    if (g_classCookie) {
        CoRevokeClassObject(g_classCookie);
        g_classCookie = 0;
    }
    g_controller.store(nullptr);
}

bool DefaultTerminal::serverRegistered()
{
    return g_classCookie != 0;
}
