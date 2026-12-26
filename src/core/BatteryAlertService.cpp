#include "core/BatteryAlertService.h"

#include "core/Settings.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <powrprof.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>

#include <algorithm>
#include <cwchar>

namespace {

// Windows power setting identifiers (SUB_BATTERY and its DC values).
const GUID kSubBattery = {0xe73a048d, 0xbf27, 0x4f12,
                          {0x97, 0x31, 0x8b, 0x20, 0x76, 0xe8, 0x89, 0x1f}};
const GUID kBatFlagSlow = {0xbcded951, 0x187b, 0x4d05,
                           {0xbc, 0xcc, 0xf7, 0xe5, 0x19, 0x60, 0xc2, 0x58}};
const GUID kBatFlagCrit = {0x5dbb7c9f, 0x38e9, 0x40d2,
                           {0x97, 0x49, 0x4f, 0x8a, 0x0e, 0x9f, 0x64, 0x0f}};
const GUID kBatLevelLow = {0x8183ba9a, 0xe910, 0x48da,
                           {0x87, 0x69, 0x14, 0xae, 0x6d, 0xc1, 0x17, 0x0a}};
const GUID kBatLevelCrit = {0x9a66d8d7, 0x4ff7, 0x4ef9,
                            {0xb5, 0xa2, 0x5a, 0x32, 0x6c, 0xa2, 0xa4, 0x69}};
const GUID kBatLevelReserve = {0xf3c5027d, 0xcd16, 0x4930,
                               {0xaa, 0x6b, 0x90, 0xdb, 0x84, 0x4a, 0x8f, 0x00}};
const GUID kBatActionLow = {0xd8742dcb, 0x3e6a, 0x4b3c,
                            {0xb3, 0xfe, 0x37, 0x46, 0x23, 0xcd, 0xcf, 0x06}};
const GUID kBatActionCrit = {0x637ea02f, 0xbbcb, 0x4015,
                             {0x8e, 0x2c, 0xa1, 0xc7, 0xb9, 0xc0, 0xb5, 0x46}};

constexpr int kStartupDelayMs = 3500;

QString guidToString(const GUID &guid)
{
    wchar_t buffer[64] = {};
    StringFromGUID2(guid, buffer, 64);
    return QString::fromWCharArray(buffer);
}

bool guidFromString(const QString &text, GUID *guid)
{
    if (text.isEmpty() || !guid)
        return false;
    const std::wstring wide = text.toStdWString();
    return SUCCEEDED(IIDFromString(wide.c_str(), guid));
}

bool activeSchemeGuid(GUID *out)
{
    GUID *active = nullptr;
    const DWORD rc = PowerGetActiveScheme(nullptr, &active);
    if (rc != ERROR_SUCCESS || !active)
        return false;
    *out = *active;
    LocalFree(active);
    return true;
}

bool readDcValue(const GUID &scheme, const GUID &setting, int *out)
{
    DWORD value = 0;
    const DWORD rc = PowerReadDCValueIndex(nullptr, &scheme, &kSubBattery, &setting, &value);
    if (rc != ERROR_SUCCESS)
        return false;
    if (out)
        *out = static_cast<int>(value);
    return true;
}

bool writeFlagSlow(const GUID &scheme, int value, QString *error)
{
    const DWORD rc = PowerWriteDCValueIndex(nullptr, &scheme, &kSubBattery, &kBatFlagSlow,
                                            static_cast<DWORD>(value));
    if (rc == ERROR_SUCCESS)
        return true;
    const QString apiError = QStringLiteral("PowerWriteDCValueIndex 错误 %1").arg(rc);

    // Fallback: powercfg accepts the same scheme GUID and setting aliases and
    // works for the current user without elevation.
    QProcess process;
    process.setProgram(QStringLiteral("powercfg"));
    process.setArguments({QStringLiteral("/setdcvalueindex"), guidToString(scheme),
                          QStringLiteral("SUB_BATTERY"), QStringLiteral("BATFLAGSLOW"),
                          QString::number(value)});
    process.setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *args) { args->flags |= CREATE_NO_WINDOW; });
    process.start();
    if (!process.waitForStarted(3000)) {
        if (error)
            *error = apiError + QStringLiteral("；powercfg 无法启动");
        return false;
    }
    if (!process.waitForFinished(5000)) {
        process.kill();
        process.waitForFinished(1000);
        if (error)
            *error = apiError + QStringLiteral("；powercfg 超时");
        return false;
    }
    if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0)
        return true;
    if (error)
        *error = apiError + QStringLiteral("；powercfg 退出码 %1").arg(process.exitCode());
    return false;
}

} // namespace

