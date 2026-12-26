#pragma once

#include <QObject>
#include <QString>
#include <QThread>

class FingerprintWorker;

/// GUI-thread facade for Windows Biometric Framework (WinBio) fingerprint
/// verification. Tender never stores or exports fingerprint data: Windows
/// Hello owns enrollment and the WBF only returns Match / RejectDetail.
class FingerprintService : public QObject
{
    Q_OBJECT
public:
    struct Availability
    {
        bool serviceRunning = false;
        bool devicePresent = false;
        bool enrolled = false;
        int unitCount = 0;
        QString deviceName;
        QString error;
    };

    explicit FingerprintService(QObject *parent = nullptr);
    ~FingerprintService() override;

    /// Fast probe (enumerates units + checks enrolled factors for the current
    /// user); never waits for a finger and never lights the sensor.
    static Availability probe();
    /// UI state key: disabled | service_unavailable | no_device | not_enrolled | ready
    static QString availabilityState(const Availability &availability, bool enabled);
    /// CLI probe (--fingerprint-probe / --fingerprint-verify). Returns true when
    /// the probe itself ran; writes JSON to outFile (or stdout when empty).
    static bool runProbe(const QString &outFile, int verifySeconds);

    Availability availability() const { return m_availability; }
    void refreshAvailability();
    void beginVerify();
    void stop();
    bool verifying() const { return m_verifying; }

signals:
    void availabilityChanged();
    void stateChanged(const QString &state, const QString &text);
    void verified();

private:
    void ensureWorker();
    void onWorkerState(const QString &state, const QString &text);
    void onWorkerVerified();

    QThread *m_thread = nullptr;
    FingerprintWorker *m_worker = nullptr;
    Availability m_availability;
    bool m_verifying = false;
};
