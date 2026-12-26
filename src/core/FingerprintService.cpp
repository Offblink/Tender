#include "core/FingerprintService.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QTextStream>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include <windows.h>
#include <winsvc.h>
#include <winbio.h>
#include <winbio_err.h>
#include <winbio_types.h>

namespace {

QString hrText(HRESULT hr)
{
    return QStringLiteral("0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
}

bool currentUserIdentity(WINBIO_IDENTITY *out)
{
    if (!out)
        return false;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    if (size == 0) {
        CloseHandle(token);
        return false;
    }
    QByteArray buffer(static_cast<int>(size), 0);
    if (!GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) {
        CloseHandle(token);
        return false;
    }
    CloseHandle(token);
    auto *user = reinterpret_cast<TOKEN_USER *>(buffer.data());
    const DWORD sidLen = GetLengthSid(user->User.Sid);
    if (sidLen == 0 || sidLen > SECURITY_MAX_SID_SIZE)
        return false;
    out->Type = WINBIO_ID_TYPE_SID;
    out->Value.AccountSid.Size = sidLen;
    memcpy(out->Value.AccountSid.Data, user->User.Sid, sidLen);
    return true;
}

bool serviceRunning()
{
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm)
        return false;
    bool running = false;
    SC_HANDLE svc = OpenServiceW(scm, L"WbioSrvc", SERVICE_QUERY_STATUS);
    if (svc) {
        SERVICE_STATUS status{};
        if (QueryServiceStatus(svc, &status))
            running = status.dwCurrentState == SERVICE_RUNNING;
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return running;
}

HRESULT openSession(WINBIO_SESSION_HANDLE *session)
{
    return WinBioOpenSession(static_cast<WINBIO_BIOMETRIC_TYPE>(WINBIO_TYPE_FINGERPRINT),
                             static_cast<WINBIO_POOL_TYPE>(WINBIO_POOL_SYSTEM),
                             static_cast<WINBIO_SESSION_FLAGS>(WINBIO_FLAG_DEFAULT),
                             nullptr, 0, WINBIO_DB_DEFAULT, session);
}

} // namespace

class FingerprintWorker : public QObject
{
    Q_OBJECT
public:
    explicit FingerprintWorker(QObject *parent = nullptr)
        : QObject(parent)
    {
    }
    ~FingerprintWorker() override { cancel(); }

    void cancel()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cancelRequested = true;
        if (m_session) {
            // WinBioCancel is safe to call from another thread while
            // WinBioVerify is blocking on the worker thread.
            WinBioCancel(m_session);
        }
    }

    void resetCancel()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cancelRequested = false;
    }

public slots:
    void shutdown() {}

    void startVerify()
    {
        WINBIO_IDENTITY identity{};
        if (!currentUserIdentity(&identity)) {
            emit stateChanged(QStringLiteral("error"), QStringLiteral("无法读取当前 Windows 用户身份"));
            return;
        }
        WINBIO_SESSION_HANDLE session = 0;
        HRESULT hr = S_OK;
        for (int attempt = 0; attempt < 4; ++attempt) {
            hr = openSession(&session);
            if (SUCCEEDED(hr))
                break;
            if (hr != WINBIO_E_DEVICE_BUSY || cancelled() || attempt == 3)
                break;
            QThread::msleep(500);
        }
        if (FAILED(hr) || session == 0) {
            emit stateChanged(QStringLiteral("unavailable"),
                              QStringLiteral("指纹设备不可用（") + hrText(hr) + QStringLiteral("）"));
            return;
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_session = session;
            if (m_cancelRequested)
                WinBioCancel(session);
        }
        WINBIO_UNIT_ID unit = 0;
        BOOLEAN match = FALSE;
        WINBIO_REJECT_DETAIL reject = 0;
        hr = S_OK;
        for (int attempt = 0; attempt < 4; ++attempt) {
            hr = WinBioVerify(session, &identity, 0xFF /* WINBIO_SUBTYPE_ANY */, &unit, &match,
                              &reject);
            if (hr == WINBIO_E_DEVICE_BUSY && !cancelled() && attempt < 3) {
                QThread::msleep(500);
                continue;
            }
            break;
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_session = 0;
        }
        WinBioCloseSession(session);
        if (hr == WINBIO_E_CANCELED || cancelled()) {
            emit stateChanged(QStringLiteral("idle"), QString());
            return;
        }
        if (SUCCEEDED(hr) && match) {
            emit stateChanged(QStringLiteral("matched"), QStringLiteral("指纹匹配"));
            emit verified();
            return;
        }
        if ((SUCCEEDED(hr) && !match) || hr == WINBIO_E_NO_MATCH
            || hr == WINBIO_E_BAD_CAPTURE) {
            emit stateChanged(QStringLiteral("mismatch"),
                              QStringLiteral("未识别到指纹，请重试"));
            return;
        }
        emit stateChanged(QStringLiteral("error"),
                          QStringLiteral("指纹验证失败（") + hrText(hr) + QStringLiteral("）"));
    }

