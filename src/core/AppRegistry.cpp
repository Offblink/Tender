#include "core/AppRegistry.h"
#include "core/WindowRaise.h"

#include "core/IconProvider.h"
#include "core/SearchService.h"
#include "core/Win32Util.h"

#include <objbase.h>
#include <propkey.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QMetaObject>
#include <QThread>
#include <QVariantMap>

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace {

QImage shellIconForItem(IShellItem *item, int size)
{
    if (!item)
        return {};
    IShellItemImageFactory *factory = nullptr;
    if (FAILED(item->QueryInterface(IID_PPV_ARGS(&factory))))
        return {};
    SIZE sz{size, size};
    HBITMAP hbmp = nullptr;
    QImage result;
    if (SUCCEEDED(factory->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hbmp)) && hbmp) {
        result = winutil::trimIconPadding(winutil::imageFromHBitmap(hbmp));
        DeleteObject(hbmp);
    }
    factory->Release();
    return result;
}

QString shellItemName(IShellItem *item)
{
    if (!item)
        return {};
    PWSTR display = nullptr;
    QString name;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &display)) && display) {
        name = QString::fromWCharArray(display);
        CoTaskMemFree(display);
    }
    return name;
}

} // namespace

AppRegistry::AppRegistry(IconStore *icons, QObject *parent)
    : QObject(parent)
    , m_icons(icons)
{
}

AppRegistry::~AppRegistry()
{
    if (m_worker) {
        m_worker->wait();
        delete m_worker;
        m_worker = nullptr;
    }
}

