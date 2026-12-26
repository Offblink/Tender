#include "core/NotificationService.h"

#include "core/IconProvider.h"
#include "core/Settings.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <winrt/Windows.UI.Notifications.h>

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRect>
#include <QSaveFile>
#include <QStringList>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace {

constexpr wchar_t kNotificationSettingsKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Notifications\\Settings";

using winrt::Windows::ApplicationModel::AppInfo;
using winrt::Windows::UI::Notifications::AdaptiveNotificationText;
using winrt::Windows::UI::Notifications::KnownNotificationBindings;
using winrt::Windows::UI::Notifications::NotificationBinding;
using winrt::Windows::UI::Notifications::NotificationKinds;
using winrt::Windows::UI::Notifications::UserNotification;
using winrt::Windows::UI::Notifications::Management::UserNotificationListener;
using winrt::Windows::UI::Notifications::Management::UserNotificationListenerAccessStatus;

QString fromHString(const winrt::hstring &value)
{
    return QString::fromWCharArray(value.c_str(), static_cast<int>(value.size()));
}

QImage trimIconPadding(const QImage &source)
{
    if (source.isNull())
        return source;
    QImage img = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int width = img.width();
    const int height = img.height();
    int minX = width;
    int minY = height;
    int maxX = -1;
    int maxY = -1;
    bool hasAlpha = false;
    for (int y = 0; y < height; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < width; ++x) {
            const QRgb pixel = line[x];
            const int alpha = qAlpha(pixel);
            if (alpha < 250)
                hasAlpha = true;
            if (alpha > 16) {
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
        }
    }
    if (!hasAlpha) {
        // 不透明图标（白底等）：按四角背景色裁掉统一留白。
        const QRgb background = img.pixel(0, 0);
        const int bgR = qRed(background);
        const int bgG = qGreen(background);
        const int bgB = qBlue(background);
        minX = width;
        minY = height;
        maxX = -1;
        maxY = -1;
        for (int y = 0; y < height; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < width; ++x) {
                const QRgb pixel = line[x];
                const int diff = qAbs(qRed(pixel) - bgR) + qAbs(qGreen(pixel) - bgG)
                    + qAbs(qBlue(pixel) - bgB);
                if (diff > 24) {
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (y < minY) minY = y;
                    if (y > maxY) maxY = y;
                }
            }
        }
    }
    if (maxX < minX || maxY < minY)
        return img;
    const int w = maxX - minX + 1;
    const int h = maxY - minY + 1;
    if (w == width && h == height)
        return img;
    if (w * h > width * height * 4 / 5 && !hasAlpha)
        return img;
    const int x0 = qMax(0, minX - 1);
    const int y0 = qMax(0, minY - 1);
    const int x1 = qMin(width - 1, maxX + 1);
    const int y1 = qMin(height - 1, maxY + 1);
    return img.copy(QRect(x0, y0, x1 - x0 + 1, y1 - y0 + 1));
}

QByteArray readLogoBytes(const AppInfo &appInfo)
{
    try {
        const auto display = appInfo.DisplayInfo();
        const auto ref = display.GetLogo(winrt::Windows::Foundation::Size{48.0f, 48.0f});
        if (!ref)
            return {};
        const auto stream = ref.OpenReadAsync().get();
        if (!stream)
            return {};
        const uint64_t size = stream.Size();
        if (size == 0 || size > 4 * 1024 * 1024)
            return {};
        winrt::Windows::Storage::Streams::DataReader reader(stream.GetInputStreamAt(0));
        const uint32_t loaded = reader.LoadAsync(static_cast<uint32_t>(size)).get();
        if (loaded == 0)
            return {};
        std::vector<uint8_t> bytes(loaded);
        reader.ReadBytes(winrt::array_view<uint8_t>(bytes));
        return QByteArray(reinterpret_cast<const char *>(bytes.data()), static_cast<int>(bytes.size()));
    } catch (...) {
        return {};
    }
}