int BatteryAlertState::minimumForCritical(int criticalLevel)
{
    if (criticalLevel < 0)
        return kMinThreshold;
    const int minimum = std::max(kMinThreshold, criticalLevel + kMinAboveCritical);
    return std::min(minimum, kMaxThreshold);
}

int BatteryAlertState::clampThreshold(int threshold, int criticalLevel)
{
    const int minimum = minimumForCritical(criticalLevel);
    return std::clamp(threshold, minimum, kMaxThreshold);
}

void BatteryAlertState::reset()
{
    m_notified = false;
}

bool BatteryAlertState::update(bool present, bool acConnected, bool charging, int percent, int threshold)
{
    const bool low = present && !acConnected && !charging && percent >= 0 && percent <= threshold;
    if (!low) {
        // Re-arm on AC, charging, no battery, or a recovery past the
        // hysteresis band. Staying inside (threshold, threshold + hysteresis)
        // keeps a fired alert from re-triggering on a 1% wobble.
        const bool recovered = !present || acConnected || charging || percent < 0
            || percent >= threshold + kResetHysteresis;
        if (recovered)
            m_notified = false;
        return false;
    }
    if (m_notified)
        return false;
    m_notified = true;
    return true;
}

BatteryAlertService::BatteryAlertService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_timer.setInterval(15000);
    connect(&m_timer, &QTimer::timeout, this, &BatteryAlertService::pollReconcile);
    m_startupTimer.setSingleShot(true);
    m_startupTimer.setInterval(kStartupDelayMs);
    connect(&m_startupTimer, &QTimer::timeout, this, [this]() {
        m_pendingStartupFire = false;
        m_initialDelayDone = true;
        evaluate();
    });
    if (m_settings) {
        connect(m_settings, &Settings::batteryTakeoverChanged, this,
                &BatteryAlertService::onTakeoverChanged);
        connect(m_settings, &Settings::batteryLowThresholdChanged, this,
                &BatteryAlertService::onThresholdChanged);
    }
}

BatteryAlertService::~BatteryAlertService()
{
    shutdown();
}

QString BatteryAlertService::backupFilePath()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("battery-notify-backup.json"));
}

QJsonObject BatteryAlertService::readBackup()
{
    QFile file(backupFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    return doc.isObject() ? doc.object() : QJsonObject();
}

bool BatteryAlertService::writeBackup(const QJsonObject &backup)
{
    QSaveFile file(backupFilePath());
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(backup).toJson(QJsonDocument::Compact));
    return file.commit();
}

BatteryAlertService::PowerSnapshot BatteryAlertService::readPowerSnapshot()
{
    PowerSnapshot snap;
    GUID active{};
    if (!activeSchemeGuid(&active)) {
        snap.error = QStringLiteral("PowerGetActiveScheme 失败");
        return snap;
    }
    snap.activeScheme = guidToString(active);
    readDcValue(active, kBatFlagSlow, &snap.flagSlow);
    readDcValue(active, kBatFlagCrit, &snap.flagCrit);
    readDcValue(active, kBatLevelLow, &snap.levelLow);
    readDcValue(active, kBatLevelCrit, &snap.levelCrit);
    readDcValue(active, kBatLevelReserve, &snap.levelReserve);
    readDcValue(active, kBatActionLow, &snap.actionLow);
    readDcValue(active, kBatActionCrit, &snap.actionCrit);
    return snap;
}

