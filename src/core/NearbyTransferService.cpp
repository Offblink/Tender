#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <winrt/base.h>

#include "core/NearbyTransferService.h"

#include "core/HotspotController.h"
#include "core/NearbyCrypto.h"
#include "core/NearbyDiscovery.h"
#include "core/NearbyProtocol.h"
#include "core/NearbyStore.h"
#include "core/NearbyTransport.h"
#include "core/Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMetaObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <chrono>
#include <functional>

namespace {

struct ApartmentScope {
    ApartmentScope()
    {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {
        }
    }
};

QString formatBytes(quint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    const double kb = double(bytes) / 1024.0;
    if (kb < 1024.0)
        return QStringLiteral("%1 KB").arg(kb, 0, 'f', 1);
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
        return QStringLiteral("%1 MB").arg(mb, 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(mb / 1024.0, 0, 'f', 2);
}

bool firewallRulePresent()
{
    QProcess process;
    process.start(QStringLiteral("netsh"),
                  QStringList{QStringLiteral("advfirewall"), QStringLiteral("firewall"),
                              QStringLiteral("show"), QStringLiteral("rule"),
                              QStringLiteral("name=Tender Nearby Transfer")});
    if (!process.waitForFinished(2000))
        return false;
    return process.exitCode() == 0
           && QString::fromLocal8Bit(process.readAllStandardOutput())
                  .contains(QStringLiteral("Tender Nearby Transfer"));
}

// 局域网接收端需要在 Windows 防火墙放行入站 47654（WLAN 常被标成公用网络，
// 默认策略静默丢包，症状是发送端 connect 超时而非 refused）。规则缺失时弹一次
// UAC 由 netsh 添加；已存在则直接返回。
bool ensureInboundFirewallRule()
{
    if (firewallRulePresent())
        return true;
    wchar_t params[] =
        L"advfirewall firewall add rule name=\"Tender Nearby Transfer\" dir=in action=allow "
        L"protocol=TCP localport=47654 remoteip=localsubnet profile=any";
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = L"netsh.exe";
    info.lpParameters = params;
    info.nShow = SW_HIDE;
    if (ShellExecuteExW(&info) && info.hProcess) {
        WaitForSingleObject(info.hProcess, 20000);
        CloseHandle(info.hProcess);
    }
    return firewallRulePresent();
}

bool parseBleAddress(const QString &text, quint64 *out)
{
    const QStringList parts = text.trimmed().split(QLatin1Char(':'));
    if (parts.size() != 6)
        return false;
    quint64 value = 0;
    for (const QString &part : parts) {
        bool ok = false;
        const uint byte = part.toUInt(&ok, 16);
        if (!ok || byte > 0xFF)
            return false;
        value = (value << 8) | byte;
    }
    if (out)
        *out = value;
    return true;
}

bool writeJsonFile(const QString &path, const QJsonObject &object)
{
    if (path.isEmpty())
        return false;
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    return out.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) >= 0;
}

QJsonObject resultToJson(const NearbyFileResult &r)
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), int(r.id));
    o.insert(QStringLiteral("name"), r.name);
    o.insert(QStringLiteral("size"), double(r.size));
    o.insert(QStringLiteral("bytesOnWire"), double(r.bytesOnWire));
    o.insert(QStringLiteral("resumedFrom"), double(r.resumedFrom));
    o.insert(QStringLiteral("sha256"), r.sha256);
    o.insert(QStringLiteral("path"), r.path);
    o.insert(QStringLiteral("ok"), r.ok);
    o.insert(QStringLiteral("error"), r.error);
    return o;
}

} // namespace

NearbyTransferService::NearbyTransferService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    QString warning;
    m_store.load(&warning);
    if (!warning.isEmpty())
        m_error = warning;
    if (m_store.hasActiveHotspotBackup()) {
        QString recoverError;
        recoverHotspotBackup(m_store, &recoverError);
    }
    m_syncTimer = new QTimer(this);
    m_syncTimer->setInterval(2000);
    QObject::connect(m_syncTimer, &QTimer::timeout, this, [this]() { syncPresence(); });
    m_syncTimer->start();
    QTimer::singleShot(600, this, [this]() { syncPresence(); });
}

NearbyTransferService::~NearbyTransferService()
{
    shutdown();
}

bool NearbyTransferService::recoverHotspotBackup(NearbyStore &store, QString *error)
{
    NearbyHotspotBackup backup;
    if (!store.loadHotspotBackup(&backup) || !backup.active)
        return false;
    HotspotController::Backup original;
    original.valid = true;
    original.wasOn = backup.wasOn;
    original.ssid = backup.ssid;
    original.passphrase = backup.passphrase;
    QString message;
    const bool ok = HotspotController::restoreAccessPoint(original, &message);
    store.clearHotspotBackup();
    if (!ok && error)
        *error = message;
    return true;
}

QString NearbyTransferService::deviceName() const
{
    if (m_settings) {
        const QString configured = m_settings->nearbyDeviceName().trimmed();
        if (!configured.isEmpty())
            return configured;
    }
    return m_store.name();
}

void NearbyTransferService::setDeviceName(const QString &name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return;
    if (m_settings)
        m_settings->setNearbyDeviceName(trimmed);
    m_store.setName(trimmed);
    std::lock_guard<std::mutex> lock(m_storeMutex);
    m_store.save();
    emit configChanged();
    emit stateChanged();
}

bool NearbyTransferService::enabled() const
{
    // 附近文件传输始终有效：没有总开关，只受锁定/传输中/热点占用限制。
    return true;
}

void NearbyTransferService::setEnabled(bool value)
{
    Q_UNUSED(value);
}

bool NearbyTransferService::bleRendezvous() const
{
    return !m_settings || m_settings->nearbyBleRendezvous();
}

void NearbyTransferService::setBleRendezvous(bool value)
{
    if (!m_settings || m_settings->nearbyBleRendezvous() == value)
        return;
    m_settings->setNearbyBleRendezvous(value);
    emit configChanged();
    syncPresence();
}

bool NearbyTransferService::autoAcceptTrusted() const
{
    return m_settings && m_settings->nearbyAutoAcceptTrusted();
}

void NearbyTransferService::setAutoAcceptTrusted(bool value)
{
    if (!m_settings || m_settings->nearbyAutoAcceptTrusted() == value)
        return;
    m_settings->setNearbyAutoAcceptTrusted(value);
    emit configChanged();
}

QString NearbyTransferService::lastDir() const
{
    return m_settings ? m_settings->nearbyLastDir() : QString();
}

void NearbyTransferService::setLastDir(const QString &dir)
{
    if (!m_settings)
        return;
    const QString native = dir.isEmpty() ? QString() : QDir::toNativeSeparators(dir);
    if (m_settings->nearbyLastDir() == native)
        return;
    m_settings->setNearbyLastDir(native);
    emit configChanged();
}

QString NearbyTransferService::receiveDir() const
{
    const QString configured = lastDir();
    return configured.isEmpty() ? defaultReceiveDir() : configured;
}

void NearbyTransferService::setReceiveDir(const QString &dir)
{
    if (!dir.isEmpty())
        setLastDir(dir);
}

QString NearbyTransferService::defaultReceiveDir() const
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (base.isEmpty())
        base = QDir::homePath() + QStringLiteral("/Downloads");
    return QDir::cleanPath(QDir(base).filePath(QStringLiteral("TenderNearby")));
}

QVariantList NearbyTransferService::trustedPeers() const
{
    QVariantList list;
    std::lock_guard<std::mutex> lock(m_storeMutex);
    for (const NearbyPeer &peer : m_store.trustedPeers()) {
        QVariantMap map;
        map.insert(QStringLiteral("deviceId"), peer.deviceId);
        map.insert(QStringLiteral("name"), peer.name);
        map.insert(QStringLiteral("lastSeen"), peer.lastSeen);
        const QByteArray publicBlob = QByteArray::fromBase64(peer.publicKey.toLatin1());
        map.insert(QStringLiteral("fingerprint"),
                   QString::fromLatin1(publicBlob.mid(8, 8).toHex()).toUpper());
        list.append(map);
    }
    return list;
}

QVariantList NearbyTransferService::sendFiles() const
{
    return m_pendingSendFiles;
}

QString NearbyTransferService::sendSummary() const
{
    if (m_pendingSendFiles.isEmpty())
        return QStringLiteral("未选择文件");
    quint64 total = 0;
    for (const QVariant &value : m_pendingSendFiles)
        total += quint64(value.toMap().value(QStringLiteral("size")).toDouble());
    return QStringLiteral("%1 个文件 · %2").arg(m_pendingSendFiles.size()).arg(formatBytes(total));
}

void NearbyTransferService::addSendFile(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        m_error = QStringLiteral("文件不存在：%1").arg(path);
        emit stateChanged();
        return;
    }
    const QString absolute = info.absoluteFilePath();
    for (const QVariant &value : m_pendingSendFiles) {
        if (value.toMap().value(QStringLiteral("path")).toString() == absolute)
            return;
    }
    QVariantMap map;
    map.insert(QStringLiteral("path"), absolute);
    map.insert(QStringLiteral("name"), info.fileName());
    map.insert(QStringLiteral("size"), double(info.size()));
    m_pendingSendFiles.append(map);
    emit sendFilesChanged();
}

void NearbyTransferService::removeSendFile(const QString &path)
{
    const QString absolute = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < m_pendingSendFiles.size(); ++i) {
        if (m_pendingSendFiles[i].toMap().value(QStringLiteral("path")).toString() == absolute) {
            m_pendingSendFiles.removeAt(i);
            emit sendFilesChanged();
            return;
        }
    }
}

void NearbyTransferService::clearSendFiles()
{
    if (m_pendingSendFiles.isEmpty())
        return;
    m_pendingSendFiles.clear();
    emit sendFilesChanged();
}