signals:
    void stateChanged(const QString &state, const QString &text);
    void verified();

private:
    bool cancelled()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_cancelRequested;
    }

    std::mutex m_mutex;
    WINBIO_SESSION_HANDLE m_session = 0;
    bool m_cancelRequested = false;
};

FingerprintService::FingerprintService(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<QString>("QString");
}

FingerprintService::~FingerprintService()
{
    if (m_thread) {
        if (m_worker)
            m_worker->cancel();
        if (m_worker)
            QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
        m_thread->quit();
        m_thread->wait(4000);
    }
    m_worker = nullptr;
}

FingerprintService::Availability FingerprintService::probe()
{
    Availability availability;
    availability.serviceRunning = serviceRunning();

    WINBIO_UNIT_SCHEMA *units = nullptr;
    SIZE_T count = 0;
    const HRESULT hr =
        WinBioEnumBiometricUnits(static_cast<WINBIO_BIOMETRIC_TYPE>(WINBIO_TYPE_FINGERPRINT),
                                 &units, &count);
    if (SUCCEEDED(hr)) {
        availability.unitCount = static_cast<int>(count);
        availability.devicePresent = count > 0;
        if (count > 0 && units && units[0].Description) {
            availability.deviceName = QString::fromWCharArray(units[0].Description);
        }
        if (units)
            WinBioFree(units);
    } else if (availability.error.isEmpty()) {
        availability.error = hrText(hr);
    }

    WINBIO_IDENTITY identity{};
    if (currentUserIdentity(&identity)) {
        WINBIO_BIOMETRIC_TYPE factors = 0;
        const HRESULT fhr = WinBioGetEnrolledFactors(&identity, &factors);
        if (SUCCEEDED(fhr))
            availability.enrolled =
                (factors & static_cast<WINBIO_BIOMETRIC_TYPE>(WINBIO_TYPE_FINGERPRINT)) != 0;
        else if (availability.error.isEmpty())
            availability.error = hrText(fhr);
    } else if (availability.error.isEmpty()) {
        availability.error = QStringLiteral("identity-unavailable");
    }
    return availability;
}

QString FingerprintService::availabilityState(const Availability &availability, bool enabled)
{
    if (!enabled)
        return QStringLiteral("disabled");
    if (!availability.devicePresent)
        return availability.serviceRunning ? QStringLiteral("no_device")
                                           : QStringLiteral("service_unavailable");
    if (!availability.enrolled)
        return QStringLiteral("not_enrolled");
    return QStringLiteral("ready");
}

