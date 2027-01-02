#include "core/Settings.h"

#include "core/BatteryAlertService.h"
#include "core/IntendStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>

namespace {
const QString kAccent = QStringLiteral("violet");
const QString kHotkeyStart = QStringLiteral("win");
const QString kHotkeyCharms = QStringLiteral("win+c");
const QString kTaskbarNative = QStringLiteral("native");
const QString kTaskbarMetro = QStringLiteral("metro");

QStringList normalizeStartCardOrder(const QStringList &input)
{
    static const QStringList defaults = {
        QStringLiteral("clock"), QStringLiteral("weather"),
        QStringLiteral("state"), QStringLiteral("reminder"),
        QStringLiteral("lock"), QStringLiteral("usage"),
        QStringLiteral("away"), QStringLiteral("help")
    };
    QStringList out;
    for (const QString &id : input) {
        if (defaults.contains(id) && !out.contains(id))
            out.append(id);
    }
    for (const QString &id : defaults) {
        if (!out.contains(id))
            out.append(id);
    }
    return out;
}

QStringList defaultStartCardLayout()
{
    // User's current Start screen card arrangement (2027-01-02): top row
    // clock / weather / usage / lock, second row reminder / state / away / help.
    return {
        QStringLiteral("clock:0:0"), QStringLiteral("weather:264:0"),
        QStringLiteral("usage:590:0"), QStringLiteral("lock:869:0"),
        QStringLiteral("reminder:0:264"), QStringLiteral("state:264:264"),
        QStringLiteral("away:516:264"), QStringLiteral("help:800:264")
    };
}

QStringList normalizeTrayOrder(const QStringList &input)
{
    static const QStringList defaults = {
        QStringLiteral("volume"), QStringLiteral("brightness"),
        QStringLiteral("connectivity"), QStringLiteral("battery")
    };
    QStringList out;
    for (const QString &id : input) {
        if (defaults.contains(id) && !out.contains(id))
            out.append(id);
    }
    for (const QString &id : defaults) {
        if (!out.contains(id))
            out.append(id);
    }
    return out;
}

QStringList normalizeStartCardLayout(const QStringList &input)
{
    static const QStringList allowed = {
        QStringLiteral("clock"), QStringLiteral("reminder"),
        QStringLiteral("away"), QStringLiteral("weather"),
        QStringLiteral("state"), QStringLiteral("lock"), QStringLiteral("usage"),
        QStringLiteral("help")
    };
    QStringList out;
    QSet<QString> seen;
    for (const QString &item : input) {
        const QStringList parts = item.split(QLatin1Char(':'));
        if (parts.size() != 3)
            continue;
        const QString id = parts.at(0);
        if (!allowed.contains(id) || seen.contains(id))
            continue;
        bool okX = false;
        bool okY = false;
        const int x = parts.at(1).toInt(&okX);
        const int y = parts.at(2).toInt(&okY);
        if (!okX || !okY)
            continue;
        seen.insert(id);
        out.append(QStringLiteral("%1:%2:%3").arg(id).arg(x).arg(y));
    }
    return out;
}

QStringList normalizeAppOrder(const QStringList &input)
{
    QStringList out;
    QSet<QString> seen;
    for (const QString &item : input) {
        const QString id = item.trimmed();
        if (id.isEmpty() || seen.contains(id))
            continue;
        seen.insert(id);
        out.append(id);
    }
    return out;
}

void copyDirectoryFiles(const QString &from, const QString &to)
{
    QDir src(from);
    if (!src.exists())
        return;
    QDir().mkpath(to);
    const QStringList entries = src.entryList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QString &name : entries) {
        const QString target = QDir(to).filePath(name);
        if (!QFileInfo::exists(target))
            QFile::copy(src.filePath(name), target);
    }
}

// Stored as "x,y"; QSettings adds its own quotes around the comma value.
QPoint readPointSetting(const QSettings &settings, const QString &key)
{
    const QString raw = settings.value(key, QString()).toString();
    const QStringList parts = raw.split(QLatin1Char(','));
    if (parts.size() != 2)
        return QPoint(-100000, -100000);
    bool okX = false;
    bool okY = false;
    const int x = parts.at(0).trimmed().toInt(&okX);
    const int y = parts.at(1).trimmed().toInt(&okY);
    if (!okX || !okY)
        return QPoint(-100000, -100000);
    return QPoint(x, y);
}
} // namespace

Settings::Settings(QObject *parent)
    : QObject(parent)
    , m_settings(configFile(), QSettings::IniFormat)
{
    migrateLegacyFeelConfig();
    // Re-assert the autostart entry on the renamed executable and remove legacy names.
    if (autostart())
        writeAutostartRegistry(true);
}

void Settings::migrateLegacyFeelConfig()
{
    if (m_settings.value(QStringLiteral("feel.migratedLegacy"), false).toBool())
        return;
    // Only when no feel.* key has been written yet (never override user data).
    const QStringList keys = m_settings.allKeys();
    for (const QString &key : keys) {
        if (key.startsWith(QStringLiteral("feel.")))
            return;
    }
    QString legacyPath = qEnvironmentVariable("TENDER_LEGACY_FEEL_CONFIG");
    if (legacyPath.isEmpty()) {
        // Isolated config dirs (tests/scratch) must never pull the real user's
        // legacy Feel config from %APPDATA%.
        if (!qEnvironmentVariable("TENDER_CONFIG_DIR").isEmpty())
            return;
        const QString appData = qEnvironmentVariable("APPDATA");
        if (appData.isEmpty())
            return;
        legacyPath = QDir(appData).filePath(QStringLiteral("Feel/config.json"));
    }
    QFile file(legacyPath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return;
    const QJsonObject root = doc.object();
    auto lookup = [&root](const QString &group, const QString &name) -> QJsonValue {
        const QJsonValue nested = root.value(group).toObject().value(name);
        if (!nested.isUndefined() && !nested.isNull())
            return nested;
        return root.value(group + QLatin1Char('/') + name);
    };
    auto asBool = [](const QJsonValue &v) -> bool {
        if (v.isBool())
            return v.toBool();
        if (v.isDouble())
            return v.toInt() != 0;
        if (v.isString())
            return QString::compare(v.toString(), QStringLiteral("true"), Qt::CaseInsensitive) == 0;
        return false;
    };

    bool migrated = false;
    if (const QJsonValue v = lookup(QStringLiteral("Player"), QStringLiteral("SeekStepSec")); v.isDouble()) {
        setFeelSeekStepSec(v.toInt());
        migrated = true;
    }
    if (const QJsonValue v = lookup(QStringLiteral("Player"), QStringLiteral("VolumeStepPct")); v.isDouble()) {
        setFeelVolumeStepPct(v.toInt());
        migrated = true;
    }
    if (const QJsonValue v = lookup(QStringLiteral("Player"), QStringLiteral("Volume")); v.isDouble()) {
        setFeelVolume(v.toInt());
        migrated = true;
    }
    if (const QJsonValue v = lookup(QStringLiteral("Player"), QStringLiteral("PlayMode")); v.isString()) {
        setFeelPlayMode(v.toString());
        migrated = true;
    }
    if (const QJsonValue v = lookup(QStringLiteral("Player"), QStringLiteral("Speed")); v.isDouble()) {
        setFeelSpeed(v.toDouble());
        migrated = true;
    }
    if (const QJsonValue v = lookup(QStringLiteral("Library"), QStringLiteral("SortMode")); v.isString()) {
        setFeelSortMode(v.toString());
        migrated = true;
    }
    if (const QJsonValue v = lookup(QStringLiteral("Library"), QStringLiteral("OcrEnabled")); !v.isUndefined() && !v.isNull()) {
        setFeelOcrEnabled(asBool(v));
        migrated = true;
    }
    if (const QJsonValue v = lookup(QStringLiteral("Files"), QStringLiteral("DirectDelete")); !v.isUndefined() && !v.isNull()) {
        setFeelDirectDelete(asBool(v));
        migrated = true;
    }
    if (const QJsonValue v = lookup(QStringLiteral("Shortcuts"), QStringLiteral("Custom")); !v.isUndefined() && !v.isNull()) {
        QStringList entries;
        if (v.isArray()) {
            const QJsonArray arr = v.toArray();
            for (const QJsonValue &item : arr) {
                if (item.isString()) {
                    const QString s = item.toString().trimmed();
                    if (s.contains(QLatin1Char('=')))
                        entries.append(s);
                } else if (item.isObject()) {
                    const QJsonObject obj = item.toObject();
                    const QString id = obj.value(QStringLiteral("id")).toString();
                    const QString seq = obj.value(QStringLiteral("sequence")).toString(obj.value(QStringLiteral("key")).toString());
                    if (!id.isEmpty() && !seq.isEmpty())
                        entries.append(id + QLatin1Char('=') + seq);
                }
            }
        } else if (v.isObject()) {
            const QJsonObject obj = v.toObject();
            for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                if (it.value().isString() && !it.key().isEmpty())
                    entries.append(it.key() + QLatin1Char('=') + it.value().toString());
            }
        }
        if (!entries.isEmpty()) {
            setFeelShortcuts(entries);
            migrated = true;
        }
    }
    if (migrated)
        m_settings.setValue(QStringLiteral("feel.migratedLegacy"), true);
    m_settings.sync();
}