void NearbyTransferService::startSendQueue()
{
    QStringList files;
    for (const QVariant &value : m_pendingSendFiles)
        files.append(value.toMap().value(QStringLiteral("path")).toString());
    if (files.isEmpty()) {
        m_error = QStringLiteral("请先选择要发送的文件");
        emit stateChanged();
        return;
    }
    startSend(files);
}

void NearbyTransferService::setSendTarget(const QString &deviceId, const QString &name,
                                          const QString &address)
{
    const QString trimmed = deviceId.trimmed();
    if (m_sendTargetId == trimmed && m_sendTargetName == name
        && m_sendTargetAddress == address)
        return;
    m_sendTargetId = trimmed;
    m_sendTargetName = name;
    m_sendTargetAddress = address;
    emit targetChanged();
}

void NearbyTransferService::clearSendTarget()
{
    if (m_sendTargetId.isEmpty() && m_sendTargetName.isEmpty()
        && m_sendTargetAddress.isEmpty())
        return;
    m_sendTargetId.clear();
    m_sendTargetName.clear();
    m_sendTargetAddress.clear();
    emit targetChanged();
}

void NearbyTransferService::forgetPeer(const QString &deviceId)
{
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_storeMutex);
        changed = m_store.forgetPeer(deviceId);
        if (changed)
            m_store.save();
    }
    if (changed)
        emit peersChanged();
}

void NearbyTransferService::clearError()
{
    if (m_error.isEmpty())
        return;
    m_error.clear();
    emit stateChanged();
}

void NearbyTransferService::resetSessionUi()
{
    m_error.clear();
    m_summary.clear();
    m_status.clear();
    m_peerName.clear();
    m_peerId.clear();
    m_sasCode.clear();
    m_sasPending = false;
    m_offerPending = false;
    m_offerSummary.clear();
    m_offerFiles.clear();
    m_transfers.clear();
    m_devices.clear();
    m_hotspotSsid.clear();
    m_hostIp.clear();
    m_wifiRestored = true;
    m_bleActive = false;
    emit sasChanged();
    emit offerChanged();
    emit transfersChanged();
    emit devicesChanged();
}

void NearbyTransferService::joinWorker()
{
    if (m_worker.joinable())
        m_worker.join();
}

void NearbyTransferService::postState(const QString &state, const QString &status,
                                      const QString &error)
{
    QMetaObject::invokeMethod(this, [this, state, status, error]() {
        m_state = state;
        m_status = status;
        if (!error.isEmpty())
            m_error = error;
        if (state == QStringLiteral("done") || state == QStringLiteral("error"))
            m_summary = status;
        if (state == QStringLiteral("idle") || state == QStringLiteral("done")
            || state == QStringLiteral("error")) {
            m_sasPending = false;
            m_offerPending = false;
            emit sasChanged();
            emit offerChanged();
        }
        emit stateChanged();
    }, Qt::QueuedConnection);
}

void NearbyTransferService::postProgress(quint32 fileId, const QString &name, quint64 done,
                                         quint64 total)
{
    QMetaObject::invokeMethod(this, [this, fileId, name, done, total]() {
        QVariantList list = m_transfers;
        bool found = false;
        for (int i = 0; i < list.size(); ++i) {
            QVariantMap map = list[i].toMap();
            if (map.value(QStringLiteral("id")).toUInt() == fileId) {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                const qint64 lastMs = map.value(QStringLiteral("lastMs")).toLongLong();
                const quint64 lastDone = quint64(map.value(QStringLiteral("lastDone")).toDouble());
                double speed = map.value(QStringLiteral("speed")).toDouble();
                if (lastMs > 0 && now > lastMs && done >= lastDone) {
                    const double instant = double(done - lastDone) * 1000.0 / double(now - lastMs);
                    speed = speed > 0.0 ? speed * 0.7 + instant * 0.3 : instant;
                }
                map.insert(QStringLiteral("name"), name);
                map.insert(QStringLiteral("size"), double(total));
                map.insert(QStringLiteral("done"), double(done));
                map.insert(QStringLiteral("speed"), speed);
                map.insert(QStringLiteral("eta"),
                           speed > 1.0 ? double(total > done ? total - done : 0) / speed : -1.0);
                map.insert(QStringLiteral("status"),
                           done >= total ? QStringLiteral("verifying")
                                         : QStringLiteral("transferring"));
                map.insert(QStringLiteral("lastMs"), double(now));
                map.insert(QStringLiteral("lastDone"), double(done));
                list[i] = map;
                found = true;
                break;
            }
        }
        if (!found) {
            QVariantMap map;
            map.insert(QStringLiteral("id"), int(fileId));
            map.insert(QStringLiteral("name"), name);
            map.insert(QStringLiteral("size"), double(total));
            map.insert(QStringLiteral("done"), double(done));
            map.insert(QStringLiteral("speed"), 0.0);
            map.insert(QStringLiteral("eta"), -1.0);
            map.insert(QStringLiteral("status"), QStringLiteral("transferring"));
            map.insert(QStringLiteral("lastMs"), double(QDateTime::currentMSecsSinceEpoch()));
            map.insert(QStringLiteral("lastDone"), double(done));
            list.append(map);
        }
        m_transfers = list;
        emit transfersChanged();
    }, Qt::QueuedConnection);
}

void NearbyTransferService::postResults(const QVector<NearbyFileResult> &results, bool senderSide,
                                        const QString &errorText, const QString &peerId,
                                        const QString &peerName)
{
    QMetaObject::invokeMethod(this, [this, results, senderSide, errorText, peerId, peerName]() {
        QVariantList list = m_transfers;
        int okCount = 0;
        quint64 okBytes = 0;
        for (const NearbyFileResult &result : results) {
            bool found = false;
            for (int i = 0; i < list.size(); ++i) {
                QVariantMap map = list[i].toMap();
                if (map.value(QStringLiteral("id")).toUInt() != result.id)
                    continue;
                map.insert(QStringLiteral("name"), result.name);
                map.insert(QStringLiteral("size"), double(result.size));
                if (result.ok)
                    map.insert(QStringLiteral("done"), double(result.size));
                map.insert(QStringLiteral("status"),
                           result.ok ? QStringLiteral("done") : QStringLiteral("error"));
                map.insert(QStringLiteral("path"), result.path);
                map.insert(QStringLiteral("sha256"), result.sha256);
                map.insert(QStringLiteral("resumedFrom"), double(result.resumedFrom));
                map.insert(QStringLiteral("bytesOnWire"), double(result.bytesOnWire));
                if (!result.ok)
                    map.insert(QStringLiteral("error"),
                               result.error.isEmpty() ? errorText : result.error);
                map.insert(QStringLiteral("speed"), 0.0);
                map.insert(QStringLiteral("eta"), -1.0);
                list[i] = map;
                found = true;
                break;
            }
            if (!found) {
                QVariantMap map;
                map.insert(QStringLiteral("id"), int(result.id));
                map.insert(QStringLiteral("name"), result.name);
                map.insert(QStringLiteral("size"), double(result.size));
                map.insert(QStringLiteral("done"), result.ok ? double(result.size) : 0.0);
                map.insert(QStringLiteral("status"),
                           result.ok ? QStringLiteral("done") : QStringLiteral("error"));
                map.insert(QStringLiteral("path"), result.path);
                map.insert(QStringLiteral("sha256"), result.sha256);
                map.insert(QStringLiteral("resumedFrom"), double(result.resumedFrom));
                map.insert(QStringLiteral("bytesOnWire"), double(result.bytesOnWire));
                if (!result.ok)
                    map.insert(QStringLiteral("error"),
                               result.error.isEmpty() ? errorText : result.error);
                map.insert(QStringLiteral("speed"), 0.0);
                map.insert(QStringLiteral("eta"), -1.0);
                list.append(map);
            }
            if (result.ok) {
                ++okCount;
                okBytes += result.size;
            }
        }
        if (!errorText.isEmpty()) {
            for (int i = 0; i < list.size(); ++i) {
                QVariantMap map = list[i].toMap();
                const QString status = map.value(QStringLiteral("status")).toString();
                if (status == QStringLiteral("waiting") || status == QStringLiteral("transferring")
                    || status == QStringLiteral("verifying")) {
                    map.insert(QStringLiteral("status"), QStringLiteral("error"));
                    map.insert(QStringLiteral("error"), errorText);
                    list[i] = map;
                }
            }
        }
        m_transfers = list;
        if (okCount > 0) {
            m_summary = (senderSide ? QStringLiteral("已发送 %1 个文件 · %2")
                                    : QStringLiteral("已接收 %1 个文件 · %2"))
                            .arg(okCount)
                            .arg(formatBytes(okBytes));
        } else if (!errorText.isEmpty()) {
            m_summary = errorText;
        }
        QVariantList finished;
        for (const NearbyFileResult &result : results) {
            QVariantMap map;
            map.insert(QStringLiteral("name"), result.name);
            map.insert(QStringLiteral("size"), double(result.size));
            map.insert(QStringLiteral("done"), result.ok ? double(result.size) : 0.0);
            map.insert(QStringLiteral("ok"), result.ok);
            map.insert(QStringLiteral("status"), result.ok ? QStringLiteral("done")
                                                          : QStringLiteral("error"));
            map.insert(QStringLiteral("path"), result.path);
            map.insert(QStringLiteral("sha256"), result.sha256);
            map.insert(QStringLiteral("error"), result.error.isEmpty() ? errorText : result.error);
            finished.append(map);
        }
        const QString resolvedPeerId = peerId.isEmpty() ? m_peerId : peerId;
        const QString resolvedPeerName = peerName.isEmpty() ? m_peerName : peerName;
        if (!resolvedPeerId.isEmpty() && m_peerId.isEmpty())
            m_peerId = resolvedPeerId;
        emit transfersChanged();
        emit stateChanged();
        if (!finished.isEmpty() || !errorText.isEmpty())
            emit transferFinished(senderSide, resolvedPeerId, resolvedPeerName, finished,
                                  errorText);
    }, Qt::QueuedConnection);
}