bool FingerprintService::runProbe(const QString &outFile, int verifySeconds)
{
    const Availability availability = probe();

    WINBIO_SESSION_HANDLE session = 0;
    const HRESULT openHr = openSession(&session);

    HRESULT verifyProbeHr = E_FAIL;
    BOOLEAN verifyMatch = FALSE;
    WINBIO_REJECT_DETAIL verifyReject = 0;
    bool sessionOpened = SUCCEEDED(openHr) && session;

    if (sessionOpened && verifySeconds <= 0) {
        // Non-blocking probe: issue WinBioVerify on a worker, cancel it after
        // a short delay. WINBIO_E_CANCELED proves the call was accepted and
        // is waiting for a finger.
        WINBIO_IDENTITY identity{};
        currentUserIdentity(&identity);
        HRESULT verifyHr = E_FAIL;
        BOOLEAN match = FALSE;
        WINBIO_REJECT_DETAIL reject = 0;
        std::thread worker([&]() {
            WINBIO_UNIT_ID unit = 0;
            verifyHr = WinBioVerify(session, &identity, 0xFF, &unit, &match, &reject);
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(350));
        WinBioCancel(session);
        worker.join();
        verifyProbeHr = verifyHr;
        verifyMatch = match;
        verifyReject = reject;
    } else if (sessionOpened && verifySeconds > 0) {
        WINBIO_IDENTITY identity{};
        currentUserIdentity(&identity);
        std::atomic<bool> done{false};
        HRESULT verifyHr = E_FAIL;
        BOOLEAN match = FALSE;
        WINBIO_REJECT_DETAIL reject = 0;
        std::thread worker([&]() {
            WINBIO_UNIT_ID unit = 0;
            verifyHr = WinBioVerify(session, &identity, 0xFF, &unit, &match, &reject);
            done.store(true);
        });
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(verifySeconds);
        while (!done.load() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (!done.load())
            WinBioCancel(session);
        worker.join();
        verifyProbeHr = verifyHr;
        verifyMatch = match;
        verifyReject = reject;
    }
    if (sessionOpened)
        WinBioCloseSession(session);

    QJsonObject root;
    root.insert(QStringLiteral("serviceRunning"), availability.serviceRunning);
    root.insert(QStringLiteral("devicePresent"), availability.devicePresent);
    root.insert(QStringLiteral("enrolled"), availability.enrolled);
    root.insert(QStringLiteral("factorMask"), availability.enrolled ? 0x8 : 0);
    root.insert(QStringLiteral("unitCount"), availability.unitCount);
    root.insert(QStringLiteral("deviceName"), availability.deviceName);
    root.insert(QStringLiteral("availabilityError"), availability.error);
    root.insert(QStringLiteral("openSessionHr"), static_cast<qint64>(openHr));
    root.insert(QStringLiteral("openSessionHrHex"), hrText(openHr));
    root.insert(QStringLiteral("verifyProbeHr"),
                sessionOpened ? static_cast<qint64>(verifyProbeHr) : 0);
    root.insert(QStringLiteral("verifyProbeHrHex"),
                sessionOpened ? hrText(verifyProbeHr) : QString());
    root.insert(QStringLiteral("match"), verifyMatch ? true : false);
    root.insert(QStringLiteral("rejectDetail"), static_cast<int>(verifyReject));
    root.insert(QStringLiteral("mode"),
                verifySeconds > 0 ? QStringLiteral("verify") : QStringLiteral("probe"));

    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (!outFile.isEmpty()) {
        QFile file(outFile);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        file.write(payload);
        file.close();
    } else {
        QTextStream(stdout) << QString::fromUtf8(payload);
    }
    return sessionOpened;
}

void FingerprintService::ensureWorker()
{
    if (m_thread)
        return;
    m_thread = new QThread(this);
    m_worker = new FingerprintWorker();
    m_worker->moveToThread(m_thread);
    connect(m_worker, &FingerprintWorker::stateChanged, this, &FingerprintService::onWorkerState);
    connect(m_worker, &FingerprintWorker::verified, this, &FingerprintService::onWorkerVerified);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread->start();
}

void FingerprintService::refreshAvailability()
{
    const Availability next = probe();
    const bool changed = next.serviceRunning != m_availability.serviceRunning
        || next.devicePresent != m_availability.devicePresent
        || next.enrolled != m_availability.enrolled || next.unitCount != m_availability.unitCount
        || next.deviceName != m_availability.deviceName || next.error != m_availability.error;
    m_availability = next;
    if (changed)
        emit availabilityChanged();
}

void FingerprintService::beginVerify()
{
    if (m_verifying)
        return;
    ensureWorker();
    m_verifying = true;
    m_worker->resetCancel();
    emit stateChanged(QStringLiteral("starting"), QStringLiteral("正在启动指纹验证…"));
    emit stateChanged(QStringLiteral("scanning"), QStringLiteral("请将手指放在指纹传感器上"));
    QMetaObject::invokeMethod(m_worker, "startVerify", Qt::QueuedConnection);
}

void FingerprintService::stop()
{
    if (m_worker)
        m_worker->cancel();
    if (m_verifying) {
        m_verifying = false;
        emit stateChanged(QStringLiteral("idle"), QString());
    }
}

void FingerprintService::onWorkerState(const QString &state, const QString &text)
{
    if (state == QStringLiteral("matched") || state == QStringLiteral("mismatch")
        || state == QStringLiteral("unavailable") || state == QStringLiteral("error")
        || state == QStringLiteral("idle")) {
        m_verifying = false;
    }
    emit stateChanged(state, text);
}

void FingerprintService::onWorkerVerified()
{
    emit verified();
}

#include "FingerprintService.moc"