QString iconKeyForAppId(const QString &appId)
{
    const QByteArray digest =
        QCryptographicHash::hash(appId.toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
    return QStringLiteral("notifyapp-") + QString::fromLatin1(digest);
}

QVariantMap extractNotification(const UserNotification &notification,
                                QHash<QString, QString> &iconKeys,
                                QHash<QString, QByteArray> &iconDataCache)
{
    QVariantMap map;
    const uint32_t rawId = notification.Id();
    map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(rawId));

    QString appId;
    QString appName;
    QString iconKey;
    QByteArray iconData;
    try {
        const auto appInfo = notification.AppInfo();
        if (appInfo) {
            appId = fromHString(appInfo.AppUserModelId());
            const auto display = appInfo.DisplayInfo();
            if (display)
                appName = fromHString(display.DisplayName());
        }
    } catch (...) {
    }

    if (!appId.isEmpty()) {
        if (!iconKeys.contains(appId)) {
            QByteArray bytes;
            try {
                const auto appInfo = notification.AppInfo();
                if (appInfo)
                    bytes = readLogoBytes(appInfo);
            } catch (...) {
            }
            const QString key = bytes.isEmpty() ? QString() : iconKeyForAppId(appId);
            iconKeys.insert(appId, key);
            iconDataCache.insert(appId, bytes);
        }
        iconKey = iconKeys.value(appId);
        iconData = iconDataCache.value(appId);
    }

    QStringList texts;
    try {
        const auto notificationData = notification.Notification();
        if (notificationData) {
            const auto visual = notificationData.Visual();
            if (visual) {
                const auto readBinding = [&texts](const NotificationBinding &binding) {
                    if (!binding)
                        return;
                    const auto elements = binding.GetTextElements();
                    const uint32_t count = elements.Size();
                    for (uint32_t i = 0; i < count; ++i) {
                        const auto element = elements.GetAt(i);
                        const QString text = fromHString(element.Text());
                        if (!text.trimmed().isEmpty())
                            texts.append(text);
                    }
                };
                readBinding(visual.GetBinding(KnownNotificationBindings::ToastGeneric()));
                if (texts.isEmpty()) {
                    const auto bindings = visual.Bindings();
                    const uint32_t count = bindings.Size();
                    for (uint32_t i = 0; i < count && texts.isEmpty(); ++i) {
                        try {
                            readBinding(bindings.GetAt(i));
                        } catch (...) {
                        }
                    }
                }
            }
        }
    } catch (...) {
    }

    qint64 unixSeconds = QDateTime::currentSecsSinceEpoch();
    try {
        const qint64 ticks = notification.CreationTime().time_since_epoch().count();
        if (ticks > 0)
            unixSeconds = ticks / 10000000LL - 11644473600LL;
    } catch (...) {
    }

    map.insert(QStringLiteral("appId"), appId);
    map.insert(QStringLiteral("appName"),
               appName.isEmpty() ? (appId.isEmpty() ? QStringLiteral("通知") : appId) : appName);
    map.insert(QStringLiteral("title"), texts.value(0));
    map.insert(QStringLiteral("body"), texts.mid(1).join(QStringLiteral("\n")));
    map.insert(QStringLiteral("timeText"), QDateTime::fromSecsSinceEpoch(unixSeconds).toString(QStringLiteral("HH:mm")));
    map.insert(QStringLiteral("timestamp"), unixSeconds);
    map.insert(QStringLiteral("iconKey"), iconKey);
    map.insert(QStringLiteral("iconData"), iconData);
    return map;
}

QString bannerBackupPath()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("notify-banner-backup.json"));
}

QString historyFilePath()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("notification-history.json"));
}

constexpr int kMaxHistoryEntries = 100;

QJsonObject readBannerBackup()
{
    QFile file(bannerBackupPath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    return doc.isObject() ? doc.object() : QJsonObject();
}

void writeBannerBackup(const QJsonObject &backup)
{
    QSaveFile file(bannerBackupPath());
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(backup).toJson(QJsonDocument::Compact));
    file.commit();
}

bool readShowBanner(HKEY key, int *value)
{
    DWORD type = 0;
    DWORD data = 0;
    DWORD size = sizeof(data);
    const LONG rc = RegQueryValueExW(key, L"ShowBanner", nullptr, &type,
                                     reinterpret_cast<LPBYTE>(&data), &size);
    if (rc != ERROR_SUCCESS || type != REG_DWORD)
        return false;
    if (value)
        *value = static_cast<int>(data);
    return true;
}