QString Settings::configDir()
{
    const QString overrideDir = qEnvironmentVariable("TENDER_CONFIG_DIR");
    if (!overrideDir.isEmpty()) {
        QDir().mkpath(overrideDir);
        return overrideDir;
    }
    const QString legacyOverride = qEnvironmentVariable("WAG_CONFIG_DIR");
    if (!legacyOverride.isEmpty()) {
        QDir().mkpath(legacyOverride);
        return legacyOverride;
    }

    const QString appData = qEnvironmentVariable("APPDATA");
    QString dir;
    QString legacyDir;
    if (!appData.isEmpty()) {
        dir = QDir(appData).filePath(QStringLiteral("Tender"));
        legacyDir = QDir(appData).filePath(QStringLiteral("Wag"));
    } else {
        dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    }

    static bool migrated = false;
    if (!migrated) {
        migrated = true;
        if (!legacyDir.isEmpty()) {
            const bool fresh = !QFileInfo::exists(QDir(dir).filePath(QStringLiteral("config.ini")))
                && !QFileInfo::exists(QDir(dir).filePath(QStringLiteral("states.json")))
                && !QFileInfo::exists(QDir(dir).filePath(QStringLiteral("routines.json")));
            if (fresh)
                copyDirectoryFiles(legacyDir, dir);
        }
    }
    QDir().mkpath(dir);
    return dir;
}

QString Settings::configFile()
{
    return QDir(configDir()).filePath(QStringLiteral("config.ini"));
}

QString Settings::accent() const
{
    return m_settings.value(QStringLiteral("accent"), kAccent).toString();
}

void Settings::setAccent(const QString &value)
{
    if (value.isEmpty() || accent() == value)
        return;
    m_settings.setValue(QStringLiteral("accent"), value);
    emit accentChanged();
}


QString Settings::themeMode() const
{
    const QString v = m_settings.value(QStringLiteral("theme.mode"), QStringLiteral("system")).toString();
    if (v == QStringLiteral("dark") || v == QStringLiteral("light"))
        return v;
    return QStringLiteral("system");
}

void Settings::setThemeMode(const QString &value)
{
    const QString v = (value == QStringLiteral("dark") || value == QStringLiteral("light"))
        ? value : QStringLiteral("system");
    if (themeMode() == v)
        return;
    m_settings.setValue(QStringLiteral("theme.mode"), v);
    emit themeModeChanged();
}

bool Settings::reducedMotion() const
{
    return m_settings.value(QStringLiteral("motion.reduced"), false).toBool();
}

void Settings::setReducedMotion(bool value)
{
    if (reducedMotion() == value)
        return;
    m_settings.setValue(QStringLiteral("motion.reduced"), value);
    emit reducedMotionChanged();
}

QString Settings::hotkeyStart() const
{
    return m_settings.value(QStringLiteral("hotkey.start"), kHotkeyStart).toString();
}

void Settings::setHotkeyStart(const QString &value)
{
    const QString v = (value == QStringLiteral("off")) ? value : QStringLiteral("win");
    if (hotkeyStart() == v)
        return;
    m_settings.setValue(QStringLiteral("hotkey.start"), v);
    emit hotkeyStartChanged();
}

QString Settings::hotkeyCharms() const
{
    return m_settings.value(QStringLiteral("hotkey.charms"), kHotkeyCharms).toString();
}

void Settings::setHotkeyCharms(const QString &value)
{
    const QString v = (value == QStringLiteral("off")) ? value : QStringLiteral("win+c");
    if (hotkeyCharms() == v)
        return;
    m_settings.setValue(QStringLiteral("hotkey.charms"), v);
    emit hotkeyCharmsChanged();
}

QString Settings::hotkeySettings() const
{
    const QString v = m_settings.value(QStringLiteral("hotkey.settings"),
                                       QStringLiteral("win+s")).toString();
    return v == QStringLiteral("off") ? v : QStringLiteral("win+s");
}

void Settings::setHotkeySettings(const QString &value)
{
    const QString v = (value == QStringLiteral("off")) ? value : QStringLiteral("win+s");
    if (hotkeySettings() == v)
        return;
    m_settings.setValue(QStringLiteral("hotkey.settings"), v);
    emit hotkeySettingsChanged();
}

QString Settings::hotkeyNotifications() const
{
    const QString v = m_settings.value(QStringLiteral("hotkey.notifications"),
                                       QStringLiteral("win+n")).toString();
    return v == QStringLiteral("off") ? v : QStringLiteral("win+n");
}

void Settings::setHotkeyNotifications(const QString &value)
{
    const QString v = (value == QStringLiteral("off")) ? value : QStringLiteral("win+n");
    if (hotkeyNotifications() == v)
        return;
    m_settings.setValue(QStringLiteral("hotkey.notifications"), v);
    emit hotkeyNotificationsChanged();
}

QString Settings::hotkeyRun() const
{
    const QString v = m_settings.value(QStringLiteral("hotkey.run"), QStringLiteral("win+r")).toString();
    return v == QStringLiteral("off") ? v : QStringLiteral("win+r");
}

void Settings::setHotkeyRun(const QString &value)
{
    const QString v = (value == QStringLiteral("off")) ? value : QStringLiteral("win+r");
    if (hotkeyRun() == v)
        return;
    m_settings.setValue(QStringLiteral("hotkey.run"), v);
    emit hotkeyRunChanged();
}