AppRegistry::ScanResult AppRegistry::scan()
{
    ScanResult result;
    QSet<QString> seenLaunchKeys;
    QSet<QString> seenNames;
    int iconCounter = 0;
    auto nextIconKey = [&iconCounter]() {
        return QStringLiteral("i2_%1").arg(++iconCounter);
    };

    struct IconTask {
        QString iconKey;
        QString source;
    };
    QVector<IconTask> iconTasks;

    auto addEntry = [&](Entry entry) {
        entry.iconKey = nextIconKey();
        result.byId.insert(entry.appId, entry);
        QVariantMap map;
        map.insert(QStringLiteral("appId"), entry.appId);
        map.insert(QStringLiteral("name"), entry.name);
        map.insert(QStringLiteral("group"), entry.group);
        map.insert(QStringLiteral("iconKey"), entry.iconKey);
        map.insert(QStringLiteral("kind"), entry.kind);
        result.apps.push_back(map);
    };

    auto scanStartMenu = [&](const QString &rootDir) {
        if (rootDir.isEmpty() || !QDir(rootDir).exists())
            return;
        QDirIterator it(rootDir, {QStringLiteral("*.lnk")}, QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString lnkPath = it.next();
            const QFileInfo info(lnkPath);
            const QString relDir = QDir(rootDir).relativeFilePath(info.absolutePath());
            const QString group = (relDir.isEmpty() || relDir == QStringLiteral("."))
                ? QStringLiteral("应用") : relDir;

            const QString name = info.completeBaseName().trimmed();
            if (name.isEmpty())
                continue;

            QString target;
            QString arguments;
            IShellLinkW *link = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&link)))) {
                IPersistFile *file = nullptr;
                if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
                    const QString native = QDir::toNativeSeparators(info.absoluteFilePath());
                    if (SUCCEEDED(file->Load(reinterpret_cast<LPCOLESTR>(native.utf16()),
                                             STGM_READ))) {
                        wchar_t buf[MAX_PATH * 2]{};
                        if (SUCCEEDED(link->GetPath(buf, static_cast<int>(std::size(buf)), nullptr,
                                                    SLGP_RAWPATH)))
                            target = QString::fromWCharArray(buf);
                        wchar_t abuf[1024]{};
                        if (SUCCEEDED(link->GetArguments(abuf, static_cast<int>(std::size(abuf)))))
                            arguments = QString::fromWCharArray(abuf);
                    }
                    file->Release();
                }
                link->Release();
            }

            const QString launchKey = (target.isEmpty() ? info.absoluteFilePath()
                                                       : target + QLatin1Char('|') + arguments)
                                          .toLower();
            if (seenLaunchKeys.contains(launchKey))
                continue;
            seenLaunchKeys.insert(launchKey);

            Entry entry;
            entry.kind = QStringLiteral("lnk");
            entry.launchTarget = info.absoluteFilePath();
            entry.exeTarget = target;
            entry.name = name;
            entry.group = group;
            entry.appId = QStringLiteral("lnk:") + info.absoluteFilePath();

            seenNames.insert(name.toLower());
            addEntry(entry);
            iconTasks.append({result.byId.value(entry.appId).iconKey,
                              QDir::toNativeSeparators(info.absoluteFilePath())});
        }
    };

    const QString appData = qEnvironmentVariable("APPDATA");
    const QString programData = qEnvironmentVariable("ProgramData");
    if (!appData.isEmpty())
        scanStartMenu(QDir(appData).filePath(
            QStringLiteral("Microsoft/Windows/Start Menu/Programs")));
    if (!programData.isEmpty())
        scanStartMenu(QDir(programData).filePath(
            QStringLiteral("Microsoft/Windows/Start Menu/Programs")));

    // ---- UWP apps ----
    IShellItem *appsFolder = nullptr;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr,
                                       IID_PPV_ARGS(&appsFolder)))) {
        IEnumShellItems *enumerator = nullptr;
        if (SUCCEEDED(appsFolder->BindToHandler(nullptr, BHID_EnumItems,
                                                IID_PPV_ARGS(&enumerator)))) {
            IShellItem *item = nullptr;
            while (enumerator->Next(1, &item, nullptr) == S_OK) {
                IShellItem2 *item2 = nullptr;
                PWSTR aumidRaw = nullptr;
                if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&item2))))
                    item2->GetString(PKEY_AppUserModel_ID, &aumidRaw);
                if (aumidRaw && aumidRaw[0] != L'\0') {
                    const QString aumid = QString::fromWCharArray(aumidRaw);
                    const QString name = shellItemName(item).trimmed();
                    if (!name.isEmpty() && !seenNames.contains(name.toLower())) {
                        Entry entry;
                        entry.kind = QStringLiteral("uwp");
                        entry.aumid = aumid;
                        entry.name = name;
                        entry.group = QStringLiteral("应用");
                        entry.appId = QStringLiteral("uwp:") + aumid;
                        seenNames.insert(name.toLower());
                        addEntry(entry);
                        iconTasks.append({result.byId.value(entry.appId).iconKey,
                                          QStringLiteral("shell:AppsFolder\\") + aumid});
                    }
                }
                if (aumidRaw)
                    CoTaskMemFree(aumidRaw);
                if (item2)
                    item2->Release();
                item->Release();
            }
            enumerator->Release();
        }
        appsFolder->Release();
    }

    // Extract icons in parallel (shell image factories are slow, one by one).
    const int taskCount = iconTasks.size();
    QVector<QImage> images(taskCount);
    if (taskCount > 0) {
        const int threadCount = qBound(1, QThread::idealThreadCount(), 6);
        std::atomic<int> next{0};
        std::vector<std::thread> threads;
        threads.reserve(static_cast<size_t>(threadCount));
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&]() {
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                for (;;) {
                    const int i = next.fetch_add(1);
                    if (i >= taskCount)
                        break;
                    IShellItem *item = nullptr;
                    const QString native = QDir::toNativeSeparators(iconTasks[i].source);
                    if (SUCCEEDED(SHCreateItemFromParsingName(
                            reinterpret_cast<LPCWSTR>(native.utf16()), nullptr,
                            IID_PPV_ARGS(&item)))) {
                        images[i] = shellIconForItem(item, 128);
                        item->Release();
                    }
                }
                CoUninitialize();
            });
        }
        for (auto &thread : threads)
            thread.join();
        for (int i = 0; i < taskCount; ++i) {
            if (!images[i].isNull())
                result.icons.append({iconTasks[i].iconKey, images[i]});
        }
    }

    // Drop icon keys that produced no image so QML falls back to the glyph.
    QSet<QString> validIconKeys;
    for (const auto &icon : result.icons)
        validIconKeys.insert(icon.first);
    for (QVariant &value : result.apps) {
        QVariantMap map = value.toMap();
        const QString key = map.value(QStringLiteral("iconKey")).toString();
        if (!validIconKeys.contains(key)) {
            map.insert(QStringLiteral("iconKey"), QString());
            value = map;
            const QString appId = map.value(QStringLiteral("appId")).toString();
            auto it = result.byId.find(appId);
            if (it != result.byId.end())
                it->iconKey.clear();
        }
    }

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(result.apps.begin(), result.apps.end(),
                     [&collator](const QVariant &a, const QVariant &b) {
        const QVariantMap ma = a.toMap();
        const QVariantMap mb = b.toMap();
        const int g = collator.compare(ma.value(QStringLiteral("group")).toString(),
                                       mb.value(QStringLiteral("group")).toString());
        if (g != 0)
            return g < 0;
        return collator.compare(ma.value(QStringLiteral("name")).toString(),
                                mb.value(QStringLiteral("name")).toString()) < 0;
    });
    return result;
}