void writeShowBanner(HKEY key, int value)
{
    const DWORD data = static_cast<DWORD>(value);
    RegSetValueExW(key, L"ShowBanner", 0, REG_DWORD,
                   reinterpret_cast<const BYTE *>(&data), sizeof(data));
}

bool isNativeBatteryToast(const QVariantMap &map)
{
    const QString appId = map.value(QStringLiteral("appId")).toString().toLower();
    if (appId.startsWith(QStringLiteral("tender.")))
        return false;
    const QString title = map.value(QStringLiteral("title")).toString();
    const QString body = map.value(QStringLiteral("body")).toString();
    const QString lowerTitle = title.toLower();
    const QString lowerBody = body.toLower();
    return title.contains(QStringLiteral("低电量"))
        || title.contains(QStringLiteral("电量不足"))
        || lowerTitle.contains(QStringLiteral("low battery"))
        || lowerTitle.contains(QStringLiteral("battery low"))
        || lowerTitle.contains(QStringLiteral("battery critically low"))
        || body.contains(QStringLiteral("低电量"))
        || body.contains(QStringLiteral("电量不足"))
        || lowerBody.contains(QStringLiteral("low battery"))
        || lowerBody.contains(QStringLiteral("battery low"))
        || lowerBody.contains(QStringLiteral("battery critically low"));
}

QString accessStatusName(UserNotificationListenerAccessStatus status)
{
    switch (status) {
    case UserNotificationListenerAccessStatus::Allowed:
        return QStringLiteral("allowed");
    case UserNotificationListenerAccessStatus::Denied:
        return QStringLiteral("denied");
    default:
        return QStringLiteral("unspecified");
    }
}

} // namespace

NotificationService::NotificationService(Settings *settings, IconStore *icons, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_icons(icons)
{
    m_bannerTimer.setInterval(2000);
    connect(&m_bannerTimer, &QTimer::timeout, this, [this]() {
        if (m_active)
            suppressNativeBanners(m_settings);
    });
    loadHistory();
}

void NotificationService::loadHistory()
{
    QFile file(historyFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray())
        return;
    m_history.clear();
    const QJsonArray rows = doc.array();
    for (const QJsonValue &value : rows) {
        if (m_history.size() >= kMaxHistoryEntries)
            break;
        const QVariantMap map = value.toObject().toVariantMap();
        if (map.value(QStringLiteral("key")).toString().isEmpty())
            continue;
        m_history.append(map);
    }
}

void NotificationService::saveHistory()
{
    QJsonArray rows;
    for (const QVariant &value : m_history)
        rows.append(QJsonObject::fromVariantMap(value.toMap()));
    QSaveFile file(historyFilePath());
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(rows).toJson(QJsonDocument::Compact));
    file.commit();
}

void NotificationService::prependHistoryEntry(const QVariantMap &raw)
{
    const uint id = raw.value(QStringLiteral("id")).toUInt();
    qint64 timestamp = raw.value(QStringLiteral("timestamp")).toLongLong();
    if (timestamp <= 0)
        timestamp = QDateTime::currentSecsSinceEpoch();
    QString key = raw.value(QStringLiteral("key")).toString();
    if (key.isEmpty())
        key = QStringLiteral("sys:%1:%2").arg(id).arg(timestamp);

    QVariantMap entry;
    entry.insert(QStringLiteral("key"), key);
    entry.insert(QStringLiteral("id"), QVariant::fromValue<uint>(id));
    entry.insert(QStringLiteral("appId"), raw.value(QStringLiteral("appId")).toString());
    entry.insert(QStringLiteral("appName"), raw.value(QStringLiteral("appName")).toString());
    entry.insert(QStringLiteral("title"), raw.value(QStringLiteral("title")).toString());
    entry.insert(QStringLiteral("body"), raw.value(QStringLiteral("body")).toString());
    entry.insert(QStringLiteral("timeText"), raw.value(QStringLiteral("timeText")).toString());
    entry.insert(QStringLiteral("iconKey"), raw.value(QStringLiteral("iconKey")).toString());
    entry.insert(QStringLiteral("timestamp"), timestamp);
    const QString kind = raw.value(QStringLiteral("kind")).toString();
    if (!kind.isEmpty())
        entry.insert(QStringLiteral("kind"), kind);
    for (const char *extra : {"batteryPercent", "batteryThreshold"}) {
        const QString field = QString::fromLatin1(extra);
        if (raw.contains(field))
            entry.insert(field, raw.value(field));
    }

    for (int i = m_history.size() - 1; i >= 0; --i) {
        if (m_history.at(i).toMap().value(QStringLiteral("key")).toString() == key)
            m_history.removeAt(i);
    }
    m_history.prepend(entry);
    while (m_history.size() > kMaxHistoryEntries)
        m_history.removeLast();
}

