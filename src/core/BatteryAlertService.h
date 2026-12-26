#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

class Settings;

/// Pure low-battery alert state machine (no Win32 calls), unit-tested.
class BatteryAlertState
{
public:
    static constexpr int kDefaultThreshold = 20;
    static constexpr int kMinThreshold = 5;
    static constexpr int kMaxThreshold = 50;
    static constexpr int kResetHysteresis = 4;
    static constexpr int kMinAboveCritical = 2;

    /// Smallest allowed threshold for a given Windows critical battery level.
    static int minimumForCritical(int criticalLevel);
    /// Clamp a user threshold into 5..50 and keep it at least 2 above the
    /// system critical level.
    static int clampThreshold(int threshold, int criticalLevel);

    void reset();
    /// Feed a battery snapshot. Returns true exactly on the transition that
    /// should fire the alert (once per discharge; re-arms on AC, charging,
    /// no battery, or recovery above threshold + hysteresis).
    bool update(bool present, bool acConnected, bool charging, int percent, int threshold);
    bool notified() const { return m_notified; }

private:
    bool m_notified = false;
};

/// Takes over the Windows low-battery notification: suppresses the active power
/// scheme's DC BATFLAGSLOW while enabled (with a crash-safe backup), and emits
/// lowBattery() from Tender's own state machine.
class BatteryAlertService : public QObject
{
    Q_OBJECT
public:
    struct PowerSnapshot {
        QString activeScheme;
        int flagSlow = -1;
        int flagCrit = -1;
        int levelLow = -1;
        int levelCrit = -1;
        int levelReserve = -1;
        int actionLow = -1;
        int actionCrit = -1;
        QString error;
        bool valid() const { return !activeScheme.isEmpty(); }
    };

    explicit BatteryAlertService(Settings *settings, QObject *parent = nullptr);
    ~BatteryAlertService() override;

    static PowerSnapshot readPowerSnapshot();
    static QString backupFilePath();
    static QJsonObject readBackup();
    static bool writeBackup(const QJsonObject &backup);
    /// Restore BATFLAGSLOW from the backup file (CLI / crash recovery).
    static bool restoreFromBackup(QString *error = nullptr);

    void start();
    void shutdown();
    void updateBattery(bool present, bool acConnected, bool charging, int percent);

    bool takeoverEnabled() const;
    int criticalLevel() const;
    int effectiveThreshold(int *criticalLevelOut = nullptr) const;
    QString lastError() const { return m_error; }
    bool suppressionActive() const;
    QString appliedScheme() const { return m_appliedScheme; }

    bool ensureSuppressed(QString *error = nullptr);
    bool restoreSuppressed(QString *error = nullptr);

signals:
    void lowBattery(int percent, int threshold);
    void changed();

private:
    void onTakeoverChanged();
    void onThresholdChanged();
    void evaluate();
    void pollReconcile();
    void fail(const QString &message);

    Settings *m_settings = nullptr;
    BatteryAlertState m_state;
    QTimer m_timer;
    QTimer m_startupTimer;
    bool m_started = false;
    bool m_initialDelayDone = false;
    bool m_pendingStartupFire = false;
    bool m_present = false;
    bool m_ac = false;
    bool m_charging = false;
    int m_percent = -1;
    mutable int m_criticalLevel = -1;
    QString m_appliedScheme;
    QString m_error;
};