void AppRegistry::applyScan(ScanResult result)
{
    for (const auto &icon : result.icons)
        m_icons->setImage(icon.first, icon.second);
    m_byId = std::move(result.byId);
    m_apps = std::move(result.apps);
    emit appsChanged();
}

void AppRegistry::reload()
{
    applyScan(scan());
}

void AppRegistry::reloadAsync()
{
    if (m_worker)
        return;
    m_worker = QThread::create([this]() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ScanResult result = scan();
        CoUninitialize();
        QMetaObject::invokeMethod(
            this, [this, result = std::move(result)]() { applyScan(std::move(result)); },
            Qt::QueuedConnection);
    });
    connect(m_worker, &QThread::finished, this, [this]() {
        if (m_worker) {
            m_worker->deleteLater();
            m_worker = nullptr;
        }
    });
    m_worker->start();
}

QVariantList AppRegistry::search(const QString &query) const
{
    return SearchService::search(m_apps, query);
}

QVariantMap AppRegistry::lockTarget(const QString &appId) const
{
    QVariantMap out;
    // File-window / pinned path items synthesize `path:<absolute>` appIds that
    // are not in m_byId: lock the executable itself (or a shortcut's target).
    if (appId.startsWith(QStringLiteral("path:"))) {
        QString path = appId.mid(5).trimmed();
        if (path.isEmpty())
            return out;
        path = QDir::toNativeSeparators(path);
        if (QFileInfo(path).suffix().compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0) {
            const QString resolved = winutil::resolveShortcutTarget(path);
            if (!resolved.isEmpty())
                path = QDir::toNativeSeparators(resolved);
        }
        const QFileInfo info(path);
        if (info.suffix().compare(QStringLiteral("exe"), Qt::CaseInsensitive) == 0) {
            out.insert(QStringLiteral("kind"), QStringLiteral("exe"));
            out.insert(QStringLiteral("match"),
                       QDir::toNativeSeparators(QDir::cleanPath(info.absoluteFilePath())));
            out.insert(QStringLiteral("name"), info.completeBaseName());
        }
        return out;
    }
    const auto it = m_byId.constFind(appId);
    if (it == m_byId.constEnd())
        return out;
    if (it->kind == QStringLiteral("uwp")) {
        out.insert(QStringLiteral("kind"), QStringLiteral("package"));
        out.insert(QStringLiteral("match"), it->aumid);
        out.insert(QStringLiteral("name"), it->name);
        return out;
    }
    QString target = it->exeTarget.trimmed();
    if (target.startsWith(QStringLiteral("\\\\?\\")))
        target = target.mid(4);
    if (target.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
        out.insert(QStringLiteral("kind"), QStringLiteral("exe"));
        out.insert(QStringLiteral("match"), QDir::toNativeSeparators(target));
        out.insert(QStringLiteral("name"), it->name);
    }
    return out;
}

QString AppRegistry::appIdForPath(const QString &path) const
{
    const QString absolute = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    if (absolute.isEmpty())
        return {};
    for (auto it = m_byId.cbegin(); it != m_byId.cend(); ++it) {
        const Entry &entry = it.value();
        if (entry.kind == QStringLiteral("lnk")) {
            if (QDir::toNativeSeparators(entry.launchTarget).compare(absolute, Qt::CaseInsensitive) == 0)
                return it.key();
            if (absolute.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)
                && !entry.exeTarget.isEmpty()
                && QDir::toNativeSeparators(entry.exeTarget).compare(absolute, Qt::CaseInsensitive) == 0)
                return it.key();
        }
    }
    return QStringLiteral("path:") + absolute;
}