void NearbyTransferService::postDevices(const QVariantList &devices)
{
    QMetaObject::invokeMethod(this, [this, devices]() {
        QVariantList enriched = devices;
        {
            std::lock_guard<std::mutex> lock(m_storeMutex);
            for (int i = 0; i < enriched.size(); ++i) {
                QVariantMap map = enriched[i].toMap();
                const QString deviceId = map.value(QStringLiteral("deviceId")).toString();
                if (!deviceId.isEmpty())
                    map.insert(QStringLiteral("trusted"), m_store.isTrusted(deviceId));
                enriched[i] = map;
            }
        }
        m_devices = enriched;
        emit devicesChanged();
    }, Qt::QueuedConnection);
}

bool NearbyTransferService::waitForDecision(int kind, const QString &sas, const NearbyOffer &offer)
{
    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        m_waitKind = kind;
        m_waitAnswered = false;
        m_waitValue = false;
    }
    if (kind == 1) {
        QMetaObject::invokeMethod(this, [this, sas]() {
            m_sasCode = sas;
            m_sasPending = true;
            emit sasChanged();
            emit stateChanged();
        }, Qt::QueuedConnection);
    } else if (kind == 2) {
        QVariantList files;
        for (const NearbyFileEntry &entry : offer.files) {
            QVariantMap map;
            map.insert(QStringLiteral("id"), int(entry.id));
            map.insert(QStringLiteral("name"), entry.name);
            map.insert(QStringLiteral("size"), double(entry.size));
            files.append(map);
        }
        const QString summary =
            QStringLiteral("%1 个文件 · %2").arg(offer.files.size()).arg(formatBytes(offer.totalBytes));
        const QString peer = offer.peerName;
        QMetaObject::invokeMethod(this, [this, files, summary, peer]() {
            m_offerFiles = files;
            m_offerSummary = summary;
            m_peerName = peer;
            m_offerPending = true;
            emit offerChanged();
            emit stateChanged();
        }, Qt::QueuedConnection);
    }
    bool value = false;
    {
        std::unique_lock<std::mutex> lock(m_waitMutex);
        m_waitCv.wait_for(lock, std::chrono::seconds(60), [this]() {
            return m_waitAnswered || m_cancel.load();
        });
        value = m_waitAnswered && m_waitValue;
        m_waitKind = 0;
    }
    if (kind == 1) {
        QMetaObject::invokeMethod(this, [this]() {
            m_sasPending = false;
            emit sasChanged();
        }, Qt::QueuedConnection);
    } else if (kind == 2) {
        QMetaObject::invokeMethod(this, [this]() {
            m_offerPending = false;
            emit offerChanged();
        }, Qt::QueuedConnection);
    }
    return value && !m_cancel.load();
}

void NearbyTransferService::confirmSas(bool ok)
{
    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        if (m_waitKind != 1)
            return;
        m_waitValue = ok;
        m_waitAnswered = true;
    }
    m_waitCv.notify_all();
}

void NearbyTransferService::respondOffer(bool accept)
{
    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        if (m_waitKind != 2)
            return;
        m_waitValue = accept;
        m_waitAnswered = true;
    }
    m_waitCv.notify_all();
}

void NearbyTransferService::startReceive(const QString &directory)
{
    if (!m_settings)
        return;
    if (!m_settings->nearbyEnabled()) {
        m_error = QStringLiteral("附近传输当前不可用");
        m_state = QStringLiteral("error");
        emit stateChanged();
        return;
    }
    if (isLocked()) {
        m_error = QStringLiteral("Tender 已锁定，无法启动附近传输");
        emit stateChanged();
        return;
    }
    if (m_hotspotBusyChecker && m_hotspotBusyChecker()) {
        m_error = QStringLiteral("离开一下正在使用移动热点，请稍后再接收");
        m_state = QStringLiteral("error");
        emit stateChanged();
        return;
    }
    if (m_active.load()) {
        m_error = QStringLiteral("已有进行中的传输");
        emit stateChanged();
        return;
    }
    stopPresence();
    joinWorker();
    const QString dir = directory.isEmpty() ? receiveDir() : directory;
    if (dir.isEmpty()) {
        m_error = QStringLiteral("接收目录无效");
        emit stateChanged();
        return;
    }
    setLastDir(dir);
    const bool bleEnabled = m_settings->nearbyBleRendezvous();
    const bool autoTrust = m_settings->nearbyAutoAcceptTrusted();
    const QString localName = deviceName();
    resetSessionUi();
    m_role = QStringLiteral("receive");
    m_state = QStringLiteral("starting");
    m_status = QStringLiteral("正在准备接收…");
    emit stateChanged();
    m_cancel.store(false);
    m_active.store(true);
    emit activeChanged();
    m_worker = std::thread([this, dir, localName, bleEnabled, autoTrust]() {
        receiveWorker(dir, localName, false, 0, bleEnabled, autoTrust);
    });
}

void NearbyTransferService::stopReceive()
{
    if (m_role != QStringLiteral("receive") || !m_active.load())
        return;
    m_state = QStringLiteral("stopping");
    m_status = QStringLiteral("正在停止接收…");
    emit stateChanged();
    m_cancel.store(true);
    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        m_waitAnswered = true;
        m_waitValue = false;
    }
    m_waitCv.notify_all();
}

void NearbyTransferService::startSend(const QStringList &files)
{
    if (!m_settings)
        return;
    if (!m_settings->nearbyEnabled()) {
        m_error = QStringLiteral("附近传输当前不可用");
        m_state = QStringLiteral("error");
        emit stateChanged();
        return;
    }
    if (isLocked()) {
        m_error = QStringLiteral("Tender 已锁定，无法启动附近传输");
        emit stateChanged();
        return;
    }
    if (m_active.load()) {
        m_error = QStringLiteral("已有进行中的传输");
        emit stateChanged();
        return;
    }
    if (files.isEmpty()) {
        m_error = QStringLiteral("请先选择要发送的文件");
        emit stateChanged();
        return;
    }
    stopPresence();
    joinWorker();
    const bool bleEnabled = m_settings->nearbyBleRendezvous();
    const bool autoTrust = m_settings->nearbyAutoAcceptTrusted();
    const QString targetDeviceId = m_sendTargetId;
    const QString targetAddress = m_sendTargetAddress;
    resetSessionUi();
    m_role = QStringLiteral("send");
    m_state = QStringLiteral("discovering");
    m_status = QStringLiteral("正在扫描附近接收端…");
    QVariantList list;
    for (int i = 0; i < files.size(); ++i) {
        const QFileInfo info(files[i]);
        QVariantMap map;
        map.insert(QStringLiteral("id"), i + 1);
        map.insert(QStringLiteral("name"), info.fileName());
        map.insert(QStringLiteral("size"), double(info.size()));
        map.insert(QStringLiteral("done"), 0.0);
        map.insert(QStringLiteral("status"), QStringLiteral("waiting"));
        list.append(map);
    }
    m_transfers = list;
    emit stateChanged();
    emit transfersChanged();
    m_cancel.store(false);
    m_active.store(true);
    emit activeChanged();
    m_worker = std::thread([this, files, bleEnabled, autoTrust, targetDeviceId, targetAddress]() {
        sendWorker(files, bleEnabled, autoTrust, targetDeviceId, targetAddress);
    });
}

void NearbyTransferService::stopSend()
{
    if (m_role != QStringLiteral("send") || !m_active.load())
        return;
    m_state = QStringLiteral("stopping");
    m_status = QStringLiteral("正在停止发送并恢复 Wi-Fi…");
    emit stateChanged();
    m_cancel.store(true);
    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        m_waitAnswered = true;
        m_waitValue = false;
    }
    m_waitCv.notify_all();
}

void NearbyTransferService::cancelCurrent()
{
    if (m_role == QStringLiteral("receive"))
        stopReceive();
    else if (m_role == QStringLiteral("send"))
        stopSend();
}

void NearbyTransferService::retry()
{
    if (!m_settings || !m_settings->nearbyEnabled() || isLocked() || m_active.load())
        return;
    if (m_role == QStringLiteral("send") && !m_pendingSendFiles.isEmpty()) {
        startSendQueue();
        return;
    }
    if (m_role == QStringLiteral("send") && m_pendingSendFiles.isEmpty()) {
        // Started via startSend(files) outside the queue; keep the last transfer list as the retry set.
        QStringList files;
        for (const QVariant &value : m_transfers) {
            const QString path = value.toMap().value(QStringLiteral("path")).toString();
            if (!path.isEmpty())
                files.append(path);
        }
        if (!files.isEmpty()) {
            startSend(files);
            return;
        }
    }
    startReceive(QString());
}

void NearbyTransferService::shutdown()
{
    if (m_syncTimer)
        m_syncTimer->stop();
    m_presenceCancel.store(true);
    if (m_presenceThread.joinable())
        m_presenceThread.join();
    m_presenceActive.store(false);
    m_cancel.store(true);
    {
        std::lock_guard<std::mutex> lock(m_waitMutex);
        m_waitAnswered = true;
        m_waitValue = false;
    }
    m_waitCv.notify_all();
    if (m_worker.joinable())
        m_worker.join();
    m_active.store(false);
}

void NearbyTransferService::stopPresence()
{
    m_presenceCancel.store(true);
    if (m_presenceThread.joinable())
        m_presenceThread.join();
    if (m_presenceActive.exchange(false)) {
        m_bleActive = false;
        emit stateChanged();
    }
}

void NearbyTransferService::syncPresence()
{
    const bool allowed = m_settings && m_settings->nearbyEnabled()
                         && m_settings->nearbyBleRendezvous() && !isLocked()
                         && !m_active.load()
                         && !m_hotspotInUse.load()
                         && !(m_hotspotBusyChecker && m_hotspotBusyChecker());
    if (!allowed) {
        if (m_presenceThread.joinable() || m_presenceActive.load())
            stopPresence();
        return;
    }
    if (m_presenceActive.load())
        return;
    if (m_presenceThread.joinable())
        m_presenceThread.join();
    const QString localName = deviceName();
    const QString localDeviceId = m_store.deviceId();
    m_presenceCancel.store(false);
    m_presenceActive.store(true);
    emit stateChanged();
    m_presenceThread = std::thread([this, localName, localDeviceId]() {
        presenceWorker(localName, localDeviceId);
    });
}