void NotificationService::removeHistoryEntry(const QString &key)
{
    for (int i = 0; i < m_history.size(); ++i) {
        if (m_history.at(i).toMap().value(QStringLiteral("key")).toString() == key) {
            m_history.removeAt(i);
            saveHistory();
            emit historyChanged();
            return;
        }
    }
}

void NotificationService::clearHistory()
{
    if (m_history.isEmpty())
        return;
    m_history.clear();
    saveHistory();
    emit historyChanged();
}

NotificationService::~NotificationService()
{
    shutdown();
}

void NotificationService::suppressNativeBanners(Settings *settings)
{
    Q_UNUSED(settings);
    QJsonObject backup = readBannerBackup();
    QJsonObject apps = backup.value(QStringLiteral("apps")).toObject();

    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kNotificationSettingsKey, 0,
                      KEY_READ | KEY_WRITE | KEY_ENUMERATE_SUB_KEYS, &root) != ERROR_SUCCESS)
        return;

    DWORD index = 0;
    wchar_t name[512];
    for (;;) {
        DWORD nameLen = 512;
        FILETIME written{};
        const LONG rc = RegEnumKeyExW(root, index++, name, &nameLen, nullptr, nullptr, nullptr, &written);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            continue;
        const QString appId = QString::fromWCharArray(name, static_cast<int>(nameLen));
        HKEY appKey = nullptr;
        if (RegOpenKeyExW(root, name, 0, KEY_READ | KEY_WRITE, &appKey) != ERROR_SUCCESS)
            continue;

        int existing = 0;
        const bool had = readShowBanner(appKey, &existing);
        if (!apps.contains(appId))
            apps.insert(appId, had ? existing : -1);
        if (!had || existing != 0)
            writeShowBanner(appKey, 0);
        RegCloseKey(appKey);
    }
    RegCloseKey(root);

    backup.insert(QStringLiteral("apps"), apps);
    writeBannerBackup(backup);
}

void NotificationService::restoreNativeBanners(Settings *settings)
{
    Q_UNUSED(settings);
    const QString path = bannerBackupPath();
    if (!QFile::exists(path))
        return;
    const QJsonObject apps = readBannerBackup().value(QStringLiteral("apps")).toObject();

    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kNotificationSettingsKey, 0,
                      KEY_READ | KEY_WRITE, &root) == ERROR_SUCCESS) {
        for (auto it = apps.begin(); it != apps.end(); ++it) {
            HKEY appKey = nullptr;
            const std::wstring subKey = it.key().toStdWString();
            if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_READ | KEY_WRITE, &appKey) != ERROR_SUCCESS)
                continue;
            const int previous = it.value().toInt();
            if (previous < 0)
                RegDeleteValueW(appKey, L"ShowBanner");
            else
                writeShowBanner(appKey, previous);
            RegCloseKey(appKey);
        }
        RegCloseKey(root);
    }
    QFile::remove(path);
}

bool NotificationService::openAppByAumid(const QString &aumid)
{
    if (aumid.isEmpty())
        return false;
    IApplicationActivationManager *manager = nullptr;
    const HRESULT hr = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr,
                                        CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&manager));
    if (SUCCEEDED(hr) && manager) {
        DWORD pid = 0;
        const std::wstring wid = aumid.toStdWString();
        const HRESULT activated =
            manager->ActivateApplication(wid.c_str(), nullptr, AO_NONE, &pid);
        manager->Release();
        if (SUCCEEDED(activated))
            return true;
    }
    const QString param = QStringLiteral("shell:AppsFolder\\") + aumid;
    const std::wstring params = param.toStdWString();
    const HINSTANCE res = ShellExecuteW(nullptr, L"open", L"explorer.exe",
                                        params.c_str(), nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(res) > 32;
}