bool AppRegistry::launchUwp(const QString &aumid, quint32 *pidOut)
{
    IApplicationActivationManager *manager = nullptr;
    const HRESULT hr = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr,
                                        CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&manager));
    if (FAILED(hr) || !manager)
        return false;
    DWORD pid = 0;
    const HRESULT activate = manager->ActivateApplication(
        reinterpret_cast<LPCWSTR>(aumid.toStdWString().c_str()), nullptr, AO_NONE, &pid);
    manager->Release();
    if (SUCCEEDED(activate) && pidOut)
        *pidOut = static_cast<quint32>(pid);
    return SUCCEEDED(activate);
}

bool AppRegistry::launch(const QString &appId)
{
    auto shellLaunch = [](const QString &file, const QString &params, DWORD *pidOut) -> bool {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
        sei.lpVerb = L"open";
        const std::wstring wfile = file.toStdWString();
        const std::wstring wparams = params.toStdWString();
        sei.lpFile = wfile.c_str();
        sei.lpParameters = params.isEmpty() ? nullptr : wparams.c_str();
        sei.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&sei))
            return false;
        if (sei.hProcess) {
            if (pidOut)
                *pidOut = GetProcessId(sei.hProcess);
            CloseHandle(sei.hProcess);
        }
        return true;
    };
    if (appId.startsWith(QStringLiteral("path:"))) {
        const QString target = QDir::toNativeSeparators(appId.mid(5));
        if (target.isEmpty())
            return false;
        const bool ok = winraise::launchAndRaise([&](DWORD *pid) {
            return shellLaunch(target, QString(), pid);
        });
        if (ok)
            return true;
        emit launchFailed(QStringLiteral("无法启动：") + QFileInfo(target).fileName());
        return false;
    }
    const auto it = m_byId.constFind(appId);
    if (it == m_byId.constEnd())
        return false;
    const Entry &entry = it.value();
    if (entry.kind == QStringLiteral("uwp")) {
        bool ok = winraise::launchAndRaise([&](DWORD *pid) {
            quint32 upid = 0;
            const bool launched = launchUwp(entry.aumid, &upid);
            if (launched && pid)
                *pid = static_cast<DWORD>(upid);
            return launched;
        });
        if (ok)
            return true;
        const QString param = QStringLiteral("shell:AppsFolder\\") + entry.aumid;
        ok = winraise::launchAndRaise([&](DWORD *pid) {
            return shellLaunch(QStringLiteral("explorer.exe"), param, pid);
        });
        if (ok)
            return true;
        emit launchFailed(QStringLiteral("无法启动：") + entry.name);
        return false;
    }
    const QString target = QDir::toNativeSeparators(entry.launchTarget);
    const bool ok = winraise::launchAndRaise([&](DWORD *pid) {
        return shellLaunch(target, QString(), pid);
    });
    if (ok)
        return true;
    emit launchFailed(QStringLiteral("无法启动：") + entry.name);
    return false;
}

bool AppRegistry::canOpenLocation(const QString &appId) const
{
    if (appId.startsWith(QStringLiteral("path:")))
        return true;
    const auto it = m_byId.constFind(appId);
    return it != m_byId.constEnd() && it->kind == QStringLiteral("lnk");
}

bool AppRegistry::openLocation(const QString &appId)
{
    QString target;
    if (appId.startsWith(QStringLiteral("path:"))) {
        target = appId.mid(5);
    } else {
        const auto it = m_byId.constFind(appId);
        if (it == m_byId.constEnd() || it->kind != QStringLiteral("lnk"))
            return false;
        // Explorer semantics: "打开文件所在的位置" on a shortcut jumps to the
        // folder containing the shortcut's target, not the Start Menu .lnk.
        target = winutil::resolveShortcutTarget(it->launchTarget);
        if (target.isEmpty())
            target = it->exeTarget;
        if (target.isEmpty())
            target = it->launchTarget;
    }
    const QString native = QDir::toNativeSeparators(target);
    const QString params = QStringLiteral("/select,\"%1\"").arg(native);
    return winraise::launchAndRaise([&](DWORD *pid) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
        sei.lpVerb = L"open";
        sei.lpFile = L"explorer.exe";
        const std::wstring wparams = params.toStdWString();
        sei.lpParameters = wparams.c_str();
        sei.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&sei))
            return false;
        if (sei.hProcess) {
            if (pid)
                *pid = GetProcessId(sei.hProcess);
            CloseHandle(sei.hProcess);
        }
        return true;
    });
}