void NearbyTransferService::presenceWorker(QString localName, QString deviceId)
{
    ApartmentScope apartment;
    NearbyBleAdvertiser ble;
    NearbyBleScanner scanner;
    QJsonObject payload;
    payload.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
    payload.insert(QStringLiteral("deviceId"), deviceId);
    payload.insert(QStringLiteral("name"), localName);
    payload.insert(QStringLiteral("state"), QStringLiteral("available"));
    const QByteArray payloadBytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);

    bool bleOk = false;
    bool scanOk = false;
    bool autoReceiveRequested = false;
    struct MetaEntry {
        qint64 at = 0;
        QJsonObject object;
    };
    QHash<QString, MetaEntry> cache;
    while (!m_presenceCancel.load()) {
        if (!bleOk) {
            bleOk = ble.start(payloadBytes, nullptr);
            if (bleOk) {
                QMetaObject::invokeMethod(this, [this]() {
                    m_bleActive = true;
                    emit stateChanged();
                }, Qt::QueuedConnection);
            }
        }
        if (!scanOk)
            scanOk = scanner.start(nullptr);
        if (!bleOk || !scanOk) {
            for (int waited = 0; waited < 2000 && !m_presenceCancel.load(); waited += 100)
                Sleep(100);
            continue;
        }
        const QVector<NearbyBleDevice> found = scanner.devices();
        QVariantList list;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const NearbyBleDevice &device : found) {
            const QString address = device.addressString;
            MetaEntry entry = cache.value(address);
            if (entry.at == 0 || now - entry.at > 2500) {
                QByteArray info;
                if (nearbyBleReadInfo(device.address, &info, nullptr)) {
                    const QJsonDocument doc = QJsonDocument::fromJson(info);
                    if (doc.isObject()) {
                        entry.object = doc.object();
                        entry.at = now;
                        cache.insert(address, entry);
                    }
                }
            }
            const QJsonObject meta = entry.object;
            const QString id = meta.value(QStringLiteral("deviceId")).toString();
            if (id.isEmpty() || id == deviceId)
                continue;
            const QString name = meta.value(QStringLiteral("name")).toString();
            QVariantMap map;
            map.insert(QStringLiteral("deviceId"), id);
            map.insert(QStringLiteral("name"), name.isEmpty() ? device.name : name);
            map.insert(QStringLiteral("address"), address);
            map.insert(QStringLiteral("rssi"), device.rssi);
            map.insert(QStringLiteral("state"), meta.value(QStringLiteral("state")).toString());
            map.insert(QStringLiteral("ssid"), meta.value(QStringLiteral("ssid")).toString());
            map.insert(QStringLiteral("token"), meta.value(QStringLiteral("token")).toString());
            map.insert(QStringLiteral("host"), meta.value(QStringLiteral("host")).toString());
            map.insert(QStringLiteral("port"), meta.value(QStringLiteral("port")).toInt());
            list.append(map);
        }
        postDevices(list);
        // 对端发送端在开始传输前会向本机 BLE 特征写入 "SEND"：无需用户点接收，
        // 直接切到接收模式（起热点+监听），实现「选目标即发送」。
        const QByteArray written = ble.lastWritten();
        if (!written.isEmpty() && written.contains("SEND")) {
            autoReceiveRequested = true;
            break;
        }
        for (int waited = 0; waited < 1500 && !m_presenceCancel.load(); waited += 100)
            Sleep(100);
    }
    if (bleOk)
        ble.stop();
    if (scanOk)
        scanner.stop();
    QMetaObject::invokeMethod(this, [this, autoReceiveRequested]() {
        m_presenceActive.store(false);
        if (m_bleActive) {
            m_bleActive = false;
            emit stateChanged();
        }
        if (autoReceiveRequested && m_settings && m_settings->nearbyEnabled() && !isLocked()
            && !m_active.load() && !m_hotspotInUse.load()
            && !(m_hotspotBusyChecker && m_hotspotBusyChecker())) {
            startReceive(QString());
        }
    }, Qt::QueuedConnection);
}

void NearbyTransferService::receiveWorker(QString dir, const QString &localName, bool autoAccept,
                                         int listenSeconds, bool bleEnabled, bool autoAcceptTrusted)
{
    Q_UNUSED(autoAccept);
    Q_UNUSED(autoAcceptTrusted);
    ApartmentScope apartment;
    const bool firewallReady = ensureInboundFirewallRule();
    m_hotspotInUse.store(true);
    bool bleRunning = false;
    NearbyBleAdvertiser ble;
    QTcpServer server;
    HotspotController::Backup original;
    bool originalCaptured = false;
    bool backupSaved = false;
    bool cleaned = false;

    auto cleanup = [&]() {
        if (cleaned)
            return;
        cleaned = true;
        if (bleRunning)
            ble.stop();
        server.close();
        if (originalCaptured && original.valid)
            HotspotController::restoreAccessPoint(original, nullptr);
        if (backupSaved) {
            std::lock_guard<std::mutex> lock(m_storeMutex);
            m_store.clearHotspotBackup();
        }
        const bool wasBle = bleRunning;
        bleRunning = false;
        QMetaObject::invokeMethod(this, [this, wasBle]() {
            if (wasBle)
                m_bleActive = false;
            emit stateChanged();
        }, Qt::QueuedConnection);
        m_hotspotInUse.store(false);
        m_active.store(false);
        QMetaObject::invokeMethod(this, [this]() {
            emit activeChanged();
            syncPresence();
        }, Qt::QueuedConnection);
    };
    struct ScopeGuard {
        std::function<void()> fn;
        ~ScopeGuard()
        {
            if (fn)
                fn();
        }
    } guard{[&]() { cleanup(); }};

    QString errorText;
    original = HotspotController::captureBackup(&errorText);
    if (!original.valid) {
        postState(QStringLiteral("error"), QStringLiteral("无法使用移动热点"),
                  errorText.isEmpty() ? QStringLiteral("当前设备不支持移动热点或没有可用的网络连接")
                                      : errorText);
        return;
    }
    originalCaptured = true;
    NearbyHotspotBackup backup;
    backup.active = true;
    backup.wasOn = original.wasOn;
    backup.ssid = original.ssid;
    backup.passphrase = original.passphrase;
    {
        std::lock_guard<std::mutex> lock(m_storeMutex);
        if (!m_store.saveHotspotBackup(backup)) {
            postState(QStringLiteral("error"), QStringLiteral("无法保存热点备份"),
                      QStringLiteral("无法写入 nearby-hotspot-backup.json"));
            return;
        }
    }
    backupSaved = true;

    const QString token = NearbyCrypto::generateToken(NearbyProtocol::kSsidTokenLength);
    const QString ssid = NearbyProtocol::makeSsid(token);
    const QString passphrase = NearbyProtocol::deriveHotspotPassphrase(token);
    if (token.isEmpty() || !HotspotController::configureAccessPoint(ssid, passphrase, &errorText)
        || !HotspotController::startTethering(&errorText)) {
        postState(QStringLiteral("error"), QStringLiteral("启动移动热点失败"),
                  errorText.isEmpty() ? QStringLiteral("配置热点失败") : errorText);
        return;
    }
    HotspotController::waitForState(true, 10000, nullptr);
    const QString hostIp = HotspotController::hotspotIpv4();
    if (!server.listen(QHostAddress::AnyIPv4, NearbyProtocol::kPort)) {
        postState(QStringLiteral("error"), QStringLiteral("端口 %1 被占用或无法监听").arg(NearbyProtocol::kPort),
                  server.errorString());
        return;
    }
    QDir().mkpath(dir);

    {
        const QString ip = hostIp;
        const QString ssidCopy = ssid;
        QMetaObject::invokeMethod(this, [this, ssidCopy, ip]() {
            m_hotspotSsid = ssidCopy;
            m_hostIp = ip;
            m_peerName.clear();
            emit stateChanged();
        }, Qt::QueuedConnection);
    }
    postState(QStringLiteral("listening"),
              firewallReady ? QStringLiteral("等待附近设备…")
                            : QStringLiteral("等待附近设备…（未放行 Windows 防火墙，对方可能连不上）"));

    const QString localDeviceId = m_store.deviceId();
    auto blePayload = [&](const QString &state) {
        QJsonObject payload;
        payload.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
        payload.insert(QStringLiteral("deviceId"), localDeviceId);
        payload.insert(QStringLiteral("name"), localName);
        payload.insert(QStringLiteral("token"), token);
        payload.insert(QStringLiteral("ssid"), ssid);
        payload.insert(QStringLiteral("pass"), passphrase);
        payload.insert(QStringLiteral("host"), hostIp);
        payload.insert(QStringLiteral("port"), int(NearbyProtocol::kPort));
        payload.insert(QStringLiteral("state"), state);
        return QJsonDocument(payload).toJson(QJsonDocument::Compact);
    };
    if (bleEnabled) {
        QString bleError;
        bleRunning = ble.start(blePayload(QStringLiteral("listening")), &bleError);
        const bool running = bleRunning;
        QMetaObject::invokeMethod(this, [this, running]() {
            m_bleActive = running;
            emit stateChanged();
        }, Qt::QueuedConnection);
    }

    QElapsedTimer idleTimer;
    idleTimer.start();
    QElapsedTimer totalTimer;
    totalTimer.start();
    const int idleLimit = listenSeconds > 0 ? listenSeconds * 1000 : NearbyProtocol::kListenIdleTimeoutMs;
    bool cleanDone = false;
    QString lastError;
    QString sessionPeerId;
    QString sessionPeerName;
    while (!m_cancel.load() && idleTimer.elapsed() < idleLimit
           && (listenSeconds <= 0 || totalTimer.elapsed() < listenSeconds * 1000)) {
        if (!server.waitForNewConnection(250))
            continue;
        QTcpSocket *socket = server.nextPendingConnection();
        if (!socket)
            continue;
        idleTimer.restart();
        if (bleRunning)
            ble.setPayload(blePayload(QStringLiteral("connected")));
        NearbyReceiverOptions options;
        options.directory = dir;
        options.autoAccept = autoAccept;
        NearbyCallbacks callbacks;
        callbacks.onPeer = [&](const QString &deviceId, const QString &name,
                               const QByteArray &identityPub, bool trusted,
                               const QString &sas) -> bool {
            sessionPeerId = deviceId;
            sessionPeerName = name;
            QMetaObject::invokeMethod(this, [this, deviceId, name]() {
                m_peerId = deviceId;
                m_peerName = name;
                emit stateChanged();
            }, Qt::QueuedConnection);
            // 无配对码/无确认：检测到设备即可发送，接收端直接放行并静默记住对端。
            bool ok = true;
            if (ok && !deviceId.isEmpty() && !identityPub.isEmpty()) {
                bool changed = false;
                {
                    std::lock_guard<std::mutex> lock(m_storeMutex);
                    changed = m_store.trustPeer(deviceId, name, identityPub);
                    m_store.touchPeer(deviceId);
                    if (changed)
                        m_store.save();
                }
                if (changed) {
                    QMetaObject::invokeMethod(this, [this]() { emit peersChanged(); },
                                              Qt::QueuedConnection);
                }
            }
            return ok;
        };
        callbacks.onOffer = [&](const NearbyOffer &offer) -> bool {
            QVariantList files;
            for (const NearbyFileEntry &entry : offer.files) {
                QVariantMap map;
                map.insert(QStringLiteral("id"), int(entry.id));
                map.insert(QStringLiteral("name"), entry.name);
                map.insert(QStringLiteral("size"), double(entry.size));
                map.insert(QStringLiteral("done"), 0.0);
                map.insert(QStringLiteral("status"), QStringLiteral("waiting"));
                files.append(map);
            }
            const QString peer = offer.peerName;
            QMetaObject::invokeMethod(this, [this, files, peer]() {
                m_transfers = files;
                m_peerName = peer;
                emit transfersChanged();
                emit stateChanged();
            }, Qt::QueuedConnection);
            // 无接受弹层：发送端选中目标后直接发送，接收端自动接收。
            return true;
        };
        callbacks.onProgress = [&](quint32 fileId, const QString &name, quint64 done,
                                   quint64 total, int, int) {
            postProgress(fileId, name, done, total);
        };
        callbacks.onState = [&](const QString &state) { postState(QStringLiteral("transferring"), state); };
        postState(QStringLiteral("transferring"), QStringLiteral("正在接收…"));
        QVector<NearbyFileResult> results;
        QString sessionError;
        const bool ok = NearbyTransport::receiveSession(m_store, socket, options, callbacks,
                                                        &results, &sessionError, &m_cancel);
        socket->disconnectFromHost();
        socket->close();
        if (ok) {
            cleanDone = true;
            postResults(results, false, QString(), sessionPeerId, sessionPeerName);
            break;
        }
        lastError = sessionError;
        postResults(QVector<NearbyFileResult>(), false, sessionError, sessionPeerId,
                    sessionPeerName);
        if (m_cancel.load())
            break;
        const bool stopNow = sessionError.contains(QStringLiteral("拒绝"))
                             || sessionError.contains(QStringLiteral("取消"))
                             || sessionError.contains(QStringLiteral("校验"))
                             || sessionError.contains(QStringLiteral("配对"))
                             || sessionError.contains(QStringLiteral("不匹配"))
                             || sessionError.contains(QStringLiteral("越界"))
                             || sessionError.contains(QStringLiteral("无效"))
                             || sessionError.contains(QStringLiteral("超过"));
        if (stopNow)
            break;
        postState(QStringLiteral("listening"), QStringLiteral("连接中断，等待发送端重连…"),
                  sessionError);
        idleTimer.restart();
    }
    cleanup();
    if (cleanDone)
        postState(QStringLiteral("done"), QStringLiteral("接收完成"));
    else if (m_cancel.load())
        postState(QStringLiteral("idle"), QStringLiteral("已停止接收"));
    else
        postState(QStringLiteral("error"), QStringLiteral("未完成接收"),
                  lastError.isEmpty() ? QStringLiteral("等待超时") : lastError);
}