bool NotificationService::probeToFile(const QString &file)
{
    std::atomic<bool> ok{false};
    std::thread worker([&file, &ok]() {
        QJsonObject root;
        bool initialized = false;
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            initialized = true;
            const auto listener = UserNotificationListener::Current();
            const auto status = listener.GetAccessStatus();
            root.insert(QStringLiteral("access"), accessStatusName(status));
            QJsonArray rows;
            if (status == UserNotificationListenerAccessStatus::Allowed) {
                const auto notifications =
                    listener.GetNotificationsAsync(NotificationKinds::Toast).get();
                QHash<QString, QString> iconKeys;
                QHash<QString, QByteArray> iconData;
                const uint32_t count = notifications.Size();
                for (uint32_t i = 0; i < count; ++i) {
                    const QVariantMap map =
                        extractNotification(notifications.GetAt(i), iconKeys, iconData);
                    QJsonObject row;
                    row.insert(QStringLiteral("id"), static_cast<double>(map.value(QStringLiteral("id")).toUInt()));
                    row.insert(QStringLiteral("appId"), map.value(QStringLiteral("appId")).toString());
                    row.insert(QStringLiteral("appName"), map.value(QStringLiteral("appName")).toString());
                    row.insert(QStringLiteral("title"), map.value(QStringLiteral("title")).toString());
                    row.insert(QStringLiteral("body"), map.value(QStringLiteral("body")).toString());
                    row.insert(QStringLiteral("time"), map.value(QStringLiteral("timeText")).toString());
                    row.insert(QStringLiteral("hasIcon"), !map.value(QStringLiteral("iconData")).toByteArray().isEmpty());
                    rows.append(row);
                }
            }
            root.insert(QStringLiteral("notifications"), rows);
            ok.store(true);
        } catch (const winrt::hresult_error &e) {
            root.insert(QStringLiteral("error"), QStringLiteral("0x%1 %2")
                                                     .arg(static_cast<quint32>(e.code()), 8, 16, QLatin1Char('0'))
                                                     .arg(fromHString(e.message())));
        } catch (const std::exception &e) {
            root.insert(QStringLiteral("error"), QString::fromUtf8(e.what()));
        } catch (...) {
            root.insert(QStringLiteral("error"), QStringLiteral("unknown error"));
        }
        if (initialized) {
            try {
                winrt::uninit_apartment();
            } catch (...) {
            }
        }
        QFile out(file);
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    });
    if (worker.joinable())
        worker.join();
    return ok.load();
}

void NotificationService::startWorker()
{
    if (m_thread.joinable())
        m_thread.join();
    m_busy = true;
    m_error.clear();
    m_baselined = false;
    m_seenIds.clear();
    const bool hadCards = !m_notifications.isEmpty();
    m_notifications.clear();
    if (hadCards)
        emit notificationsChanged();
    emit stateChanged();

    m_stop.store(false);
    try {
        m_thread = std::thread([this]() { workerMain(); });
    } catch (...) {
        m_busy = false;
        m_error = QStringLiteral("无法启动通知监听线程");
        emit stateChanged();
    }
}

void NotificationService::stopWorker()
{
    m_stop.store(true);
    {
        QMutexLocker locker(&m_queueMutex);
        m_queueWake.wakeAll();
    }
    if (m_thread.joinable())
        m_thread.join();
    m_stop.store(false);
}

void NotificationService::setEnabled(bool enabled)
{
    if (enabled) {
        if (m_active || m_busy || m_shutdown)
            return;
        startWorker();
        return;
    }

    stopWorker();
    m_bannerTimer.stop();
    restoreNativeBanners(m_settings);
    const bool hadCards = !m_notifications.isEmpty();
    m_active = false;
    m_busy = false;
    m_error.clear();
    m_baselined = false;
    m_seenIds.clear();
    m_notifications.clear();
    m_settings->setNotifyTakeover(false);
    if (hadCards)
        emit notificationsChanged();
    emit stateChanged();
}