QString Settings::hotkeyTaskMgr() const
{
    const QString v = m_settings.value(QStringLiteral("hotkey.taskmgr"),
                                       QStringLiteral("win+t")).toString();
    return v == QStringLiteral("off") ? v : QStringLiteral("win+t");
}

void Settings::setHotkeyTaskMgr(const QString &value)
{
    const QString v = (value == QStringLiteral("off")) ? value : QStringLiteral("win+t");
    if (hotkeyTaskMgr() == v)
        return;
    m_settings.setValue(QStringLiteral("hotkey.taskmgr"), v);
    emit hotkeyTaskMgrChanged();
}

QString Settings::hotkeyExplorer() const
{
    const QString v = m_settings.value(QStringLiteral("hotkey.explorer"),
                                       QStringLiteral("win+e")).toString();
    return v == QStringLiteral("off") ? v : QStringLiteral("win+e");
}

void Settings::setHotkeyExplorer(const QString &value)
{
    const QString v = (value == QStringLiteral("off")) ? value : QStringLiteral("win+e");
    if (hotkeyExplorer() == v)
        return;
    m_settings.setValue(QStringLiteral("hotkey.explorer"), v);
    emit hotkeyExplorerChanged();
}

QString Settings::hotkeyClipboard() const
{
    const QString v = m_settings.value(QStringLiteral("hotkey.clipboard"),
                                       QStringLiteral("win+v")).toString();
    return v == QStringLiteral("off") ? v : QStringLiteral("win+v");
}

void Settings::setHotkeyClipboard(const QString &value)
{
    const QString v = (value == QStringLiteral("off")) ? value : QStringLiteral("win+v");
    if (hotkeyClipboard() == v)
        return;
    m_settings.setValue(QStringLiteral("hotkey.clipboard"), v);
    emit hotkeyClipboardChanged();
}

QString Settings::fileManagerLastPath() const
{
    return m_settings.value(QStringLiteral("fileManager.lastPath"), QString()).toString();
}