void NearbyTransferService::sendWorker(QStringList files, bool bleEnabled, bool autoAcceptTrusted,
                                       const QString &targetDeviceId, const QString &targetAddress)
{
    Q_UNUSED(autoAcceptTrusted);
    const QString targetId = targetDeviceId.trimmed();
    QString targetAddr = targetAddress.trimmed();
    ApartmentScope apartment;
    const NearbyWifiSaved savedWifi = NearbyDiscovery::captureCurrentWifi();
    bool wifiSwitched = false;
    bool wifiRestored = true;
    QString sessionPeerId = targetId;
    QString sessionPeerName = m_sendTargetName;
    auto restoreWifi = [&]() {
        if (!wifiSwitched)
            return;
        wifiSwitched = false;
        QString err;
        wifiRestored = !savedWifi.valid
                       || NearbyDiscovery::reconnectSavedWifi(savedWifi, 6000, &err);
        const bool restored = wifiRestored;
        QMetaObject::invokeMethod(this, [this, restored]() {
            m_wifiRestored = restored;
            emit stateChanged();
        }, Qt::QueuedConnection);
    };
    struct ScopeGuard {
        std::function<void()> fn;
        ~ScopeGuard()
        {
            if (fn)
                fn();
        }
    } guard{[&]() {
        restoreWifi();
        m_active.store(false);
        QMetaObject::invokeMethod(this, [this]() {
            m_bleActive = false;
            emit stateChanged();
            emit activeChanged();
            syncPresence();
        }, Qt::QueuedConnection);
    }};

    NearbyBleScanner bleScanner;
    bool bleRunning = false;
    if (bleEnabled) {
        QString err;
        bleRunning = bleScanner.start(&err);
    }
    {
        const bool running = bleRunning;
        QMetaObject::invokeMethod(this, [this, running]() {
            m_bleActive = running;
            emit stateChanged();
        }, Qt::QueuedConnection);
    }
    postState(QStringLiteral("discovering"), QStringLiteral("正在扫描附近接收端…"));

    // 选目标直接发送：先向目标设备的 BLE 特征写入 "SEND"，对端 presence 会
    // 自动切到接收模式（起热点+监听），无需对端手动点「接收文件」。
    if (!targetId.isEmpty()) {
        if (targetAddr.isEmpty() && bleRunning) {
            QElapsedTimer findTimer;
            findTimer.start();
            while (!m_cancel.load() && targetAddr.isEmpty() && findTimer.elapsed() < 5000) {
                const QVector<NearbyBleDevice> bleDevs = bleScanner.devices();
                for (const NearbyBleDevice &device : bleDevs) {
                    QByteArray info;
                    if (!nearbyBleReadInfo(device.address, &info, nullptr))
                        continue;
                    const QJsonDocument doc = QJsonDocument::fromJson(info);
                    if (doc.isObject()
                        && doc.object().value(QStringLiteral("deviceId")).toString() == targetId) {
                        targetAddr = device.addressString;
                        break;
                    }
                }
                if (targetAddr.isEmpty())
                    Sleep(200);
            }
        }
        quint64 addrValue = 0;
        if (parseBleAddress(targetAddr, &addrValue)) {
            postState(QStringLiteral("discovering"), QStringLiteral("正在通知目标设备自动接收…"));
            for (int attempt = 0; attempt < 3; ++attempt) {
                if (nearbyBleWrite(addrValue, QByteArrayLiteral("SEND"), nullptr))
                    break;
                Sleep(400);
            }
        }
    }

    NearbyWifiNetwork chosen;
    bool found = false;
    QElapsedTimer scanTimer;
    scanTimer.start();
    const int scanLimitMs = targetId.isEmpty() ? 30000 : 45000;
    while (!m_cancel.load() && scanTimer.elapsed() < scanLimitMs) {
        const QVector<NearbyWifiNetwork> networks = NearbyDiscovery::scanTenderNetworks(1800);
        const QVector<NearbyBleDevice> bleDevs =
            bleRunning ? bleScanner.devices() : QVector<NearbyBleDevice>();
        QVector<QPair<NearbyBleDevice, QJsonObject>> bleInfo;
        if (bleRunning) {
            for (const NearbyBleDevice &device : bleDevs) {
                QByteArray info;
                if (!nearbyBleReadInfo(device.address, &info, nullptr))
                    continue;
                const QJsonDocument doc = QJsonDocument::fromJson(info);
                if (doc.isObject())
                    bleInfo.push_back({device, doc.object()});
            }
        }
        QVariantList deviceList;
        for (const NearbyWifiNetwork &network : networks) {
            const QString token = NearbyProtocol::tokenFromSsid(network.ssid);
            QString devId;
            QString devName;
            int rssi = -127;
            for (const auto &entry : bleInfo) {
                if (entry.second.value(QStringLiteral("token")).toString() == token) {
                    devId = entry.second.value(QStringLiteral("deviceId")).toString();
                    devName = entry.second.value(QStringLiteral("name")).toString();
                    rssi = entry.first.rssi;
                    break;
                }
            }
            QVariantMap map;
            map.insert(QStringLiteral("ssid"), network.ssid);
            map.insert(QStringLiteral("token"), token);
            map.insert(QStringLiteral("deviceId"), devId);
            map.insert(QStringLiteral("signal"), network.signal);
            map.insert(QStringLiteral("secure"), network.secure);
            map.insert(QStringLiteral("name"), devName);
            map.insert(QStringLiteral("rssi"), rssi);
            deviceList.append(map);
        }
        if (deviceList.isEmpty() && !bleInfo.isEmpty()) {
            for (const auto &entry : bleInfo) {
                QVariantMap map;
                map.insert(QStringLiteral("ssid"), QString());
                map.insert(QStringLiteral("token"), QString());
                map.insert(QStringLiteral("deviceId"),
                           entry.second.value(QStringLiteral("deviceId")).toString());
                map.insert(QStringLiteral("signal"), 0);
                map.insert(QStringLiteral("name"),
                           entry.second.value(QStringLiteral("name")).toString());
                map.insert(QStringLiteral("rssi"), entry.first.rssi);
                deviceList.append(map);
            }
        }
        postDevices(deviceList);
        if (!networks.isEmpty()) {
            const NearbyWifiNetwork *match = nullptr;
            for (const NearbyWifiNetwork &network : networks) {
                const QString token = NearbyProtocol::tokenFromSsid(network.ssid);
                if (targetId.isEmpty()) {
                    match = &network;
                    break;
                }
                if (network.ssid == targetId || token == targetId
                    || network.ssid.endsWith(targetId, Qt::CaseInsensitive)) {
                    match = &network;
                    break;
                }
                for (const auto &entry : bleInfo) {
                    if (entry.second.value(QStringLiteral("token")).toString() == token
                        && entry.second.value(QStringLiteral("deviceId")).toString() == targetId) {
                        match = &network;
                        break;
                    }
                }
                if (match)
                    break;
            }
            if (match) {
                chosen = *match;
                const QString chosenToken = NearbyProtocol::tokenFromSsid(chosen.ssid);
                for (const auto &entry : bleInfo) {
                    if (entry.second.value(QStringLiteral("token")).toString() == chosenToken) {
                        QString name = entry.second.value(QStringLiteral("name")).toString();
                        if (!name.isEmpty()) {
                            QMetaObject::invokeMethod(this, [this, name]() {
                                m_peerName = name;
                                emit stateChanged();
                            }, Qt::QueuedConnection);
                        }
                        break;
                    }
                }
                found = true;
                break;
            }
        }
        for (int waited = 0; waited < 200 && !m_cancel.load(); waited += 50)
            Sleep(50);
    }
    if (bleRunning) {
        bleScanner.stop();
        bleRunning = false;
    }

    if (!found) {
        if (m_cancel.load())
            postState(QStringLiteral("idle"), QStringLiteral("已停止"));
        else if (!targetId.isEmpty())
            postState(QStringLiteral("error"), QStringLiteral("目标设备未响应"),
                      QStringLiteral("请确认对方 Tender 正在运行并已启用附近传输"));
        else
            postState(QStringLiteral("error"), QStringLiteral("未发现附近设备"),
                      QStringLiteral("请先在「信任设备」列表中选中附近设备作为发送目标"));
        return;
    }

    const QString token = NearbyProtocol::tokenFromSsid(chosen.ssid);
    const QString passphrase = NearbyProtocol::deriveHotspotPassphrase(token);
    postState(QStringLiteral("joining"), QStringLiteral("正在加入 %1…").arg(chosen.ssid));
    const NearbyJoinResult join = NearbyDiscovery::joinWifi(chosen.ssid, passphrase, 15000);
    if (!join.ok) {
        postState(QStringLiteral("error"), QStringLiteral("加入热点失败"), join.error);
        return;
    }
    wifiSwitched = true;
    const QString host = join.gateway.isEmpty() ? QStringLiteral("192.168.137.1") : join.gateway;
    {
        const QString ip = host;
        QMetaObject::invokeMethod(this, [this, ip]() {
            m_hostIp = ip;
            emit stateChanged();
        }, Qt::QueuedConnection);
    }
    postState(QStringLiteral("connecting"), QStringLiteral("正在连接接收端…"));

    NearbySenderOptions options;
    options.host = host;
    options.port = NearbyProtocol::kPort;
    options.files = files;
    options.autoConfirm = false;
    NearbyCallbacks callbacks;
    callbacks.onPeer = [&](const QString &deviceId, const QString &name,
                           const QByteArray &identityPub, bool trusted,
                           const QString &sas) -> bool {
        if (!deviceId.isEmpty()) {
            sessionPeerId = deviceId;
            sessionPeerName = name;
        }
        QMetaObject::invokeMethod(this, [this, deviceId, name]() {
            if (!deviceId.isEmpty())
                m_peerId = deviceId;
            m_peerName = name;
            emit stateChanged();
        }, Qt::QueuedConnection);
        // 无配对码/无确认：直接放行，静默记住对端。
        bool ok = true;
        if (ok && !deviceId.isEmpty() && !identityPub.isEmpty()) {
            bool changed = false;
            {
                std::lock_guard<std::mutex> lock(m_storeMutex);
                changed = m_store.trustPeer(deviceId, name, identityPub);
                m_store.touchPeer(deviceId);
                if (changed)
                    m_store.save();
            }
            if (changed) {
                QMetaObject::invokeMethod(this, [this]() { emit peersChanged(); },
                                          Qt::QueuedConnection);
            }
        }
        return ok;
    };
    callbacks.onProgress = [&](quint32 fileId, const QString &name, quint64 done, quint64 total, int,
                               int) { postProgress(fileId, name, done, total); };
    callbacks.onState = [&](const QString &state) { postState(QStringLiteral("sending"), state); };
    postState(QStringLiteral("sending"), QStringLiteral("正在发送…"));
    QVector<NearbyFileResult> results;
    QString sendError;
    const bool ok = NearbyTransport::sendFiles(m_store, options, callbacks, &results, &sendError,
                                               &m_cancel);
    restoreWifi();
    if (ok) {
        postResults(results, true, QString(), sessionPeerId, sessionPeerName);
        postState(QStringLiteral("done"), QStringLiteral("发送完成"));
    } else {
        postResults(results, true, sendError, sessionPeerId, sessionPeerName);
        if (m_cancel.load())
            postState(QStringLiteral("idle"), QStringLiteral("已停止"));
        else
            postState(QStringLiteral("error"), QStringLiteral("发送失败"), sendError);
    }
}