void NotificationService::shutdown()
{
    if (m_shutdown)
        return;
    m_shutdown = true;
    stopWorker();
    m_bannerTimer.stop();
    restoreNativeBanners(m_settings);
    const bool hadCards = !m_notifications.isEmpty();
    m_active = false;
    m_busy = false;
    m_baselined = false;
    m_seenIds.clear();
    m_notifications.clear();
    if (hadCards)
        emit notificationsChanged();
    emit stateChanged();
}

void NotificationService::dismiss(uint id, bool activate)
{
    QString appId;
    bool hadCard = false;
    for (int i = 0; i < m_notifications.size(); ++i) {
        const QVariantMap map = m_notifications.at(i).toMap();
        if (map.value(QStringLiteral("id")).toUInt() == id) {
            appId = map.value(QStringLiteral("appId")).toString();
            m_notifications.removeAt(i);
            hadCard = true;
            break;
        }
    }
    if (activate && !appId.isEmpty())
        openAppByAumid(appId);

    if (id == 0) {
        // Locally injected test notification.
        if (hadCard)
            emit notificationsChanged();
        return;
    }

    if (m_active) {
        QMutexLocker locker(&m_queueMutex);
        m_pendingRemovals.append(id);
        m_queueWake.wakeAll();
    }
    if (hadCard)
        emit notificationsChanged();
}

void NotificationService::hide(uint id)
{
    for (int i = 0; i < m_notifications.size(); ++i) {
        if (m_notifications.at(i).toMap().value(QStringLiteral("id")).toUInt() == id) {
            m_notifications.removeAt(i);
            emit notificationsChanged();
            return;
        }
    }
}

void NotificationService::injectTestNotification()
{
    for (int i = m_notifications.size() - 1; i >= 0; --i) {
        if (m_notifications.at(i).toMap().value(QStringLiteral("appId")).toString()
            == QStringLiteral("Tender.Test"))
            m_notifications.removeAt(i);
    }
    QVariantMap map;
    const QDateTime now = QDateTime::currentDateTime();
    map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
    map.insert(QStringLiteral("appId"), QStringLiteral("Tender.Test"));
    map.insert(QStringLiteral("appName"), QStringLiteral("Tender"));
    map.insert(QStringLiteral("title"), QStringLiteral("自定义系统通知"));
    map.insert(QStringLiteral("body"), QStringLiteral("点击卡片打开来源应用，Get It 收起这条通知。"));
    map.insert(QStringLiteral("timeText"), now.toString(QStringLiteral("HH:mm")));
    map.insert(QStringLiteral("timestamp"), now.toSecsSinceEpoch());
    map.insert(QStringLiteral("key"), QStringLiteral("test:%1").arg(now.toMSecsSinceEpoch()));
    map.insert(QStringLiteral("iconKey"), QString());
    m_notifications.prepend(map);
    prependHistoryEntry(map);
    saveHistory();
    emit notificationsChanged();
    emit historyChanged();
}

void NotificationService::injectBatteryNotification(int percent, int threshold)
{
    for (int i = m_notifications.size() - 1; i >= 0; --i) {
        if (m_notifications.at(i).toMap().value(QStringLiteral("kind")).toString()
            == QStringLiteral("battery"))
            m_notifications.removeAt(i);
    }
    QVariantMap map;
    const QDateTime now = QDateTime::currentDateTime();
    map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
    map.insert(QStringLiteral("kind"), QStringLiteral("battery"));
    map.insert(QStringLiteral("appId"), QStringLiteral("Tender.Battery"));
    map.insert(QStringLiteral("appName"), QStringLiteral("电池"));
    map.insert(QStringLiteral("title"), QStringLiteral("电量不足"));
    map.insert(QStringLiteral("body"),
               QStringLiteral("剩余 %1%，低于 %2% 下限").arg(percent).arg(threshold));
    map.insert(QStringLiteral("timeText"), now.toString(QStringLiteral("HH:mm")));
    map.insert(QStringLiteral("timestamp"), now.toSecsSinceEpoch());
    map.insert(QStringLiteral("key"), QStringLiteral("battery:%1").arg(now.toMSecsSinceEpoch()));
    map.insert(QStringLiteral("iconKey"), QString());
    map.insert(QStringLiteral("batteryPercent"), percent);
    map.insert(QStringLiteral("batteryThreshold"), threshold);
    m_notifications.prepend(map);
    prependHistoryEntry(map);
    saveHistory();
    emit notificationsChanged();
    emit historyChanged();
}