bool BatteryAlertService::restoreFromBackup(QString *error)
{
    const QJsonObject backup = readBackup();
    if (backup.isEmpty())
        return true;
    const QString schemeText = backup.value(QStringLiteral("scheme")).toString();
    const int original = backup.value(QStringLiteral("original")).toInt(-1);
    GUID scheme{};
    if (schemeText.isEmpty() || original < 0 || !guidFromString(schemeText, &scheme)) {
        QFile::remove(backupFilePath());
        return true;
    }
    QString writeError;
    if (!writeFlagSlow(scheme, original, &writeError)) {
        GUID active{};
        if (!activeSchemeGuid(&active)
            || guidToString(active).compare(schemeText, Qt::CaseInsensitive) != 0) {
            // The recorded scheme no longer exists; nothing left to restore.
            QFile::remove(backupFilePath());
            return true;
        }
        if (error)
            *error = writeError;
        return false;
    }
    int verify = -1;
    if (!readDcValue(scheme, kBatFlagSlow, &verify) || verify != original) {
        if (error)
            *error = QStringLiteral("恢复系统低电量通知失败（读回值 %1，期望 %2）")
                         .arg(verify)
                         .arg(original);
        return false;
    }
    QFile::remove(backupFilePath());
    return true;
}

bool BatteryAlertService::ensureSuppressed(QString *error)
{
    const PowerSnapshot snap = readPowerSnapshot();
    if (!snap.valid()) {
        fail(snap.error.isEmpty() ? QStringLiteral("无法读取活动电源方案") : snap.error);
        if (error)
            *error = m_error;
        return false;
    }
    if (snap.levelCrit >= 0)
        m_criticalLevel = snap.levelCrit;

    GUID active{};
    if (!guidFromString(snap.activeScheme, &active)) {
        fail(QStringLiteral("活动电源方案 GUID 无效"));
        if (error)
            *error = m_error;
        return false;
    }

    QJsonObject backup = readBackup();
    const QString backupScheme = backup.value(QStringLiteral("scheme")).toString();
    int original = backup.value(QStringLiteral("original")).toInt(-1);
    bool needBackupWrite = false;
    if (!backup.isEmpty() && !backupScheme.isEmpty()
        && backupScheme.compare(snap.activeScheme, Qt::CaseInsensitive) != 0) {
        // The power scheme changed while takeover was active: restore the old
        // scheme's original value before suppressing the new one.
        GUID oldGuid{};
        const int oldOriginal = backup.value(QStringLiteral("original")).toInt(-1);
        if (guidFromString(backupScheme, &oldGuid) && oldOriginal >= 0) {
            QString ignored;
            writeFlagSlow(oldGuid, oldOriginal, &ignored);
        }
        QFile::remove(backupFilePath());
        backup = QJsonObject();
        needBackupWrite = true;
    }
    if (backup.isEmpty()) {
        original = snap.flagSlow;
        needBackupWrite = true;
    }
    if (original < 0) {
        fail(QStringLiteral("无法读取系统低电量通知设置"));
        if (error)
            *error = m_error;
        return false;
    }

    if (snap.flagSlow != 0) {
        QString writeError;
        if (!writeFlagSlow(active, 0, &writeError)) {
            fail(writeError);
            if (error)
                *error = m_error;
            return false;
        }
        int verify = -1;
        if (!readDcValue(active, kBatFlagSlow, &verify) || verify != 0) {
            QString ignored;
            writeFlagSlow(active, original, &ignored);
            fail(QStringLiteral("写入系统低电量通知设置失败（读回值 %1）").arg(verify));
            if (error)
                *error = m_error;
            return false;
        }
    }

    if (needBackupWrite) {
        QJsonObject next;
        next.insert(QStringLiteral("scheme"), snap.activeScheme);
        next.insert(QStringLiteral("flagSlow"), 0);
        next.insert(QStringLiteral("original"), original);
        next.insert(QStringLiteral("updatedAt"),
                    QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!writeBackup(next)) {
            if (snap.flagSlow != 0) {
                QString ignored;
                writeFlagSlow(active, original, &ignored);
            }
            fail(QStringLiteral("无法写入低电量通知备份文件"));
            if (error)
                *error = m_error;
            return false;
        }
    }

    m_appliedScheme = snap.activeScheme;
    if (!m_error.isEmpty()) {
        m_error.clear();
        emit changed();
    }
    return true;
}