// ---------------------------------------------------------------- Headless CLI

NearbyTransferService::CliResult NearbyTransferService::runHostCli(const QString &directory,
                                                                   int seconds, bool autoAccept,
                                                                   const QString &outFile)
{
    CliResult result;
    ApartmentScope apartment;
    Settings settings;
    NearbyStore store;
    QString warning;
    store.load(&warning);
    QJsonObject root;
    root.insert(QStringLiteral("deviceId"), store.deviceId());
    {
        const QString configured = settings.nearbyDeviceName().trimmed();
        root.insert(QStringLiteral("name"), configured.isEmpty() ? store.name() : configured);
    }
    root.insert(QStringLiteral("sas"), QString());
    QJsonArray errors;
    if (!warning.isEmpty())
        errors.append(warning);
    const QString effectiveDir = directory.isEmpty()
                                     ? QDir(QStandardPaths::writableLocation(
                                                QStandardPaths::DownloadLocation))
                                               .filePath(QStringLiteral("TenderNearby"))
                                     : directory;
    QDir().mkpath(effectiveDir);
    root.insert(QStringLiteral("dir"), effectiveDir);

    QString recoverError;
    recoverHotspotBackup(store, &recoverError);

    QElapsedTimer totalTimer;
    totalTimer.start();
    HotspotController::Backup original = HotspotController::captureBackup();
    QString errorText;
    if (!original.valid) {
        errors.append(QStringLiteral("移动热点不可用"));
        root.insert(QStringLiteral("state"), QStringLiteral("error"));
        root.insert(QStringLiteral("ok"), false);
        root.insert(QStringLiteral("errors"), errors);
        root.insert(QStringLiteral("timings"), QJsonObject{{QStringLiteral("totalMs"), double(totalTimer.elapsed())}});
        writeJsonFile(outFile, root);
        result.error = QStringLiteral("移动热点不可用");
        result.json = root;
        return result;
    }
    NearbyHotspotBackup backup;
    backup.active = true;
    backup.wasOn = original.wasOn;
    backup.ssid = original.ssid;
    backup.passphrase = original.passphrase;
    store.saveHotspotBackup(backup);

    const QString token = NearbyCrypto::generateToken(NearbyProtocol::kSsidTokenLength);
    const QString ssid = NearbyProtocol::makeSsid(token);
    const QString passphrase = NearbyProtocol::deriveHotspotPassphrase(token);
    root.insert(QStringLiteral("ssid"), ssid);
    root.insert(QStringLiteral("pass"), passphrase);

    QTcpServer server;
    bool bleRunning = false;
    NearbyBleAdvertiser ble;
    bool ok = false;
    bool cleaned = false;
    QString lastError;
    auto cleanup = [&]() {
        if (cleaned)
            return;
        cleaned = true;
        if (bleRunning)
            ble.stop();
        bleRunning = false;
        server.close();
        HotspotController::restoreAccessPoint(original, nullptr);
        store.clearHotspotBackup();
    };
    struct ScopeGuard {
        std::function<void()> fn;
        ~ScopeGuard()
        {
            if (fn)
                fn();
        }
    } guard{[&]() { cleanup(); }};

    if (token.isEmpty() || !HotspotController::configureAccessPoint(ssid, passphrase, &errorText)
        || !HotspotController::startTethering(&errorText)) {
        errors.append(errorText.isEmpty() ? QStringLiteral("启动热点失败") : errorText);
        root.insert(QStringLiteral("state"), QStringLiteral("error"));
        root.insert(QStringLiteral("ok"), false);
        root.insert(QStringLiteral("errors"), errors);
        root.insert(QStringLiteral("timings"), QJsonObject{{QStringLiteral("totalMs"), double(totalTimer.elapsed())}});
        writeJsonFile(outFile, root);
        result.error = errors.last().toString();
        result.json = root;
        return result;
    }
    HotspotController::waitForState(true, 10000, nullptr);
    const QString hostIp = HotspotController::hotspotIpv4();
    root.insert(QStringLiteral("hostIp"), hostIp);
    root.insert(QStringLiteral("port"), int(NearbyProtocol::kPort));
    if (!server.listen(QHostAddress::AnyIPv4, NearbyProtocol::kPort)) {
        errors.append(QStringLiteral("端口 %1 被占用或无法监听").arg(NearbyProtocol::kPort));
        root.insert(QStringLiteral("state"), QStringLiteral("error"));
        root.insert(QStringLiteral("ok"), false);
        root.insert(QStringLiteral("errors"), errors);
        root.insert(QStringLiteral("timings"), QJsonObject{{QStringLiteral("totalMs"), double(totalTimer.elapsed())}});
        writeJsonFile(outFile, root);
        result.error = errors.last().toString();
        result.json = root;
        return result;
    }
    root.insert(QStringLiteral("state"), QStringLiteral("listening"));

    if (settings.nearbyBleRendezvous()) {
        QJsonObject payload;
        payload.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
        payload.insert(QStringLiteral("deviceId"), store.deviceId());
        payload.insert(QStringLiteral("name"), store.name());
        payload.insert(QStringLiteral("token"), token);
        payload.insert(QStringLiteral("ssid"), ssid);
        payload.insert(QStringLiteral("pass"), passphrase);
        payload.insert(QStringLiteral("host"), hostIp);
        payload.insert(QStringLiteral("port"), int(NearbyProtocol::kPort));
        payload.insert(QStringLiteral("state"), QStringLiteral("listening"));
        QString bleError;
        bleRunning = ble.start(QJsonDocument(payload).toJson(QJsonDocument::Compact), &bleError);
    }
    root.insert(QStringLiteral("ble"), bleRunning);
    writeJsonFile(outFile, root);

    QJsonArray received;
    const int idleLimitMs = seconds > 0 ? seconds * 1000 : NearbyProtocol::kListenIdleTimeoutMs;
    QElapsedTimer idleTimer;
    idleTimer.start();
    QElapsedTimer totalTimer2;
    totalTimer2.start();
    bool cleanDone = false;
    QJsonObject timings;
    while (!cleanDone && idleTimer.elapsed() < idleLimitMs) {
        if (!server.waitForNewConnection(250))
            continue;
        QTcpSocket *socket = server.nextPendingConnection();
        if (!socket)
            continue;
        idleTimer.restart();
        NearbyReceiverOptions options;
        options.directory = effectiveDir;
        options.autoAccept = true;
        NearbyCallbacks callbacks;
        callbacks.onPeer = [&](const QString &deviceId, const QString &name,
                               const QByteArray &identityPub, bool, const QString &sas) {
            root.insert(QStringLiteral("sas"), sas);
            root.insert(QStringLiteral("peer"), name);
            root.insert(QStringLiteral("peerDeviceId"), deviceId);
            if (!deviceId.isEmpty() && !identityPub.isEmpty()) {
                store.trustPeer(deviceId, name, identityPub);
                store.touchPeer(deviceId);
                store.save();
            }
            writeJsonFile(outFile, root);
            return true;
        };
        callbacks.onOffer = [&](const NearbyOffer &offer) {
            QJsonArray filesArray;
            for (const NearbyFileEntry &entry : offer.files) {
                QJsonObject file;
                file.insert(QStringLiteral("id"), int(entry.id));
                file.insert(QStringLiteral("name"), entry.name);
                file.insert(QStringLiteral("size"), double(entry.size));
                filesArray.append(file);
            }
            root.insert(QStringLiteral("files"), filesArray);
            root.insert(QStringLiteral("state"), QStringLiteral("transferring"));
            writeJsonFile(outFile, root);
            return true;
        };
        QVector<NearbyFileResult> results;
        QString sessionError;
        QElapsedTimer sessionTimer;
        sessionTimer.start();
        const bool sessionOk = NearbyTransport::receiveSession(store, socket, options, callbacks,
                                                               &results, &sessionError, nullptr);
        socket->disconnectFromHost();
        socket->close();
        if (sessionOk) {
            for (const NearbyFileResult &r : results) {
                QJsonObject o = resultToJson(r);
                o.remove(QStringLiteral("id"));
                received.append(o);
            }
            timings.insert(QStringLiteral("sessionMs"), double(sessionTimer.elapsed()));
            cleanDone = true;
            ok = true;
            break;
        }
        lastError = sessionError;
        errors.append(sessionError);
        const bool stopNow = sessionError.contains(QStringLiteral("拒绝"))
                             || sessionError.contains(QStringLiteral("取消"))
                             || sessionError.contains(QStringLiteral("校验"))
                             || sessionError.contains(QStringLiteral("配对"))
                             || sessionError.contains(QStringLiteral("不匹配"))
                             || sessionError.contains(QStringLiteral("越界"))
                             || sessionError.contains(QStringLiteral("无效"))
                             || sessionError.contains(QStringLiteral("超过"));
        if (stopNow)
            break;
        // Network failure: keep listening for sender reconnect (resume).
        root.insert(QStringLiteral("state"), QStringLiteral("listening"));
        writeJsonFile(outFile, root);
    }
    cleanup();
    timings.insert(QStringLiteral("totalMs"), double(totalTimer.elapsed()));
    root.insert(QStringLiteral("received"), received);
    root.insert(QStringLiteral("errors"), errors);
    root.insert(QStringLiteral("ok"), ok);
    root.insert(QStringLiteral("state"),
                ok ? QStringLiteral("done") : QStringLiteral("timeout"));
    root.insert(QStringLiteral("timings"), timings);
    if (!ok && result.error.isEmpty())
        result.error = lastError.isEmpty() ? QStringLiteral("等待超时") : lastError;
    writeJsonFile(outFile, root);
    result.ok = ok;
    result.json = root;
    Q_UNUSED(autoAccept);
    return result;
}