void NotificationService::workerMain()
{
    bool initialized = false;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        initialized = true;
        const auto listener = UserNotificationListener::Current();
        UserNotificationListenerAccessStatus status = listener.GetAccessStatus();
        if (status != UserNotificationListenerAccessStatus::Allowed) {
            try {
                status = listener.RequestAccessAsync().get();
            } catch (const winrt::hresult_error &e) {
                const QString message = QStringLiteral("请求通知访问权限失败（0x%1）")
                                            .arg(static_cast<quint32>(e.code()), 8, 16, QLatin1Char('0'));
                QMetaObject::invokeMethod(this, [this, message]() { onWorkerError(message); },
                                          Qt::QueuedConnection);
                if (initialized) {
                    try {
                        winrt::uninit_apartment();
                    } catch (...) {
                    }
                }
                return;
            }
        }
        if (status != UserNotificationListenerAccessStatus::Allowed) {
            const QString message = status == UserNotificationListenerAccessStatus::Denied
                ? QStringLiteral("Windows 通知访问权限被拒绝，请在 设置 → 隐私和安全性 → 通知 中允许 Tender")
                : QStringLiteral("尚未授予 Windows 通知访问权限");
            QMetaObject::invokeMethod(this, [this, message]() { onWorkerError(message); },
                                      Qt::QueuedConnection);
            if (initialized) {
                try {
                    winrt::uninit_apartment();
                } catch (...) {
                }
            }
            return;
        }

        QMetaObject::invokeMethod(this, [this]() { onWorkerAccessible(); }, Qt::QueuedConnection);

        QHash<uint, QVariantMap> cache;
        QHash<QString, QString> iconKeys;
        QHash<QString, QByteArray> iconDataCache;
        QSet<uint> lastIds;
        bool firstPoll = true;

        while (!m_stop.load()) {
            QList<uint> removals;
            {
                QMutexLocker locker(&m_queueMutex);
                removals.swap(m_pendingRemovals);
            }
            for (uint id : removals) {
                try {
                    listener.RemoveNotification(id);
                } catch (...) {
                }
            }

            QVariantList snapshot;
            QSet<uint> currentIds;
            try {
                const auto notifications =
                    listener.GetNotificationsAsync(NotificationKinds::Toast).get();
                const uint32_t count = notifications.Size();
                for (uint32_t i = 0; i < count; ++i) {
                    const auto notification = notifications.GetAt(i);
                    const uint id = notification.Id();
                    currentIds.insert(id);
                    auto it = cache.find(id);
                    if (it == cache.end()) {
                        it = cache.insert(id, extractNotification(notification, iconKeys, iconDataCache));
                    }
                    snapshot.append(it.value());
                }
            } catch (...) {
            }
            for (auto it = cache.begin(); it != cache.end();) {
                if (!currentIds.contains(it.key()))
                    it = cache.erase(it);
                else
                    ++it;
            }

            if (firstPoll || currentIds != lastIds) {
                firstPoll = false;
                lastIds = currentIds;
                QMetaObject::invokeMethod(this, [this, snapshot]() { handlePoll(snapshot); },
                                          Qt::QueuedConnection);
            }

            QMutexLocker locker(&m_queueMutex);
            if (!m_stop.load() && m_pendingRemovals.isEmpty())
                m_queueWake.wait(&m_queueMutex, 250);
        }
    } catch (const winrt::hresult_error &e) {
        const QString message = QStringLiteral("通知监听失败（0x%1）")
                                    .arg(static_cast<quint32>(e.code()), 8, 16, QLatin1Char('0'));
        QMetaObject::invokeMethod(this, [this, message]() { onWorkerError(message); },
                                  Qt::QueuedConnection);
    } catch (...) {
        QMetaObject::invokeMethod(this, [this]() {
            onWorkerError(QStringLiteral("通知监听失败"));
        }, Qt::QueuedConnection);
    }
    if (initialized) {
        try {
            winrt::uninit_apartment();
        } catch (...) {
        }
    }
}