bool BatteryAlertService::restoreSuppressed(QString *error)
{
    const bool ok = restoreFromBackup(error);
    if (ok) {
        m_appliedScheme.clear();
        if (!m_error.isEmpty()) {
            m_error.clear();
            emit changed();
        }
    } else {
        fail(error && !error->isEmpty() ? *error
                                        : QStringLiteral("恢复系统低电量通知失败"));
    }
    return ok;
}

void BatteryAlertService::fail(const QString &message)
{
    m_error = message;
    emit changed();
}

void BatteryAlertService::start()
{
    if (m_started)
        return;
    m_started = true;
    const PowerSnapshot snap = readPowerSnapshot();
    if (snap.levelCrit >= 0)
        m_criticalLevel = snap.levelCrit;
    if (m_settings && m_settings->batteryTakeover()) {
        ensureSuppressed();
    } else if (QFile::exists(backupFilePath())) {
        // Crash recovery: takeover is off but a backup was left behind.
        restoreSuppressed();
    }
    m_timer.start();
    evaluate();
    emit changed();
}

void BatteryAlertService::shutdown()
{
    if (!m_started)
        return;
    m_started = false;
    m_timer.stop();
    m_startupTimer.stop();
    m_pendingStartupFire = false;
    if (QFile::exists(backupFilePath())) {
        QString ignored;
        restoreSuppressed(&ignored);
    }
}

void BatteryAlertService::updateBattery(bool present, bool acConnected, bool charging, int percent)
{
    if (present == m_present && acConnected == m_ac && charging == m_charging
        && percent == m_percent)
        return;
    m_present = present;
    m_ac = acConnected;
    m_charging = charging;
    m_percent = percent;
    evaluate();
}

bool BatteryAlertService::takeoverEnabled() const
{
    return m_settings && m_settings->batteryTakeover();
}

int BatteryAlertService::criticalLevel() const
{
    if (m_criticalLevel < 0) {
        const PowerSnapshot snap = readPowerSnapshot();
        m_criticalLevel = snap.levelCrit;
    }
    return m_criticalLevel;
}

int BatteryAlertService::effectiveThreshold(int *criticalLevelOut) const
{
    const int crit = criticalLevel();
    if (criticalLevelOut)
        *criticalLevelOut = crit;
    const int threshold = m_settings ? m_settings->batteryLowThreshold()
                                     : BatteryAlertState::kDefaultThreshold;
    return BatteryAlertState::clampThreshold(threshold, crit);
}

bool BatteryAlertService::suppressionActive() const
{
    return QFile::exists(backupFilePath());
}

void BatteryAlertService::onTakeoverChanged()
{
    if (!m_settings)
        return;
    if (m_settings->batteryTakeover()) {
        ensureSuppressed();
        m_state.reset();
        m_initialDelayDone = true;
        m_pendingStartupFire = false;
        m_startupTimer.stop();
        evaluate();
    } else {
        m_state.reset();
        m_pendingStartupFire = false;
        m_startupTimer.stop();
        restoreSuppressed();
        m_initialDelayDone = true;
    }
    emit changed();
}

void BatteryAlertService::onThresholdChanged()
{
    evaluate();
    emit changed();
}

void BatteryAlertService::evaluate()
{
    if (!m_settings || !m_settings->batteryTakeover()) {
        if (m_state.notified())
            m_state.reset();
        m_startupTimer.stop();
        m_pendingStartupFire = false;
        return;
    }
    const int threshold = effectiveThreshold();
    BatteryAlertState probe = m_state;
    const bool fire = probe.update(m_present, m_ac, m_charging, m_percent, threshold);
    if (!fire) {
        m_state = probe;
        if (m_startupTimer.isActive()) {
            m_startupTimer.stop();
            m_pendingStartupFire = false;
        }
        m_initialDelayDone = true;
        return;
    }
    if (!m_initialDelayDone || m_pendingStartupFire) {
        // Battery already below the threshold at launch: wait a few seconds
        // before alerting so the startup burst does not flash the card.
        if (!m_startupTimer.isActive()) {
            m_pendingStartupFire = true;
            m_startupTimer.start();
        }
        return;
    }
    m_state = probe;
    emit lowBattery(m_percent, threshold);
}

void BatteryAlertService::pollReconcile()
{
    if (!m_settings)
        return;
    if (m_settings->batteryTakeover())
        ensureSuppressed();
    evaluate();
}