NearbyTransferService::CliResult NearbyTransferService::runSendCli(const QStringList &files,
                                                                   const QString &device,
                                                                   int seconds, bool autoConfirm,
                                                                   const QString &outFile,
                                                                   quint64 failAfterBytes)
{
    CliResult result;
    ApartmentScope apartment;
    Q_UNUSED(autoConfirm);
    Settings settings;
    NearbyStore store;
    QString warning;
    store.load(&warning);
    QJsonObject root;
    root.insert(QStringLiteral("deviceId"), store.deviceId());
    {
        const QString configured = settings.nearbyDeviceName().trimmed();
        root.insert(QStringLiteral("name"), configured.isEmpty() ? store.name() : configured);
    }
    QJsonArray errors;
    if (!warning.isEmpty())
        errors.append(warning);
    QElapsedTimer totalTimer;
    totalTimer.start();
    QJsonObject timings;

    if (files.isEmpty()) {
        errors.append(QStringLiteral("没有要发送的文件"));
        root.insert(QStringLiteral("ok"), false);
        root.insert(QStringLiteral("state"), QStringLiteral("error"));
        root.insert(QStringLiteral("errors"), errors);
        writeJsonFile(outFile, root);
        result.error = QStringLiteral("没有要发送的文件");
        result.json = root;
        return result;
    }

    const NearbyWifiSaved savedWifi = NearbyDiscovery::captureCurrentWifi();
    bool wifiSwitched = false;
    bool wifiRestored = true;
    auto restoreWifi = [&]() {
        if (!wifiSwitched)
            return;
        wifiSwitched = false;
        QString err;
        wifiRestored = !savedWifi.valid
                       || NearbyDiscovery::reconnectSavedWifi(savedWifi, 6000, &err);
        root.insert(QStringLiteral("wifiRestored"), wifiRestored);
        if (!wifiRestored)
            errors.append(err);
    };
    struct ScopeGuard {
        std::function<void()> fn;
        ~ScopeGuard()
        {
            if (fn)
                fn();
        }
    } guard{[&]() { restoreWifi(); }};

    root.insert(QStringLiteral("state"), QStringLiteral("discovering"));
    QElapsedTimer scanTimer;
    scanTimer.start();
    const int scanLimitMs = seconds > 0 ? seconds * 1000 : 30000;
    NearbyWifiNetwork chosen;
    bool found = false;
    const QString want = device.trimmed();
    const bool wantAuto = want.isEmpty() || want.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0;
    // --nearby-device 传设备 ID 时：先 BLE 找到目标设备、写 "SEND" 唤醒其自动进入接收，
    // 再用它 BLE 信息里的 token 匹配热点（与 GUI 发送端同一套一条龙逻辑）。
    // 注意：CLI 主线程被 main.cpp 初始化为 STA（CoInitializeEx 单线程套间），WinRT
    // GATT 的阻塞 .get() 在 STA 上会死等；BLE 流程必须放独立 MTA 线程执行。
    QString wantToken;
    if (!wantAuto && want.size() == 12 && !want.startsWith(QStringLiteral("Tender-"))) {
        std::thread bleThread([&wantToken, want]() {
            ApartmentScope apartment;
            NearbyBleScanner bleScanner;
            if (!bleScanner.start(nullptr)) {
                qWarning("nearby-send: BLE scanner start failed");
                return;
            }
            QElapsedTimer bleTimer;
            bleTimer.start();
            QString matchedAddr;
            while (bleTimer.elapsed() < 20000 && matchedAddr.isEmpty()) {
                const QVector<NearbyBleDevice> devs = bleScanner.devices();
                for (const NearbyBleDevice &d : devs) {
                    QByteArray info;
                    if (!nearbyBleReadInfo(d.address, &info, nullptr))
                        continue;
                    const QJsonDocument doc = QJsonDocument::fromJson(info);
                    if (!doc.isObject())
                        continue;
                    if (doc.object().value(QStringLiteral("deviceId")).toString() == want) {
                        matchedAddr = d.addressString;
                        break;
                    }
                }
                if (matchedAddr.isEmpty())
                    Sleep(200);
            }
            if (matchedAddr.isEmpty()) {
                qWarning("nearby-send: BLE device not found for id=%s", qPrintable(want));
                bleScanner.stop();
                return;
            }
            quint64 addrValue = 0;
            if (parseBleAddress(matchedAddr, &addrValue)) {
                for (int attempt = 0; attempt < 3; ++attempt) {
                    const bool written =
                        nearbyBleWrite(addrValue, QByteArrayLiteral("SEND"), nullptr);
                    qWarning("nearby-send: write SEND attempt=%d ok=%d", attempt, int(written));
                    if (written)
                        break;
                    Sleep(400);
                }
            }
            // 对端收到 SEND 后会起热点并用 listening 载荷（含 token）重新广播。
            QElapsedTimer listenTimer;
            listenTimer.start();
            while (listenTimer.elapsed() < 25000 && wantToken.isEmpty()) {
                const QVector<NearbyBleDevice> devs = bleScanner.devices();
                for (const NearbyBleDevice &d : devs) {
                    QByteArray info;
                    if (!nearbyBleReadInfo(d.address, &info, nullptr))
                        continue;
                    const QJsonDocument doc = QJsonDocument::fromJson(info);
                    if (!doc.isObject())
                        continue;
                    const QJsonObject obj = doc.object();
                    if (obj.value(QStringLiteral("deviceId")).toString() == want) {
                        const QString token = obj.value(QStringLiteral("token")).toString();
                        if (!token.isEmpty()) {
                            wantToken = token;
                            break;
                        }
                    }
                }
                if (wantToken.isEmpty())
                    Sleep(250);
            }
            bleScanner.stop();
        });
        bleThread.join();
    }
    while (scanTimer.elapsed() < scanLimitMs) {
        const QVector<NearbyWifiNetwork> networks = NearbyDiscovery::scanTenderNetworks(1800);
        for (const NearbyWifiNetwork &network : networks) {
            const QString token = NearbyProtocol::tokenFromSsid(network.ssid);
            if (wantAuto || network.ssid == want || token == want
                || (!wantToken.isEmpty() && token == wantToken)
                || network.ssid.endsWith(want, Qt::CaseInsensitive)) {
                chosen = network;
                found = true;
                break;
            }
        }
        if (found)
            break;
        for (int waited = 0; waited < 200; waited += 50)
            Sleep(50);
    }
    if (!found) {
        errors.append(QStringLiteral("未发现附近接收端"));
        root.insert(QStringLiteral("ok"), false);
        root.insert(QStringLiteral("state"), QStringLiteral("error"));
        root.insert(QStringLiteral("errors"), errors);
        timings.insert(QStringLiteral("totalMs"), double(totalTimer.elapsed()));
        root.insert(QStringLiteral("timings"), timings);
        writeJsonFile(outFile, root);
        result.error = QStringLiteral("未发现附近接收端");
        result.json = root;
        return result;
    }
    const QString token = NearbyProtocol::tokenFromSsid(chosen.ssid);
    const QString passphrase = NearbyProtocol::deriveHotspotPassphrase(token);
    root.insert(QStringLiteral("ssid"), chosen.ssid);
    root.insert(QStringLiteral("token"), token);
    root.insert(QStringLiteral("state"), QStringLiteral("joining"));
    root.insert(QStringLiteral("peer"), chosen.ssid);

    QElapsedTimer joinTimer;
    joinTimer.start();
    const NearbyJoinResult join = NearbyDiscovery::joinWifi(chosen.ssid, passphrase, 15000);
    timings.insert(QStringLiteral("joinMs"), double(joinTimer.elapsed()));
    if (!join.ok) {
        errors.append(join.error);
        root.insert(QStringLiteral("ok"), false);
        root.insert(QStringLiteral("state"), QStringLiteral("error"));
        root.insert(QStringLiteral("errors"), errors);
        timings.insert(QStringLiteral("totalMs"), double(totalTimer.elapsed()));
        root.insert(QStringLiteral("timings"), timings);
        writeJsonFile(outFile, root);
        result.error = join.error;
        result.json = root;
        return result;
    }
    wifiSwitched = true;
    root.insert(QStringLiteral("ipv4"), join.ipv4);
    const QString host = join.gateway.isEmpty() ? QStringLiteral("192.168.137.1") : join.gateway;
    root.insert(QStringLiteral("host"), host);
    root.insert(QStringLiteral("state"), QStringLiteral("sending"));
    writeJsonFile(outFile, root);

    NearbySenderOptions options;
    options.host = host;
    options.port = NearbyProtocol::kPort;
    options.files = files;
    options.autoConfirm = true; // CLI is non-interactive; --nearby-auto-confirm is implicit
    options.failAfterBytes = failAfterBytes;
    NearbyCallbacks callbacks;
    callbacks.onPeer = [&](const QString &deviceId, const QString &name,
                           const QByteArray &identityPub, bool, const QString &sas) {
        root.insert(QStringLiteral("sas"), sas);
        root.insert(QStringLiteral("peer"), name);
        root.insert(QStringLiteral("peerDeviceId"), deviceId);
        if (!deviceId.isEmpty() && !identityPub.isEmpty()) {
            store.trustPeer(deviceId, name, identityPub);
            store.touchPeer(deviceId);
            store.save();
        }
        writeJsonFile(outFile, root);
        return true;
    };
    callbacks.onState = [&](const QString &state) { root.insert(QStringLiteral("status"), state); };
    QVector<NearbyFileResult> results;
    QString sendError;
    QElapsedTimer sendTimer;
    sendTimer.start();
    const bool ok = NearbyTransport::sendFiles(store, options, callbacks, &results, &sendError,
                                               nullptr);
    timings.insert(QStringLiteral("sendMs"), double(sendTimer.elapsed()));
    restoreWifi();
    QJsonArray sent;
    for (const NearbyFileResult &r : results) {
        QJsonObject o = resultToJson(r);
        o.remove(QStringLiteral("id"));
        sent.append(o);
    }
    root.insert(QStringLiteral("sent"), sent);
    if (!ok && !sendError.isEmpty())
        errors.append(sendError);
    root.insert(QStringLiteral("errors"), errors);
    root.insert(QStringLiteral("ok"), ok);
    root.insert(QStringLiteral("state"), ok ? QStringLiteral("done") : QStringLiteral("error"));
    timings.insert(QStringLiteral("totalMs"), double(totalTimer.elapsed()));
    root.insert(QStringLiteral("timings"), timings);
    writeJsonFile(outFile, root);
    result.ok = ok;
    result.error = ok ? QString() : sendError;
    result.json = root;
    return result;
}