void NotificationService::onWorkerAccessible()
{
    if (m_shutdown)
        return;
    m_busy = false;
    m_active = true;
    m_error.clear();
    m_settings->setNotifyTakeover(true);
    suppressNativeBanners(m_settings);
    m_bannerTimer.start();
    emit stateChanged();
}

void NotificationService::onWorkerError(const QString &message)
{
    if (m_shutdown)
        return;
    m_busy = false;
    m_active = false;
    m_error = message;
    m_bannerTimer.stop();
    restoreNativeBanners(m_settings);
    m_settings->setNotifyTakeover(false);
    emit stateChanged();
}

void NotificationService::handlePoll(const QVariantList &items)
{
    QVariantList cleaned;
    QSet<uint> currentIds;
    for (const QVariant &value : items) {
        QVariantMap map = value.toMap();
        // When Tender owns low-battery alerts, drop the native Windows toast
        // if the listener still surfaces it (avoids a duplicate card).
        if (m_settings && m_settings->batteryTakeover() && isNativeBatteryToast(map))
            continue;
        const QByteArray iconData = map.take(QStringLiteral("iconData")).toByteArray();
        const QString iconKey = map.value(QStringLiteral("iconKey")).toString();
        if (!iconKey.isEmpty() && !iconData.isEmpty() && !m_registeredIcons.contains(iconKey)) {
            const QImage image = trimIconPadding(QImage::fromData(iconData));
            if (!image.isNull() && m_icons) {
                m_icons->setImage(iconKey, image);
                m_registeredIcons.insert(iconKey);
            }
        }
        const uint id = map.value(QStringLiteral("id")).toUInt();
        const QString appId = map.value(QStringLiteral("appId")).toString();
        if (!appId.isEmpty())
            m_appIds.insert(id, appId);
        currentIds.insert(id);
        cleaned.append(map);
    }

    if (!m_baselined) {
        m_baselined = true;
        QList<QVariantMap> seed;
        for (const QVariant &value : cleaned) {
            const QVariantMap map = value.toMap();
            m_seenIds.insert(map.value(QStringLiteral("id")).toUInt());
            seed.append(map);
        }
        if (!seed.isEmpty()) {
            std::sort(seed.begin(), seed.end(), [](const QVariantMap &a, const QVariantMap &b) {
                return a.value(QStringLiteral("timestamp")).toLongLong()
                    < b.value(QStringLiteral("timestamp")).toLongLong();
            });
            for (const QVariantMap &map : seed)
                prependHistoryEntry(map);
            saveHistory();
            emit historyChanged();
        }
        return;
    }

    bool changed = false;
    QList<QVariantMap> fresh;
    for (auto it = m_seenIds.begin(); it != m_seenIds.end();) {
        if (!currentIds.contains(*it))
            it = m_seenIds.erase(it);
        else
            ++it;
    }
    for (int i = m_notifications.size() - 1; i >= 0; --i) {
        const uint id = m_notifications.at(i).toMap().value(QStringLiteral("id")).toUInt();
        if (!currentIds.contains(id)) {
            m_notifications.removeAt(i);
            changed = true;
        }
    }
    for (const QVariant &value : cleaned) {
        const QVariantMap map = value.toMap();
        const uint id = map.value(QStringLiteral("id")).toUInt();
        if (!m_seenIds.contains(id)) {
            m_seenIds.insert(id);
            m_notifications.prepend(map);
            fresh.append(map);
            changed = true;
        }
    }
    if (!fresh.isEmpty()) {
        std::sort(fresh.begin(), fresh.end(), [](const QVariantMap &a, const QVariantMap &b) {
            return a.value(QStringLiteral("timestamp")).toLongLong()
                < b.value(QStringLiteral("timestamp")).toLongLong();
        });
        for (const QVariantMap &map : fresh)
            prependHistoryEntry(map);
        saveHistory();
        emit historyChanged();
    }
    if (changed)
        emit notificationsChanged();
}