void Settings::setFileManagerLastPath(const QString &value)
{
    if (fileManagerLastPath() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.lastPath"), value);
    m_settings.sync();
}

QString Settings::fileManagerLastPickerDir() const
{
    return m_settings.value(QStringLiteral("fileManager.lastPickerDir"), QString()).toString();
}

void Settings::setFileManagerLastPickerDir(const QString &value)
{
    if (fileManagerLastPickerDir() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.lastPickerDir"), value);
    m_settings.sync();
}

QString Settings::fileManagerWindowGeometry() const
{
    return m_settings.value(QStringLiteral("fileManager.windowGeometry"), QString()).toString();
}

void Settings::setFileManagerWindowGeometry(const QString &value)
{
    if (fileManagerWindowGeometry() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.windowGeometry"), value);
    m_settings.sync();
}

QStringList Settings::fileManagerQuickAccess() const
{
    return m_settings.value(QStringLiteral("fileManager.quickAccess")).toStringList();
}

void Settings::setFileManagerQuickAccess(const QStringList &paths)
{
    if (fileManagerQuickAccess() == paths)
        return;
    m_settings.setValue(QStringLiteral("fileManager.quickAccess"), paths);
    m_settings.sync();
}

bool Settings::hasFileManagerQuickAccess() const
{
    return m_settings.contains(QStringLiteral("fileManager.quickAccess"));
}

QStringList Settings::fileManagerFrequent() const
{
    return m_settings.value(QStringLiteral("fileManager.frequent")).toStringList();
}

void Settings::setFileManagerFrequent(const QStringList &entries)
{
    if (fileManagerFrequent() == entries)
        return;
    m_settings.setValue(QStringLiteral("fileManager.frequent"), entries);
    m_settings.sync();
}

QString Settings::fileManagerSortKey() const
{
    const QString key = m_settings.value(QStringLiteral("fileManager.sortKey"),
                                         QStringLiteral("modified")).toString();
    static const QStringList allowed = {
        QStringLiteral("name"), QStringLiteral("type"), QStringLiteral("size"),
        QStringLiteral("modified"), QStringLiteral("created")
    };
    return allowed.contains(key) ? key : QStringLiteral("modified");
}

void Settings::setFileManagerSortKey(const QString &key)
{
    static const QStringList allowed = {
        QStringLiteral("name"), QStringLiteral("type"), QStringLiteral("size"),
        QStringLiteral("modified"), QStringLiteral("created")
    };
    const QString normalized = allowed.contains(key) ? key : QStringLiteral("modified");
    if (m_settings.value(QStringLiteral("fileManager.sortKey"),
                         QStringLiteral("modified")).toString()
        == normalized)
        return;
    m_settings.setValue(QStringLiteral("fileManager.sortKey"), normalized);
    m_settings.sync();
}

bool Settings::fileManagerSortDescending() const
{
    return m_settings.value(QStringLiteral("fileManager.sortOrder"),
                            QStringLiteral("desc")).toString() == QStringLiteral("desc");
}

void Settings::setFileManagerSortDescending(bool value)
{
    if (fileManagerSortDescending() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.sortOrder"),
                        value ? QStringLiteral("desc") : QStringLiteral("asc"));
    m_settings.sync();
}

bool Settings::fileManagerConfirmDelete() const
{
    return m_settings.value(QStringLiteral("fileManager.confirmDelete"), true).toBool();
}

void Settings::setFileManagerConfirmDelete(bool value)
{
    if (fileManagerConfirmDelete() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.confirmDelete"), value);
    m_settings.sync();
}

bool Settings::fileManagerShowHidden() const
{
    return m_settings.value(QStringLiteral("fileManager.showHidden"), false).toBool();
}

void Settings::setFileManagerShowHidden(bool value)
{
    if (fileManagerShowHidden() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.showHidden"), value);
    m_settings.sync();
}

bool Settings::fileManagerPreviewVisible() const
{
    return m_settings.value(QStringLiteral("fileManager.previewVisible"), false).toBool();
}

void Settings::setFileManagerPreviewVisible(bool value)
{
    if (fileManagerPreviewVisible() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.previewVisible"), value);
    m_settings.sync();
}

bool Settings::fileManagerPickerPreviewVisible() const
{
    return m_settings.value(QStringLiteral("fileManager.pickerPreviewVisible"), false).toBool();
}

void Settings::setFileManagerPickerPreviewVisible(bool value)
{
    if (fileManagerPickerPreviewVisible() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.pickerPreviewVisible"), value);
    m_settings.sync();
}

QStringList Settings::fileManagerCustomIcons() const
{
    return m_settings.value(QStringLiteral("fileManager.customIcons")).toStringList();
}

void Settings::setFileManagerCustomIcons(const QStringList &entries)
{
    if (fileManagerCustomIcons() == entries)
        return;
    m_settings.setValue(QStringLiteral("fileManager.customIcons"), entries);
    m_settings.sync();
}

QStringList Settings::fileManagerAdminRun() const
{
    return m_settings.value(QStringLiteral("fileManager.adminRun")).toStringList();
}

void Settings::setFileManagerAdminRun(const QStringList &paths)
{
    if (fileManagerAdminRun() == paths)
        return;
    m_settings.setValue(QStringLiteral("fileManager.adminRun"), paths);
    m_settings.sync();
}

QStringList Settings::fileManagerOpenWithHistory() const
{
    return m_settings.value(QStringLiteral("fileManager.openWithHistory")).toStringList();
}

void Settings::setFileManagerOpenWithHistory(const QStringList &paths)
{
    if (fileManagerOpenWithHistory() == paths)
        return;
    m_settings.setValue(QStringLiteral("fileManager.openWithHistory"), paths);
    m_settings.sync();
}

bool Settings::desktopIconsEnabled() const
{
    return m_settings.value(QStringLiteral("desktopIcons.enabled"), true).toBool();
}

void Settings::setDesktopIconsEnabled(bool value)
{
    if (desktopIconsEnabled() == value)
        return;
    m_settings.setValue(QStringLiteral("desktopIcons.enabled"), value);
    m_settings.sync();
    emit desktopIconsEnabledChanged();
}

bool Settings::desktopIconsAutoArrange() const
{
    return m_settings.value(QStringLiteral("desktopIcons.autoArrange"), false).toBool();
}

void Settings::setDesktopIconsAutoArrange(bool value)
{
    if (desktopIconsAutoArrange() == value)
        return;
    m_settings.setValue(QStringLiteral("desktopIcons.autoArrange"), value);
    m_settings.sync();
    emit desktopIconsAutoArrangeChanged();
}

bool Settings::desktopIconsShowRecycleBin() const
{
    return m_settings.value(QStringLiteral("desktopIcons.showRecycleBin"), true).toBool();
}

void Settings::setDesktopIconsShowRecycleBin(bool value)
{
    if (desktopIconsShowRecycleBin() == value)
        return;
    m_settings.setValue(QStringLiteral("desktopIcons.showRecycleBin"), value);
    m_settings.sync();
    emit desktopIconsShowRecycleBinChanged();
}

bool Settings::desktopIconsPagingEnabled() const
{
    return m_settings.value(QStringLiteral("desktopIcons.paging.enabled"), true).toBool();
}

void Settings::setDesktopIconsPagingEnabled(bool value)
{
    if (desktopIconsPagingEnabled() == value)
        return;
    m_settings.setValue(QStringLiteral("desktopIcons.paging.enabled"), value);
    m_settings.sync();
    emit desktopIconsPagingEnabledChanged();
}

QString Settings::desktopIconsStatus() const
{
    return m_settings.value(QStringLiteral("desktopIcons.status"),
                            QStringLiteral("disabled")).toString();
}

void Settings::setDesktopIconsStatus(const QString &status)
{
    if (desktopIconsStatus() == status)
        return;
    m_settings.setValue(QStringLiteral("desktopIcons.status"), status);
    m_settings.sync();
    emit desktopIconsStatusChanged();
}

bool Settings::folderHandler() const
{
    return m_settings.value(QStringLiteral("fileManager.folderHandler"), true).toBool();
}

void Settings::setFolderHandler(bool value)
{
    if (folderHandler() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.folderHandler"), value);
    m_settings.sync();
    emit folderHandlerChanged();
}

bool Settings::redirectWindows() const
{
    return m_settings.value(QStringLiteral("fileManager.redirectWindows"), true).toBool();
}

void Settings::setRedirectWindows(bool value)
{
    if (redirectWindows() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.redirectWindows"), value);
    m_settings.sync();
    emit redirectWindowsChanged();
}

bool Settings::takeoverFileDialogs() const
{
    return m_settings.value(QStringLiteral("fileManager.takeoverFileDialogs"), false).toBool();
}

void Settings::setTakeoverFileDialogs(bool value)
{
    if (takeoverFileDialogs() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.takeoverFileDialogs"), value);
    m_settings.sync();
    emit takeoverFileDialogsChanged();
}

bool Settings::selfHeal() const
{
    return m_settings.value(QStringLiteral("fileManager.selfHeal"), true).toBool();
}

void Settings::setSelfHeal(bool value)
{
    if (selfHeal() == value)
        return;
    m_settings.setValue(QStringLiteral("fileManager.selfHeal"), value);
    m_settings.sync();
    emit selfHealChanged();
}

QString Settings::assocStatus() const
{
    return m_settings.value(QStringLiteral("fileManager.assocStatus"),
                            QStringLiteral("disabled")).toString();
}

void Settings::setAssocStatus(const QString &status)
{
    if (assocStatus() == status)
        return;
    m_settings.setValue(QStringLiteral("fileManager.assocStatus"), status);
    m_settings.sync();
    emit assocStatusChanged();
}

QString Settings::envLastBuild() const
{
    return m_settings.value(QStringLiteral("env.lastBuild")).toString();
}

void Settings::setEnvLastBuild(const QString &build)
{
    if (envLastBuild() == build)
        return;
    m_settings.setValue(QStringLiteral("env.lastBuild"), build);
    m_settings.sync();
}

bool Settings::mediaKeysEnabled() const
{
    return m_settings.value(QStringLiteral("hotkey.mediaKeys"), true).toBool();
}

void Settings::setMediaKeysEnabled(bool value)
{
    if (mediaKeysEnabled() == value)
        return;
    m_settings.setValue(QStringLiteral("hotkey.mediaKeys"), value);
    emit mediaKeysEnabledChanged();
}

QString Settings::taskbarMode() const
{
    const QString v = m_settings.value(QStringLiteral("taskbar.mode"), kTaskbarMetro).toString();
    return v == kTaskbarMetro ? kTaskbarMetro : kTaskbarNative;
}

void Settings::setTaskbarMode(const QString &value)
{
    const QString v = (value == kTaskbarMetro) ? kTaskbarMetro : kTaskbarNative;
    if (taskbarMode() == v)
        return;
    m_settings.setValue(QStringLiteral("taskbar.mode"), v);
    emit taskbarModeChanged();
}

bool Settings::autostart() const
{
    return m_settings.value(QStringLiteral("autostart"), true).toBool();
}

void Settings::setAutostart(bool value)
{
    if (autostart() == value)
        return;
    m_settings.setValue(QStringLiteral("autostart"), value);
    writeAutostartRegistry(value);
    emit autostartChanged();
}


QStringList Settings::pinnedAppIds() const
{
    const QDir home(QDir::homePath());
    const QStringList defaults = {
        QStringLiteral("path:")
            + QDir::toNativeSeparators(home.filePath(QStringLiteral("Desktop/Breezer.lnk"))),
        QStringLiteral("path:")
            + QDir::toNativeSeparators(home.filePath(QStringLiteral("Desktop/Microsoft Edge.lnk")))
    };
    return m_settings.value(QStringLiteral("taskbar.pinned"), defaults).toStringList();
}

void Settings::setPinnedAppIds(const QStringList &ids)
{
    if (pinnedAppIds() == ids)
        return;
    m_settings.setValue(QStringLiteral("taskbar.pinned"), ids);
    m_settings.sync();
    emit pinnedAppsChanged();
}

bool Settings::hasPinnedKey() const
{
    return m_settings.contains(QStringLiteral("taskbar.pinned"));
}

QStringList Settings::startPinnedAppIds() const
{
    const QStringList defaults = {
        QStringLiteral("lnk:C:/ProgramData/Microsoft/Windows/Start Menu/Programs/Word.lnk"),
        QStringLiteral("lnk:C:/ProgramData/Microsoft/Windows/Start Menu/Programs/Excel.lnk"),
        QStringLiteral("lnk:C:/ProgramData/Microsoft/Windows/Start Menu/Programs/PowerPoint.lnk"),
        QStringLiteral("lnk:") + QDir::homePath()
            + QStringLiteral("/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/Hermes.lnk")
    };
    return m_settings.value(QStringLiteral("start.pinned"), defaults).toStringList();
}

void Settings::setStartPinnedAppIds(const QStringList &ids)
{
    if (startPinnedAppIds() == ids)
        return;
    m_settings.setValue(QStringLiteral("start.pinned"), ids);
    m_settings.sync();
    emit startPinnedAppsChanged();
}

QStringList Settings::startCardOrder() const
{
    return normalizeStartCardOrder(
        m_settings.value(QStringLiteral("start.cardOrder")).toStringList());
}

void Settings::setStartCardOrder(const QStringList &order)
{
    const QStringList normalized = normalizeStartCardOrder(order);
    if (startCardOrder() == normalized)
        return;
    m_settings.setValue(QStringLiteral("start.cardOrder"), normalized);
    m_settings.sync();
    emit startCardOrderChanged();
}

QStringList Settings::trayOrder() const
{
    return normalizeTrayOrder(
        m_settings.value(QStringLiteral("taskbar.trayOrder")).toStringList());
}

void Settings::setTrayOrder(const QStringList &order)
{
    const QStringList normalized = normalizeTrayOrder(order);
    if (trayOrder() == normalized)
        return;
    m_settings.setValue(QStringLiteral("taskbar.trayOrder"), normalized);
    m_settings.sync();
    emit trayOrderChanged();
}

QStringList Settings::startCardLayout() const
{
    const QStringList raw = m_settings.contains(QStringLiteral("start.cardLayout"))
        ? m_settings.value(QStringLiteral("start.cardLayout")).toStringList()
        : defaultStartCardLayout();
    return normalizeStartCardLayout(raw);
}

void Settings::setStartCardLayout(const QStringList &layout)
{
    const QStringList normalized = normalizeStartCardLayout(layout);
    if (startCardLayout() == normalized)
        return;
    m_settings.setValue(QStringLiteral("start.cardLayout"), normalized);
    m_settings.sync();
    emit startCardLayoutChanged();
}

QStringList Settings::startAppOrder() const
{
    return normalizeAppOrder(
        m_settings.value(QStringLiteral("start.appOrder")).toStringList());
}

void Settings::setStartAppOrder(const QStringList &order)
{
    const QStringList normalized = normalizeAppOrder(order);
    if (startAppOrder() == normalized)
        return;
    m_settings.setValue(QStringLiteral("start.appOrder"), normalized);
    m_settings.sync();
    emit startAppOrderChanged();
}

QString Settings::weatherCity() const
{
    return m_settings.value(QStringLiteral("weather.city")).toString();
}

void Settings::setWeatherCity(const QString &value)
{
    const QString v = value.trimmed();
    if (weatherCity() == v)
        return;
    m_settings.setValue(QStringLiteral("weather.city"), v);
    m_settings.sync();
    emit weatherCityChanged();
}

QString Settings::weatherLast() const
{
    return m_settings.value(QStringLiteral("weather.last")).toString();
}

void Settings::setWeatherLast(const QString &value)
{
    if (weatherLast() == value)
        return;
    m_settings.setValue(QStringLiteral("weather.last"), value);
    m_settings.sync();
}

bool Settings::notifyTakeover() const
{
    return m_settings.value(QStringLiteral("notify.takeover"), true).toBool();
}

void Settings::setNotifyTakeover(bool value)
{
    if (notifyTakeover() == value)
        return;
    m_settings.setValue(QStringLiteral("notify.takeover"), value);
    m_settings.sync();
    emit notifyTakeoverChanged();
}

bool Settings::soundEnabled() const
{
    return m_settings.value(QStringLiteral("sound.enabled"), true).toBool();
}

void Settings::setSoundEnabled(bool value)
{
    if (soundEnabled() == value)
        return;
    m_settings.setValue(QStringLiteral("sound.enabled"), value);
    m_settings.sync();
    emit soundEnabledChanged();
}

bool Settings::batteryTakeover() const
{
    return m_settings.value(QStringLiteral("battery.takeover"), true).toBool();
}

void Settings::setBatteryTakeover(bool value)
{
    if (batteryTakeover() == value)
        return;
    m_settings.setValue(QStringLiteral("battery.takeover"), value);
    m_settings.sync();
    emit batteryTakeoverChanged();
}

int Settings::batteryLowThreshold() const
{
    const int value = m_settings.value(QStringLiteral("battery.lowThreshold"),
                                       BatteryAlertState::kDefaultThreshold).toInt();
    return qBound(BatteryAlertState::kMinThreshold, value, BatteryAlertState::kMaxThreshold);
}

void Settings::setBatteryLowThreshold(int value)
{
    const int clamped = qBound(BatteryAlertState::kMinThreshold, value,
                               BatteryAlertState::kMaxThreshold);
    if (batteryLowThreshold() == clamped)
        return;
    m_settings.setValue(QStringLiteral("battery.lowThreshold"), clamped);
    m_settings.sync();
    emit batteryLowThresholdChanged();
}

QStringList Settings::runHistory() const
{
    return m_settings.value(QStringLiteral("run.history")).toStringList();
}

void Settings::setRunHistory(const QStringList &history)
{
    m_settings.setValue(QStringLiteral("run.history"), history);
    m_settings.sync();
}

QString Settings::runLast() const
{
    return m_settings.value(QStringLiteral("run.last")).toString();
}

void Settings::setRunLast(const QString &value)
{
    if (runLast() == value)
        return;
    m_settings.setValue(QStringLiteral("run.last"), value);
    m_settings.sync();
}

QString Settings::dynPath() const
{
    return m_settings.value(QStringLiteral("dyn.path")).toString();
}

void Settings::setDynPath(const QString &value)
{
    if (dynPath() == value)
        return;
    m_settings.setValue(QStringLiteral("dyn.path"), value);
    m_settings.sync();
}

QString Settings::dynCrop() const
{
    return m_settings.value(QStringLiteral("dyn.crop")).toString();
}

void Settings::setDynCrop(const QString &value)
{
    if (dynCrop() == value)
        return;
    m_settings.setValue(QStringLiteral("dyn.crop"), value);
    m_settings.sync();
}

bool Settings::dynActive() const
{
    return m_settings.value(QStringLiteral("dyn.active"), true).toBool();
}

void Settings::setDynActive(bool value)
{
    if (dynActive() == value)
        return;
    m_settings.setValue(QStringLiteral("dyn.active"), value);
    m_settings.sync();
}

bool Settings::usageEnabled() const
{
    return m_settings.value(QStringLiteral("usage.enabled"), true).toBool();
}

void Settings::setUsageEnabled(bool value)
{
    if (usageEnabled() == value)
        return;
    m_settings.setValue(QStringLiteral("usage.enabled"), value);
    m_settings.sync();
    emit usageEnabledChanged();
}

bool Settings::replaceWindowsAutoLock() const
{
    return m_settings.value(QStringLiteral("lock.replaceWindowsAutoLock"), true).toBool();
}

void Settings::setReplaceWindowsAutoLock(bool value)
{
    if (replaceWindowsAutoLock() == value)
        return;
    m_settings.setValue(QStringLiteral("lock.replaceWindowsAutoLock"), value);
    m_settings.sync();
    emit replaceWindowsAutoLockChanged();
}

int Settings::windowsAutoLockPrevAc() const
{
    return m_settings.value(QStringLiteral("lock.windowsAutoLockPrevAc"), -1).toInt();
}

int Settings::windowsAutoLockPrevDc() const
{
    return m_settings.value(QStringLiteral("lock.windowsAutoLockPrevDc"), -1).toInt();
}

void Settings::setWindowsAutoLockPrev(int ac, int dc)
{
    m_settings.setValue(QStringLiteral("lock.windowsAutoLockPrevAc"), ac);
    m_settings.setValue(QStringLiteral("lock.windowsAutoLockPrevDc"), dc);
    m_settings.sync();
}

bool Settings::windowsAutoLockDeclined() const
{
    return m_settings.value(QStringLiteral("lock.windowsAutoLockDeclined"), false).toBool();
}

void Settings::setWindowsAutoLockDeclined(bool value)
{
    if (windowsAutoLockDeclined() == value)
        return;
    m_settings.setValue(QStringLiteral("lock.windowsAutoLockDeclined"), value);
    m_settings.sync();
}

bool Settings::voiceWinH() const
{
    return m_settings.value(QStringLiteral("voice.winH"), true).toBool();
}

void Settings::setVoiceWinH(bool value)
{
    if (voiceWinH() == value)
        return;
    m_settings.setValue(QStringLiteral("voice.winH"), value);
    m_settings.sync();
    emit voiceChanged();
}

bool Settings::voiceAutoPunctuation() const
{
    return m_settings.value(QStringLiteral("voice.autoPunctuation"), true).toBool();
}

void Settings::setVoiceAutoPunctuation(bool value)
{
    if (voiceAutoPunctuation() == value)
        return;
    m_settings.setValue(QStringLiteral("voice.autoPunctuation"), value);
    m_settings.sync();
    emit voiceChanged();
}

bool Settings::cursorCustom() const
{
    return m_settings.value(QStringLiteral("cursor.custom"), true).toBool();
}

void Settings::setCursorCustom(bool value)
{
    if (cursorCustom() == value)
        return;
    m_settings.setValue(QStringLiteral("cursor.custom"), value);
    m_settings.sync();
    emit cursorChanged();
}

bool Settings::magnifierEnabled() const
{
    return m_settings.value(QStringLiteral("cursor.magnifier.enabled"), false).toBool();
}

void Settings::setMagnifierEnabled(bool value)
{
    if (magnifierEnabled() == value)
        return;
    m_settings.setValue(QStringLiteral("cursor.magnifier.enabled"), value);
    m_settings.sync();
    emit magnifierChanged();
}

qreal Settings::magnifierZoom() const
{
    const qreal v = m_settings.value(QStringLiteral("cursor.magnifier.zoom"), 2.5).toDouble();
    return qBound<qreal>(1.2, v, 6.0);
}

void Settings::setMagnifierZoom(qreal value)
{
    const qreal clamped = qBound<qreal>(1.2, value, 6.0);
    if (qFuzzyCompare(magnifierZoom() + 1.0, clamped + 1.0))
        return;
    m_settings.setValue(QStringLiteral("cursor.magnifier.zoom"), clamped);
    m_settings.sync();
    emit magnifierChanged();
}

int Settings::magnifierSize() const
{
    const int v = m_settings.value(QStringLiteral("cursor.magnifier.size"), 220).toInt();
    return qBound(120, v, 400);
}

void Settings::setMagnifierSize(int value)
{
    const int clamped = qBound(120, value, 400);
    if (magnifierSize() == clamped)
        return;
    m_settings.setValue(QStringLiteral("cursor.magnifier.size"), clamped);
    m_settings.sync();
    emit magnifierChanged();
}

int Settings::magnifierOffset() const
{
    const int v = m_settings.value(QStringLiteral("cursor.magnifier.offset"), 16).toInt();
    return qBound(0, v, 80);
}

void Settings::setMagnifierOffset(int value)
{
    const int clamped = qBound(0, value, 80);
    if (magnifierOffset() == clamped)
        return;
    m_settings.setValue(QStringLiteral("cursor.magnifier.offset"), clamped);
    m_settings.sync();
    emit magnifierChanged();
}

bool Settings::capturePrtsc() const
{
    return m_settings.value(QStringLiteral("capture.prtsc"), true).toBool();
}

void Settings::setCapturePrtsc(bool value)
{
    if (capturePrtsc() == value)
        return;
    m_settings.setValue(QStringLiteral("capture.prtsc"), value);
    m_settings.sync();
    emit captureChanged();
}

QString Settings::captureLastMode() const
{
    return m_settings.value(QStringLiteral("capture.lastMode"), QStringLiteral("screenshot")).toString();
}

void Settings::setCaptureLastMode(const QString &value)
{
    if (captureLastMode() == value)
        return;
    m_settings.setValue(QStringLiteral("capture.lastMode"), value);
    emit captureChanged();
}

QString Settings::captureLastSelect() const
{
    return m_settings.value(QStringLiteral("capture.lastSelect"), QStringLiteral("rect")).toString();
}

void Settings::setCaptureLastSelect(const QString &value)
{
    if (captureLastSelect() == value)
        return;
    m_settings.setValue(QStringLiteral("capture.lastSelect"), value);
    emit captureChanged();
}

QString Settings::captureScreenshotDir() const
{
    return m_settings.value(QStringLiteral("capture.screenshotDir"), QString()).toString();
}

void Settings::setCaptureScreenshotDir(const QString &value)
{
    if (captureScreenshotDir() == value)
        return;
    m_settings.setValue(QStringLiteral("capture.screenshotDir"), value);
    m_settings.sync();
    emit captureChanged();
}

QString Settings::captureRecordDir() const
{
    return m_settings
        .value(QStringLiteral("capture.recordDir"),
               QDir::toNativeSeparators(
                   QDir(QDir::homePath()).filePath(QStringLiteral("Videos/屏幕录制"))))
        .toString();
}

void Settings::setCaptureRecordDir(const QString &value)
{
    if (captureRecordDir() == value)
        return;
    m_settings.setValue(QStringLiteral("capture.recordDir"), value);
    m_settings.sync();
    emit captureChanged();
}

int Settings::captureRecordFps() const
{
    const int fps = m_settings.value(QStringLiteral("capture.recordFps"), 30).toInt();
    return fps == 60 ? 60 : 30;
}

void Settings::setCaptureRecordFps(int value)
{
    const int normalized = value == 60 ? 60 : 30;
    if (captureRecordFps() == normalized)
        return;
    m_settings.setValue(QStringLiteral("capture.recordFps"), normalized);
    m_settings.sync();
    emit captureChanged();
}

bool Settings::captureRecordSystemAudio() const
{
    return m_settings.value(QStringLiteral("capture.recordSystemAudio"), true).toBool();
}

void Settings::setCaptureRecordSystemAudio(bool value)
{
    if (captureRecordSystemAudio() == value)
        return;
    m_settings.setValue(QStringLiteral("capture.recordSystemAudio"), value);
    m_settings.sync();
    emit captureChanged();
}

bool Settings::captureRecordMic() const
{
    return m_settings.value(QStringLiteral("capture.recordMic"), true).toBool();
}

void Settings::setCaptureRecordMic(bool value)
{
    if (captureRecordMic() == value)
        return;
    m_settings.setValue(QStringLiteral("capture.recordMic"), value);
    m_settings.sync();
    emit captureChanged();
}

QString Settings::captureOcrLanguage() const
{
    return m_settings.value(QStringLiteral("capture.ocrLanguage"), QStringLiteral("auto")).toString();
}

void Settings::setCaptureOcrLanguage(const QString &value)
{
    if (captureOcrLanguage() == value)
        return;
    m_settings.setValue(QStringLiteral("capture.ocrLanguage"), value);
    m_settings.sync();
    emit captureChanged();
}

QString Settings::captureColor(const QString &tool) const
{
    const QString key = QStringLiteral("capture.color.") + tool;
    const QString fallback = (tool == QStringLiteral("pen") || tool == QStringLiteral("text")
                              || tool == QStringLiteral("arrow"))
        ? QStringLiteral("#ff5a5f") : QString();
    return m_settings.value(key, fallback).toString();
}

void Settings::setCaptureColor(const QString &tool, const QString &hex)
{
    if (tool.isEmpty())
        return;
    const QString key = QStringLiteral("capture.color.") + tool;
    if (captureColor(tool) == hex)
        return;
    m_settings.setValue(key, hex);
    emit captureChanged();
}

QPoint Settings::captureRecBarPos() const
{
    return readPointSetting(m_settings, QStringLiteral("capture.recBarPos"));
}

void Settings::setCaptureRecBarPos(const QPoint &pos)
{
    if (captureRecBarPos() == pos)
        return;
    m_settings.setValue(QStringLiteral("capture.recBarPos"),
                        QStringLiteral("%1,%2").arg(pos.x()).arg(pos.y()));
    m_settings.sync();
    emit captureChanged();
}

QPoint Settings::captureTopBarPos() const
{
    return readPointSetting(m_settings, QStringLiteral("capture.topBarPos"));
}

void Settings::setCaptureTopBarPos(const QPoint &pos)
{
    if (captureTopBarPos() == pos)
        return;
    m_settings.setValue(QStringLiteral("capture.topBarPos"),
                        QStringLiteral("%1,%2").arg(pos.x()).arg(pos.y()));
    m_settings.sync();
    emit captureChanged();
}

bool Settings::nearbyEnabled() const
{
    // 附近文件传输始终有效（不再有总开关）；保留键只为兼容旧配置与探针。
    return true;
}

void Settings::setNearbyEnabled(bool value)
{
    Q_UNUSED(value);
    if (m_settings.value(QStringLiteral("nearby.enabled"), true).toBool())
        return;
    m_settings.setValue(QStringLiteral("nearby.enabled"), true);
    m_settings.sync();
    emit nearbyChanged();
}

QString Settings::nearbyDeviceName() const
{
    const QString configured = m_settings.value(QStringLiteral("nearby.deviceName"), QString()).toString().trimmed();
    if (!configured.isEmpty())
        return configured;
    return QStringLiteral("Blinvo");
}

void Settings::setNearbyDeviceName(const QString &value)
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty() || nearbyDeviceName() == trimmed)
        return;
    m_settings.setValue(QStringLiteral("nearby.deviceName"), trimmed);
    m_settings.sync();
    emit nearbyChanged();
}

bool Settings::nearbyAutoAcceptTrusted() const
{
    return m_settings.value(QStringLiteral("nearby.autoAcceptTrusted"), true).toBool();
}

void Settings::setNearbyAutoAcceptTrusted(bool value)
{
    if (nearbyAutoAcceptTrusted() == value)
        return;
    m_settings.setValue(QStringLiteral("nearby.autoAcceptTrusted"), value);
    m_settings.sync();
    emit nearbyChanged();
}

bool Settings::nearbyBleRendezvous() const
{
    return m_settings.value(QStringLiteral("nearby.bleRendezvous"), true).toBool();
}

void Settings::setNearbyBleRendezvous(bool value)
{
    if (nearbyBleRendezvous() == value)
        return;
    m_settings.setValue(QStringLiteral("nearby.bleRendezvous"), value);
    m_settings.sync();
    emit nearbyChanged();
}

QString Settings::nearbyLastDir() const
{
    return m_settings.value(QStringLiteral("nearby.lastDir"), QString()).toString();
}

void Settings::setNearbyLastDir(const QString &value)
{
    if (nearbyLastDir() == value)
        return;
    m_settings.setValue(QStringLiteral("nearby.lastDir"), value);
    m_settings.sync();
    emit nearbyChanged();
}

bool Settings::intendEnabled() const
{
    return IntendStore(configDir()).enabled();
}

void Settings::setIntendEnabled(bool value)
{
    if (intendEnabled() == value)
        return;
    IntendStore(configDir()).setEnabled(value);
    emit intendChanged();
}

bool Settings::awayEnabled() const
{
    return m_settings.value(QStringLiteral("away.enabled"), true).toBool();
}

void Settings::setAwayEnabled(bool value)
{
    if (awayEnabled() == value)
        return;
    m_settings.setValue(QStringLiteral("away.enabled"), value);
    m_settings.sync();
    emit awayChanged();
}

QString Settings::awayApiUrl() const
{
    return m_settings
        .value(QStringLiteral("away.apiUrl"),
               QStringLiteral("https://api.deepseek.com/chat/completions"))
        .toString();
}

void Settings::setAwayApiUrl(const QString &value)
{
    const QString trimmed = value.trimmed();
    if (awayApiUrl() == trimmed)
        return;
    m_settings.setValue(QStringLiteral("away.apiUrl"), trimmed);
    m_settings.sync();
    emit awayChanged();
}

QString Settings::awayModel() const
{
    return m_settings.value(QStringLiteral("away.model"), QStringLiteral("deepseek-flash"))
        .toString();
}

void Settings::setAwayModel(const QString &value)
{
    const QString trimmed = value.trimmed();
    if (awayModel() == trimmed)
        return;
    m_settings.setValue(QStringLiteral("away.model"), trimmed);
    m_settings.sync();
    emit awayChanged();
}

bool Settings::awayBackupBeforeWrite() const
{
    return m_settings.value(QStringLiteral("away.backupBeforeWrite"), true).toBool();
}

void Settings::setAwayBackupBeforeWrite(bool value)
{
    if (awayBackupBeforeWrite() == value)
        return;
    m_settings.setValue(QStringLiteral("away.backupBeforeWrite"), value);
    m_settings.sync();
    emit awayChanged();
}

bool Settings::awayHotspotFallback() const
{
    return m_settings.value(QStringLiteral("away.hotspotFallback"), true).toBool();
}

void Settings::setAwayHotspotFallback(bool value)
{
    if (awayHotspotFallback() == value)
        return;
    m_settings.setValue(QStringLiteral("away.hotspotFallback"), value);
    m_settings.sync();
    emit awayChanged();
}

QString Settings::awayReceiveDir() const
{
    return m_settings.value(QStringLiteral("away.receiveDir"), QString()).toString();
}

void Settings::setAwayReceiveDir(const QString &value)
{
    const QString trimmed = value.trimmed();
    if (awayReceiveDir() == trimmed)
        return;
    m_settings.setValue(QStringLiteral("away.receiveDir"), trimmed);
    m_settings.sync();
    emit awayChanged();
}

QString Settings::awayLastPeerId() const
{
    return m_settings.value(QStringLiteral("away.lastPeerId"), QString()).toString();
}

void Settings::setAwayLastPeerId(const QString &value)
{
    const QString trimmed = value.trimmed();
    if (awayLastPeerId() == trimmed)
        return;
    m_settings.setValue(QStringLiteral("away.lastPeerId"), trimmed);
    m_settings.sync();
    emit awayChanged();
}

bool Settings::updateAutoCheck() const
{
    return m_settings.value(QStringLiteral("update.autoCheck"), true).toBool();
}

void Settings::setUpdateAutoCheck(bool value)
{
    if (updateAutoCheck() == value)
        return;
    m_settings.setValue(QStringLiteral("update.autoCheck"), value);
    m_settings.sync();
}

void Settings::writeAutostartRegistry(bool enabled)
{
    if (!QCoreApplication::instance())
        return;
    if (!qEnvironmentVariableIsEmpty("TENDER_CONFIG_DIR")
        || !qEnvironmentVariableIsEmpty("WAG_CONFIG_DIR"))
        return;
    QSettings run(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                  QSettings::NativeFormat);
    if (enabled) {
        const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        run.setValue(QStringLiteral("Tender"), QStringLiteral("\"%1\"").arg(exe));
    } else {
        run.remove(QStringLiteral("Tender"));
    }
    run.remove(QStringLiteral("Wag"));
    run.remove(QStringLiteral("11To8"));
}

bool Settings::closeOnLaunch() const
{
    return m_settings.value(QStringLiteral("start.closeOnLaunch"), true).toBool();
}

void Settings::setCloseOnLaunch(bool value)
{
    if (closeOnLaunch() == value)
        return;
    m_settings.setValue(QStringLiteral("start.closeOnLaunch"), value);
    emit closeOnLaunchChanged();
}

bool Settings::switcherAltTab() const
{
    return m_settings.value(QStringLiteral("switcher.altTab"), true).toBool();
}

void Settings::setSwitcherAltTab(bool value)
{
    if (switcherAltTab() == value)
        return;
    m_settings.setValue(QStringLiteral("switcher.altTab"), value);
    emit switcherAltTabChanged();
}

bool Settings::switcherWinTab() const
{
    return m_settings.value(QStringLiteral("switcher.winTab"), true).toBool();
}

void Settings::setSwitcherWinTab(bool value)
{
    if (switcherWinTab() == value)
        return;
    m_settings.setValue(QStringLiteral("switcher.winTab"), value);
    emit switcherWinTabChanged();
}

bool Settings::switcherThumbnails() const
{
    return m_settings.value(QStringLiteral("switcher.thumbnails"), true).toBool();
}

void Settings::setSwitcherThumbnails(bool value)
{
    if (switcherThumbnails() == value)
        return;
    m_settings.setValue(QStringLiteral("switcher.thumbnails"), value);
    emit switcherThumbnailsChanged();
}

int Settings::feelSeekStepSec() const
{
    return qBound(1, m_settings.value(QStringLiteral("feel.seekStepSec"), 5).toInt(), 30);
}

void Settings::setFeelSeekStepSec(int value)
{
    m_settings.setValue(QStringLiteral("feel.seekStepSec"), qBound(1, value, 30));
}

int Settings::feelVolumeStepPct() const
{
    return qBound(1, m_settings.value(QStringLiteral("feel.volumeStepPct"), 5).toInt(), 25);
}

void Settings::setFeelVolumeStepPct(int value)
{
    m_settings.setValue(QStringLiteral("feel.volumeStepPct"), qBound(1, value, 25));
}

int Settings::feelVolume() const
{
    return qBound(0, m_settings.value(QStringLiteral("feel.volume"), 19).toInt(), 100);
}

void Settings::setFeelVolume(int value)
{
    m_settings.setValue(QStringLiteral("feel.volume"), qBound(0, value, 100));
}

QString Settings::feelPlayMode() const
{
    const QString v = m_settings.value(QStringLiteral("feel.playMode"), QStringLiteral("list")).toString();
    if (v == QStringLiteral("once") || v == QStringLiteral("one") || v == QStringLiteral("shuffle"))
        return v;
    return QStringLiteral("list");
}

void Settings::setFeelPlayMode(const QString &value)
{
    const QString v = (value == QStringLiteral("once") || value == QStringLiteral("one")
                       || value == QStringLiteral("shuffle"))
        ? value : QStringLiteral("list");
    m_settings.setValue(QStringLiteral("feel.playMode"), v);
}

double Settings::feelSpeed() const
{
    static const QList<double> allowed = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0};
    const double v = m_settings.value(QStringLiteral("feel.speed"), 1.0).toDouble();
    for (double a : allowed) {
        if (qAbs(a - v) < 0.001)
            return a;
    }
    return 1.0;
}

void Settings::setFeelSpeed(double value)
{
    m_settings.setValue(QStringLiteral("feel.speed"), value);
}

QString Settings::feelSortMode() const
{
    const QString v = m_settings.value(QStringLiteral("feel.sortMode"),
                                       QStringLiteral("time_desc")).toString();
    if (v == QStringLiteral("time_desc") || v == QStringLiteral("time_asc"))
        return v;
    return QStringLiteral("name");
}

void Settings::setFeelSortMode(const QString &value)
{
    const QString v = (value == QStringLiteral("time_desc") || value == QStringLiteral("time_asc"))
        ? value : QStringLiteral("name");
    m_settings.setValue(QStringLiteral("feel.sortMode"), v);
}

bool Settings::feelOcrEnabled() const
{
    return m_settings.value(QStringLiteral("feel.ocrEnabled"), true).toBool();
}

void Settings::setFeelOcrEnabled(bool value)
{
    m_settings.setValue(QStringLiteral("feel.ocrEnabled"), value);
}

bool Settings::feelDirectDelete() const
{
    return m_settings.value(QStringLiteral("feel.directDelete"), true).toBool();
}

void Settings::setFeelDirectDelete(bool value)
{
    m_settings.setValue(QStringLiteral("feel.directDelete"), value);
}

QStringList Settings::feelShortcuts() const
{
    return m_settings.value(QStringLiteral("feel.shortcuts")).toStringList();
}

void Settings::setFeelShortcuts(const QStringList &entries)
{
    m_settings.setValue(QStringLiteral("feel.shortcuts"), entries);
}

bool Settings::feelTakeover() const
{
    return m_settings.value(QStringLiteral("feel.takeover"), true).toBool();
}

void Settings::setFeelTakeover(bool value)
{
    if (feelTakeover() == value)
        return;
    m_settings.setValue(QStringLiteral("feel.takeover"), value);
    emit feelTakeoverChanged();
}

QString Settings::feelTakeoverStatus() const
{
    return m_settings.value(QStringLiteral("feel.takeoverStatus"),
                            QStringLiteral("disabled")).toString();
}

void Settings::setFeelTakeoverStatus(const QString &status)
{
    if (feelTakeoverStatus() == status)
        return;
    m_settings.setValue(QStringLiteral("feel.takeoverStatus"), status);
    emit feelTakeoverChanged();
}

bool Settings::standbyEnabled() const
{
    return m_settings.value(QStringLiteral("standby.enabled"), true).toBool();
}

void Settings::setStandbyEnabled(bool value)
{
    if (standbyEnabled() == value)
        return;
    m_settings.setValue(QStringLiteral("standby.enabled"), value);
    m_settings.sync();
    emit standbyEnabledChanged();
}

int Settings::standbyTimeoutSec() const
{
    const int v = m_settings.value(QStringLiteral("standby.timeoutSec"), 180).toInt();
    return qBound(10, v, 3600);
}