QJsonObject NearbyTransferService::probeJson(Settings &settings)
{
    NearbyStore store;
    QString warning;
    const bool loaded = store.load(&warning);
    QJsonObject root;
    root.insert(QStringLiteral("ok"), loaded);
    root.insert(QStringLiteral("warning"), warning);
    root.insert(QStringLiteral("deviceId"), store.deviceId());
    const QString configured = settings.nearbyDeviceName().trimmed();
    root.insert(QStringLiteral("name"), configured.isEmpty() ? store.name() : configured);
    root.insert(QStringLiteral("enabled"), settings.nearbyEnabled());
    root.insert(QStringLiteral("bleRendezvous"), settings.nearbyBleRendezvous());
    root.insert(QStringLiteral("autoAcceptTrusted"), settings.nearbyAutoAcceptTrusted());
    root.insert(QStringLiteral("lastDir"), settings.nearbyLastDir());
    root.insert(QStringLiteral("storePath"), store.storePath());
    root.insert(QStringLiteral("backupPath"), store.backupPath());
    root.insert(QStringLiteral("hotspotBackupActive"), store.hasActiveHotspotBackup());
    root.insert(QStringLiteral("bleServiceUuid"), QString::fromLatin1(NearbyProtocol::kBleServiceUuid));
    root.insert(QStringLiteral("port"), int(NearbyProtocol::kPort));
    QJsonArray peers;
    for (const NearbyPeer &peer : store.trustedPeers()) {
        QJsonObject o;
        o.insert(QStringLiteral("deviceId"), peer.deviceId);
        o.insert(QStringLiteral("name"), peer.name);
        o.insert(QStringLiteral("publicKey"), peer.publicKey);
        o.insert(QStringLiteral("lastSeen"), peer.lastSeen);
        peers.append(o);
    }
    root.insert(QStringLiteral("trustedPeers"), peers);
    const HotspotController::State hotspot = HotspotController::queryState();
    root.insert(QStringLiteral("hotspotAvailable"), hotspot.available);
    root.insert(QStringLiteral("hotspotEnabled"), hotspot.enabled);
    root.insert(QStringLiteral("hotspotMessage"), hotspot.message);
    return root;
}

int NearbyTransferService::runLoopbackCli(const QString &outFile, int sizeMb, bool interrupt)
{
    const QString base = QDir(Settings::configDir())
                             .filePath(QStringLiteral("nearby-loopback-%1")
                                           .arg(QCoreApplication::applicationPid()));
    const quint64 size = quint64(std::max(1, sizeMb)) * 1024ULL * 1024ULL + 1234ULL;
    const NearbyLoopbackResult loop = NearbyTransport::runLoopbackTest(base, size, interrupt);
    QJsonObject o;
    o.insert(QStringLiteral("ok"), loop.ok);
    o.insert(QStringLiteral("error"), loop.error);
    o.insert(QStringLiteral("fileSize"), double(loop.fileSize));
    o.insert(QStringLiteral("sha256"), loop.sha256);
    o.insert(QStringLiteral("bytesOnWire"), double(loop.bytesOnWire));
    o.insert(QStringLiteral("resumedFrom"), double(loop.resumedFrom));
    o.insert(QStringLiteral("elapsedMs"), double(loop.elapsedMs));
    const double mb = double(loop.fileSize) / (1024.0 * 1024.0);
    const double seconds = std::max(0.001, double(loop.elapsedMs) / 1000.0);
    o.insert(QStringLiteral("throughputMBps"), mb / seconds);
    o.insert(QStringLiteral("destPath"), loop.destPath);
    writeJsonFile(outFile, o);
    QDir(base).removeRecursively();
    return loop.ok ? 0 : 1;
}
