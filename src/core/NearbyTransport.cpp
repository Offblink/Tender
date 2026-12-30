#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "core/NearbyCrypto.h"
#include "core/NearbyProtocol.h"
#include "core/NearbySecureChannel.h"
#include "core/NearbyStore.h"
#include "core/NearbyTransport.h"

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
#include <QNetworkProxy>
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <thread>

using namespace NearbyChannel;

namespace {


bool sendRanges(SocketIo &io, FrameCodec &codec, QFile &file, quint32 fileId,
                const QVector<NearbyProtocol::ChunkRange> &ranges, quint64 *bytesOnWire,
                quint64 *hashedUpTo, NearbyCrypto::Sha256 &hasher, QString *error)
{
    for (const NearbyProtocol::ChunkRange &range : ranges) {
        if (!file.seek(qint64(range.offset))) {
            if (error)
                *error = QStringLiteral("文件定位失败");
            return false;
        }
        const QByteArray chunk = file.read(qint32(range.length));
        if (chunk.size() != int(range.length)) {
            if (error)
                *error = QStringLiteral("读取源文件失败");
            return false;
        }
        if (hashedUpTo && range.offset == *hashedUpTo) {
            hasher.update(chunk);
            *hashedUpTo += quint64(chunk.size());
        }
        const QByteArray inner = NearbyProtocol::encodeDataInner(fileId, range.offset, chunk);
        if (inner.isEmpty()) {
            if (error)
                *error = QStringLiteral("构造数据帧失败");
            return false;
        }
        bool ok = false;
        QString cryptError;
        const QByteArray wire = codec.encryptFrame(inner, &ok, &cryptError);
        if (!ok) {
            if (error)
                *error = cryptError;
            return false;
        }
        if (!io.writeAll(wire, 30000)) {
            if (error)
                *error = QStringLiteral("发送数据失败");
            return false;
        }
        if (bytesOnWire)
            *bytesOnWire += quint64(chunk.size());
    }
    return true;
}


QJsonObject cancelObject(const QString &reason)
{
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("cancel"));
    object.insert(QStringLiteral("reason"), reason);
    return object;
}

QJsonObject completeObject(quint32 fileId, bool ok, const QString &error = QString())
{
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("complete"));
    object.insert(QStringLiteral("fileId"), int(fileId));
    object.insert(QStringLiteral("ok"), ok);
    if (!error.isEmpty())
        object.insert(QStringLiteral("error"), error);
    return object;
}

struct SenderOutcome {
    bool ok = false;
    bool fatal = false;
    bool cancelled = false;
    QString error;
    QVector<NearbyFileResult> results;
};

SenderOutcome senderAttempt(NearbyStore &store, const NearbySenderOptions &options,
                            const QVector<NearbyFileEntry> &entries,
                            const QVector<QString> &paths, const NearbyCallbacks &callbacks,
                            quint64 failAfterBytes, std::atomic<bool> *cancel)
{
    SenderOutcome out;
    QTcpSocket socket;
    // 局域网直连（热点 192.168.137.1），不能被 Windows 系统代理接管。
    socket.setProxy(QNetworkProxy::NoProxy);
    socket.connectToHost(options.host, options.port);
    if (!socket.waitForConnected(options.connectTimeoutMs)) {
        out.error = QStringLiteral("连接接收端失败：%1").arg(socket.errorString());
        return out; // retryable
    }
    socket.setSocketOption(QAbstractSocket::LowDelayOption, 1);
    SocketIo io(&socket, cancel);

    auto fail = [&](const QString &error, bool fatal, bool cancelled = false) {
        out.error = error;
        out.fatal = fatal;
        out.cancelled = cancelled;
        socket.disconnectFromHost();
        return out;
    };

    HandshakeResult hs = performHandshake(io, store, true);
    if (!hs.ok)
        return fail(hs.error, !hs.retryable);
    FrameCodec codec{hs.keyC2S, hs.keyS2C, true};

    bool peerOk = true;
    if (callbacks.onPeer)
        peerOk = callbacks.onPeer(hs.peerDeviceId, hs.peerName, hs.peerIdentityPub, hs.peerTrusted, hs.sas);
    if (!peerOk)
        return fail(QStringLiteral("已拒绝配对码"), true);

    QJsonObject confirm;
    confirm.insert(QStringLiteral("type"), QStringLiteral("confirm"));
    confirm.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
    confirm.insert(QStringLiteral("sasOk"), true);
    if (!sendJson(io, codec, confirm, 15000))
        return fail(QStringLiteral("发送确认失败"), false);

    QJsonObject peerConfirm;
    QString error;
    RecvStatus st = recvControl(io, codec, &peerConfirm, NearbyProtocol::kSasTimeoutMs, &error);
    if (st != RecvStatus::Ok)
        return fail(error.isEmpty() ? statusText(st) : error, false, st == RecvStatus::Cancelled);
    if (peerConfirm.value(QStringLiteral("type")).toString() != QStringLiteral("confirm")
        || !peerConfirm.value(QStringLiteral("sasOk")).toBool()) {
        return fail(QStringLiteral("对方未确认配对码"), true);
    }

    // offer
    QJsonArray filesArray;
    quint64 totalBytes = 0;
    for (const NearbyFileEntry &entry : entries) {
        QJsonObject file;
        file.insert(QStringLiteral("id"), int(entry.id));
        file.insert(QStringLiteral("name"), entry.name);
        file.insert(QStringLiteral("size"), double(entry.size));
        file.insert(QStringLiteral("mtimeMs"), double(entry.mtimeMs));
        filesArray.append(file);
        totalBytes += entry.size;
    }
    QJsonObject offer;
    offer.insert(QStringLiteral("type"), QStringLiteral("offer"));
    offer.insert(QStringLiteral("sessionId"),
                 NearbyCrypto::base32Encode(NearbyCrypto::randomBytes(8)));
    offer.insert(QStringLiteral("files"), filesArray);
    offer.insert(QStringLiteral("totalBytes"), double(totalBytes));
    if (!sendJson(io, codec, offer, 30000))
        return fail(QStringLiteral("发送文件清单失败"), false);

    QSet<quint32> acceptedIds;
    bool allAccepted = false;
    {
        QElapsedTimer timer;
        timer.start();
        while (true) {
            QJsonObject reply;
            const qint64 remaining = NearbyProtocol::kOfferTimeoutMs - timer.elapsed();
            if (remaining <= 0)
                return fail(QStringLiteral("等待对方接受超时"), false);
            st = recvControl(io, codec, &reply, remaining, &error);
            if (st != RecvStatus::Ok)
                return fail(error.isEmpty() ? statusText(st) : error, false,
                            st == RecvStatus::Cancelled);
            const QString type = reply.value(QStringLiteral("type")).toString();
            if (type == QStringLiteral("accept")) {
                for (const QJsonValue &v : reply.value(QStringLiteral("files")).toArray())
                    acceptedIds.insert(quint32(v.toInt()));
                allAccepted = true;
                break;
            }
            if (type == QStringLiteral("reject")) {
                const QString reason = reply.value(QStringLiteral("reason")).toString();
                return fail(QStringLiteral("对方拒绝接收（%1）").arg(reason), true);
            }
            if (type == QStringLiteral("cancel"))
                return fail(QStringLiteral("对方取消传输"), true, true);
            if (type == QStringLiteral("error"))
                return fail(reply.value(QStringLiteral("message")).toString(), true);
        }
    }
    if (!allAccepted)
        return fail(QStringLiteral("没有文件被接受"), true);

    QVector<int> indices;
    for (int i = 0; i < entries.size(); ++i) {
        if (acceptedIds.contains(entries[i].id))
            indices.push_back(i);
    }
    if (indices.isEmpty())
        return fail(QStringLiteral("对方未选择任何文件"), true);

    quint64 failRemaining = failAfterBytes;
    for (int order = 0; order < indices.size(); ++order) {
        const int idx = indices[order];
        const NearbyFileEntry &entry = entries[idx];
        const QString &path = paths[idx];

        QJsonObject resumeMsg;
        st = recvControl(io, codec, &resumeMsg, NearbyProtocol::kOfferTimeoutMs, &error);
        if (st != RecvStatus::Ok)
            return fail(error.isEmpty() ? statusText(st) : error, false,
                        st == RecvStatus::Cancelled);
        const QString resumeType = resumeMsg.value(QStringLiteral("type")).toString();
        if (resumeType == QStringLiteral("cancel"))
            return fail(QStringLiteral("对方取消传输"), true, true);
        if (resumeType == QStringLiteral("error"))
            return fail(resumeMsg.value(QStringLiteral("message")).toString(), true);
        if (resumeType != QStringLiteral("resume")
            || quint32(resumeMsg.value(QStringLiteral("fileId")).toInt()) != entry.id) {
            return fail(QStringLiteral("未收到续传协商"), true);
        }
        const quint64 startOffset = quint64(resumeMsg.value(QStringLiteral("offset")).toDouble());
        if (startOffset > entry.size)
            return fail(QStringLiteral("续传偏移越界"), true);

        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return fail(QStringLiteral("无法打开文件：%1").arg(entry.name), true);

        NearbyCrypto::Sha256 hasher;
        quint64 hashedUpTo = 0;
        if (startOffset > 0) {
            QByteArray buffer(1024 * 1024, Qt::Uninitialized);
            quint64 remaining = startOffset;
            while (remaining > 0) {
                const int want = int(std::min<quint64>(remaining, quint64(buffer.size())));
                const qint64 n = file.read(buffer.data(), want);
                if (n <= 0)
                    return fail(QStringLiteral("读取源文件失败"), true);
                hasher.update(buffer.left(int(n)));
                remaining -= quint64(n);
            }
            hashedUpTo = startOffset;
        }

        NearbyProtocol::ChunkWindow window(
            entry.size, startOffset, NearbyProtocol::kMaxChunkBytes,
            failAfterBytes > 0 ? 1 : NearbyProtocol::kSendWindow,
            NearbyProtocol::kMaxRetransmits, NearbyProtocol::kChunkAckTimeoutMs);
        NearbyFileResult result;
        result.id = entry.id;
        result.name = entry.name;
        result.size = entry.size;
        result.resumedFrom = startOffset;
        result.path = path;

        QElapsedTimer clock;
        clock.start();
        qint64 lastProgress = -1000;
        bool fileDone = false;
        bool retryableFailure = false;
        bool fatalFailure = false;
        bool interruptPending = false;
        QString failure;
        while (!fileDone) {
            if (isCancelled(cancel)) {
                sendJson(io, codec, cancelObject(QStringLiteral("user")), 2000);
                return fail(QStringLiteral("已取消"), true, true);
            }
            const qint64 nowMs = clock.elapsed();
            const QVector<NearbyProtocol::ChunkRange> sendable = window.takeSendable(nowMs);
            if (!sendable.isEmpty()) {
                QString sendError;
                if (!sendRanges(io, codec, file, entry.id, sendable, &result.bytesOnWire,
                                &hashedUpTo, hasher, &sendError)) {
                    retryableFailure = true;
                    failure = sendError;
                    break;
                }
                if (failRemaining > 0 && result.bytesOnWire >= failRemaining)
                    interruptPending = true;
                if (callbacks.onProgress && clock.elapsed() - lastProgress >= 100) {
                    lastProgress = clock.elapsed();
                    callbacks.onProgress(entry.id, entry.name, startOffset + result.bytesOnWire,
                                         entry.size, order, int(indices.size()));
                }
            }
            if (window.done())
                break;

            NearbyProtocol::Frame frame;
            st = recvMessage(io, codec, &frame, 250, &error);
            if (st == RecvStatus::Timeout) {
                bool fatal = false;
                const QVector<NearbyProtocol::ChunkRange> retries =
                    window.pollTimeouts(clock.elapsed(), &fatal);
                if (fatal) {
                    fatalFailure = true;
                    failure = QStringLiteral("等待确认超时");
                    break;
                }
                if (!retries.isEmpty()) {
                    QString sendError;
                    if (!sendRanges(io, codec, file, entry.id, retries, &result.bytesOnWire,
                                    nullptr, hasher, &sendError)) {
                        retryableFailure = true;
                        failure = sendError;
                        break;
                    }
                }
                continue;
            }
            if (st == RecvStatus::Cancelled)
                return fail(QStringLiteral("已取消"), true, true);
            if (st != RecvStatus::Ok) {
                retryableFailure = true;
                failure = error.isEmpty() ? statusText(st) : error;
                break;
            }
            if (frame.type == NearbyProtocol::MessageType::Data)
                continue;
            QJsonObject message;
            if (!NearbyProtocol::decodeJsonInner(frame.body, &message, &error)) {
                fatalFailure = true;
                failure = error;
                break;
            }
            const QString type = message.value(QStringLiteral("type")).toString();
            if (type == QStringLiteral("chunkAck")) {
                if (quint32(message.value(QStringLiteral("fileId")).toInt()) != entry.id)
                    continue;
                const quint64 nextOffset =
                    quint64(message.value(QStringLiteral("nextOffset")).toDouble());
                if (!window.applyAck(nextOffset, clock.elapsed())) {
                    fatalFailure = true;
                    failure = QStringLiteral("确认偏移非法");
                    break;
                }
                if (interruptPending) {
                    failRemaining = 0;
                    socket.abort();
                    retryableFailure = true;
                    failure = QStringLiteral("模拟网络中断");
                    break;
                }
            } else if (type == QStringLiteral("cancel")) {
                return fail(QStringLiteral("对方取消传输"), true, true);
            } else if (type == QStringLiteral("error")) {
                return fail(message.value(QStringLiteral("message")).toString(), true);
            }
        }
        if (retryableFailure)
            return fail(failure, false);
        if (fatalFailure)
            return fail(failure, true);

        const QByteArray digest = hasher.finish();
        const QString sha256Hex = hexOf(digest);
        result.sha256 = sha256Hex;

        QJsonObject done;
        done.insert(QStringLiteral("type"), QStringLiteral("done"));
        done.insert(QStringLiteral("fileId"), int(entry.id));
        done.insert(QStringLiteral("sha256"), sha256Hex);
        if (!sendJson(io, codec, done, 30000))
            return fail(QStringLiteral("发送完成消息失败"), false);
        if (callbacks.onProgress)
            callbacks.onProgress(entry.id, entry.name, entry.size, entry.size, order,
                                 int(indices.size()));

        QJsonObject completeMsg;
        st = recvControl(io, codec, &completeMsg, NearbyProtocol::kIdleTimeoutMs, &error);
        if (st != RecvStatus::Ok)
            return fail(error.isEmpty() ? statusText(st) : error, false,
                        st == RecvStatus::Cancelled);
        const QString completeType = completeMsg.value(QStringLiteral("type")).toString();
        if (completeType == QStringLiteral("cancel"))
            return fail(QStringLiteral("对方取消传输"), true, true);
        if (completeType == QStringLiteral("error"))
            return fail(completeMsg.value(QStringLiteral("message")).toString(), true);
        if (completeType != QStringLiteral("complete")) {
            return fail(QStringLiteral("未收到接收结果"), true);
        }
        const bool fileOk = completeMsg.value(QStringLiteral("ok")).toBool();
        result.ok = fileOk;
        if (!fileOk) {
            result.error = completeMsg.value(QStringLiteral("error")).toString();
            out.results.push_back(result);
            return fail(QStringLiteral("接收端校验失败：%1").arg(result.error), true);
        }
        out.results.push_back(result);
    }

    QJsonObject bye;
    bye.insert(QStringLiteral("type"), QStringLiteral("bye"));
    sendJson(io, codec, bye, 5000);
    socket.waitForBytesWritten(1000);
    socket.disconnectFromHost();
    out.ok = true;
    return out;
}

} // namespace

QByteArray NearbyTransport::canonicalJson(const QJsonValue &value)
{
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        QStringList keys = object.keys();
        std::sort(keys.begin(), keys.end());
        QByteArray out;
        out.append('{');
        for (int i = 0; i < keys.size(); ++i) {
            if (i > 0)
                out.append(',');
            out.append(canonicalJson(QJsonValue(keys[i])));
            out.append(':');
            out.append(canonicalJson(object.value(keys[i])));
        }
        out.append('}');
        return out;
    }
    if (value.isArray()) {
        const QJsonArray array = value.toArray();
        QByteArray out;
        out.append('[');
        for (int i = 0; i < array.size(); ++i) {
            if (i > 0)
                out.append(',');
            out.append(canonicalJson(array.at(i)));
        }
        out.append(']');
        return out;
    }
    if (value.isString()) {
        QJsonArray wrapper;
        wrapper.append(value.toString());
        const QByteArray encoded = QJsonDocument(wrapper).toJson(QJsonDocument::Compact);
        return encoded.mid(1, encoded.size() - 2);
    }
    if (value.isBool())
        return value.toBool() ? QByteArrayLiteral("true") : QByteArrayLiteral("false");
    if (value.isNull() || value.isUndefined())
        return QByteArrayLiteral("null");
    if (value.isDouble()) {
        const double number = value.toDouble();
        const qint64 integer = qint64(number);
        if (double(integer) == number)
            return QByteArray::number(integer);
        return QByteArray::number(number, 'g', 15);
    }
    return QByteArrayLiteral("null");
}

QByteArray NearbyTransport::helloSignPayload(const QJsonObject &hello)
{
    QJsonObject copy = hello;
    copy.remove(QStringLiteral("sig"));
    return canonicalJson(copy);
}

QJsonObject NearbyTransport::makeHello(const NearbyStore &store, const QByteArray &ephPublic,
                                       const QByteArray &nonce, bool ble, bool resume)
{
    QString error;
    const QByteArray privateKey = store.privateKeyBlob(&error);
    if (privateKey.isEmpty())
        return {};
    QJsonObject hello;
    hello.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
    hello.insert(QStringLiteral("deviceId"), store.deviceId());
    hello.insert(QStringLiteral("name"), store.name());
    hello.insert(QStringLiteral("ephPub"), QString::fromLatin1(ephPublic.toBase64()));
    hello.insert(QStringLiteral("nonce"), QString::fromLatin1(nonce.toBase64()));
    hello.insert(QStringLiteral("identityPub"),
                 QString::fromLatin1(store.publicKeyBlob().toBase64()));
    QJsonObject capabilities;
    capabilities.insert(QStringLiteral("ble"), ble);
    capabilities.insert(QStringLiteral("resume"), resume);
    hello.insert(QStringLiteral("capabilities"), capabilities);
    const QByteArray signature = NearbyCrypto::ecdsaSign(privateKey, helloSignPayload(hello), &error);
    if (signature.isEmpty())
        return {};
    hello.insert(QStringLiteral("sig"), QString::fromLatin1(signature.toBase64()));
    return hello;
}

bool NearbyTransport::verifyHello(const QJsonObject &hello, QByteArray *identityPublic,
                                  QString *error)
{
    if (hello.value(QStringLiteral("v")).toInt() != NearbyProtocol::kVersion) {
        if (error)
            *error = QStringLiteral("协议版本不匹配");
        return false;
    }
    const QString deviceId = hello.value(QStringLiteral("deviceId")).toString();
    const QByteArray identityPub =
        QByteArray::fromBase64(hello.value(QStringLiteral("identityPub")).toString().toLatin1());
    const QByteArray ephPub =
        QByteArray::fromBase64(hello.value(QStringLiteral("ephPub")).toString().toLatin1());
    const QByteArray nonce =
        QByteArray::fromBase64(hello.value(QStringLiteral("nonce")).toString().toLatin1());
    const QByteArray signature =
        QByteArray::fromBase64(hello.value(QStringLiteral("sig")).toString().toLatin1());
    if (identityPub.isEmpty() || ephPub.isEmpty() || nonce.size() != 16 || signature.isEmpty()) {
        if (error)
            *error = QStringLiteral("握手消息字段缺失");
        return false;
    }
    const QString expectedId =
        NearbyCrypto::base32Encode(NearbyCrypto::sha256(identityPub)).left(12);
    if (deviceId != expectedId) {
        if (error)
            *error = QStringLiteral("设备 ID 与公钥不匹配");
        return false;
    }
    if (!NearbyCrypto::ecdsaVerify(identityPub, helloSignPayload(hello), signature)) {
        if (error)
            *error = QStringLiteral("握手签名验证失败");
        return false;
    }
    if (identityPublic)
        *identityPublic = identityPub;
    return true;
}

bool NearbyTransport::deriveKeys(const QByteArray &shared, const QByteArray &ephPubA,
                                 const QByteArray &ephPubB, const QByteArray &nonceA,
                                 const QByteArray &nonceB, QByteArray *keyC2S, QByteArray *keyS2C,
                                 QString *sas)
{
    if (shared.isEmpty())
        return false;
    const QByteArray ephLo = ephPubA <= ephPubB ? ephPubA : ephPubB;
    const QByteArray ephHi = ephPubA <= ephPubB ? ephPubB : ephPubA;
    const QByteArray nonceLo = nonceA <= nonceB ? nonceA : nonceB;
    const QByteArray nonceHi = nonceA <= nonceB ? nonceB : nonceA;
    QByteArray transcript;
    transcript.reserve(ephLo.size() + ephHi.size() + nonceLo.size() + nonceHi.size());
    transcript.append(ephLo);
    transcript.append(ephHi);
    transcript.append(nonceLo);
    transcript.append(nonceHi);
    const QByteArray salt = NearbyCrypto::sha256(transcript);
    const QByteArray keys = NearbyCrypto::hkdfSha256(shared, salt, QByteArrayLiteral("Tender-Nearby-v1"), 64);
    if (keys.size() != 64)
        return false;
    if (keyC2S)
        *keyC2S = keys.left(32);
    if (keyS2C)
        *keyS2C = keys.mid(32, 32);
    if (sas) {
        const QByteArray digest =
            NearbyCrypto::sha256(QByteArrayLiteral("sas|v1|") + transcript);
        if (digest.size() < 8)
            return false;
        quint64 value = 0;
        for (int i = 0; i < 8; ++i)
            value = (value << 8) | quint8(digest.at(i));
        *sas = QStringLiteral("%1").arg(value % 1000000ULL, 6, 10, QLatin1Char('0'));
    }
    return true;
}

bool NearbyTransport::sendFiles(NearbyStore &store, const NearbySenderOptions &options,
                                const NearbyCallbacks &callbacks,
                                QVector<NearbyFileResult> *results, QString *error,
                                std::atomic<bool> *cancel)
{
    if (results)
        results->clear();
    QVector<NearbyFileEntry> entries;
    QVector<QString> paths;
    for (int i = 0; i < options.files.size(); ++i) {
        const QFileInfo info(options.files[i]);
        if (!info.exists() || !info.isFile()) {
            if (error)
                *error = QStringLiteral("文件不存在：%1").arg(options.files[i]);
            return false;
        }
        NearbyFileEntry entry;
        entry.id = quint32(i + 1);
        entry.name = info.fileName();
        entry.size = quint64(info.size());
        entry.mtimeMs = quint64(info.lastModified().toMSecsSinceEpoch());
        entries.push_back(entry);
        paths.push_back(info.absoluteFilePath());
    }
    if (entries.isEmpty()) {
        if (error)
            *error = QStringLiteral("没有要发送的文件");
        return false;
    }

    const int maxAttempts = 1 + std::max(0, options.reconnectAttempts);
    QString lastError;
    quint64 failAfter = options.failAfterBytes;
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        if (isCancelled(cancel)) {
            if (error)
                *error = QStringLiteral("已取消");
            return false;
        }
        if (attempt > 0 && callbacks.onState)
            callbacks.onState(QStringLiteral("连接中断，正在重连续传…"));
        const SenderOutcome outcome =
            senderAttempt(store, options, entries, paths, callbacks, failAfter, cancel);
        if (outcome.ok) {
            if (results)
                *results = outcome.results;
            return true;
        }
        lastError = outcome.error;
        if (outcome.fatal || outcome.cancelled)
            break;
        failAfter = 0; // don't simulate a second interruption on retry
        if (attempt + 1 >= maxAttempts)
            break;
        if (!sleepCancelable(options.reconnectDelayMs, cancel)) {
            if (error)
                *error = QStringLiteral("已取消");
            return false;
        }
    }
    if (error)
        *error = lastError.isEmpty() ? QStringLiteral("发送失败") : lastError;
    return false;
}

bool NearbyTransport::receiveSession(NearbyStore &store, QTcpSocket *socket,
                                     const NearbyReceiverOptions &options,
                                     const NearbyCallbacks &callbacks,
                                     QVector<NearbyFileResult> *results, QString *error,
                                     std::atomic<bool> *cancel)
{
    if (results)
        results->clear();
    if (!socket) {
        if (error)
            *error = QStringLiteral("连接无效");
        return false;
    }
    SocketIo io(socket, cancel);
    QString errorText;
    auto fail = [&](const QString &message) {
        if (error)
            *error = message;
        return false;
    };

    HandshakeResult hs = performHandshake(io, store, false);
    if (!hs.ok)
        return fail(hs.error);
    FrameCodec codec{hs.keyC2S, hs.keyS2C, false};

    bool peerOk = true;
    if (callbacks.onPeer)
        peerOk = callbacks.onPeer(hs.peerDeviceId, hs.peerName, hs.peerIdentityPub, hs.peerTrusted, hs.sas);
    if (!peerOk) {
        socket->disconnectFromHost();
        return fail(QStringLiteral("已拒绝配对码"));
    }

    QJsonObject confirm;
    confirm.insert(QStringLiteral("type"), QStringLiteral("confirm"));
    confirm.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
    confirm.insert(QStringLiteral("sasOk"), true);
    if (!sendJson(io, codec, confirm, 15000))
        return fail(QStringLiteral("发送确认失败"));

    QJsonObject peerConfirm;
    RecvStatus st = recvControl(io, codec, &peerConfirm, NearbyProtocol::kSasTimeoutMs, &errorText);
    if (st != RecvStatus::Ok)
        return fail(errorText.isEmpty() ? statusText(st) : errorText);
    if (peerConfirm.value(QStringLiteral("type")).toString() != QStringLiteral("confirm")
        || !peerConfirm.value(QStringLiteral("sasOk")).toBool()) {
        return fail(QStringLiteral("对方未确认配对码"));
    }

    QJsonObject offerMsg;
    st = recvControl(io, codec, &offerMsg, NearbyProtocol::kOfferTimeoutMs, &errorText);
    if (st != RecvStatus::Ok)
        return fail(errorText.isEmpty() ? statusText(st) : errorText);
    const QString offerType = offerMsg.value(QStringLiteral("type")).toString();
    if (offerType == QStringLiteral("cancel"))
        return fail(QStringLiteral("对方取消传输"));
    if (offerType != QStringLiteral("offer"))
        return fail(QStringLiteral("未收到文件清单"));

    NearbyOffer offer;
    offer.sessionId = offerMsg.value(QStringLiteral("sessionId")).toString();
    offer.peerDeviceId = hs.peerDeviceId;
    offer.peerName = hs.peerName;
    offer.peerTrusted = hs.peerTrusted;
    offer.sas = hs.sas;

    auto rejectOffer = [&](const QString &reason) {
        QJsonObject reject;
        reject.insert(QStringLiteral("type"), QStringLiteral("reject"));
        reject.insert(QStringLiteral("reason"), reason);
        sendJson(io, codec, reject, 10000);
        socket->disconnectFromHost();
        return fail(QStringLiteral("已拒绝：%1").arg(reason));
    };

    QSet<quint32> seenIds;
    quint64 totalBytes = 0;
    for (const QJsonValue &value : offerMsg.value(QStringLiteral("files")).toArray()) {
        const QJsonObject object = value.toObject();
        NearbyFileEntry entry;
        entry.id = quint32(object.value(QStringLiteral("id")).toInt());
        const double sizeValue = object.value(QStringLiteral("size")).toDouble(-1.0);
        if (entry.id == 0 || seenIds.contains(entry.id) || sizeValue < 0.0)
            return rejectOffer(QStringLiteral("invalid-manifest"));
        entry.size = quint64(sizeValue);
        entry.mtimeMs = quint64(object.value(QStringLiteral("mtimeMs")).toDouble(0.0));
        const QString safe = NearbyProtocol::sanitizeFileName(
            object.value(QStringLiteral("name")).toString());
        if (safe.isEmpty())
            return rejectOffer(QStringLiteral("invalid-name"));
        entry.name = safe;
        if (totalBytes > std::numeric_limits<quint64>::max() - entry.size)
            return rejectOffer(QStringLiteral("invalid-size"));
        totalBytes += entry.size;
        seenIds.insert(entry.id);
        offer.files.push_back(entry);
    }
    if (offer.files.isEmpty())
        return rejectOffer(QStringLiteral("empty"));
    offer.totalBytes = totalBytes;

    const QString dir = options.directory;
    if (dir.isEmpty() || !QDir().mkpath(dir))
        return rejectOffer(QStringLiteral("invalid-directory"));
    if (NearbyProtocol::freeDiskBytes(dir) < totalBytes)
        return rejectOffer(QStringLiteral("no-space"));
    const bool fat32 = NearbyProtocol::isFat32Volume(dir);
    if (fat32) {
        for (const NearbyFileEntry &entry : offer.files) {
            if (entry.size > 4ULL * 1024ULL * 1024ULL * 1024ULL)
                return rejectOffer(QStringLiteral("fat32-size-limit"));
        }
    }

    bool accept = false;
    if (options.autoAccept) {
        accept = true;
        if (callbacks.onOffer)
            callbacks.onOffer(offer);
    } else if (callbacks.onOffer) {
        accept = callbacks.onOffer(offer);
    }
    if (!accept)
        return rejectOffer(QStringLiteral("user"));

    QJsonArray acceptIds;
    for (const NearbyFileEntry &entry : offer.files)
        acceptIds.append(int(entry.id));
    QJsonObject acceptMsg;
    acceptMsg.insert(QStringLiteral("type"), QStringLiteral("accept"));
    acceptMsg.insert(QStringLiteral("files"), acceptIds);
    if (!sendJson(io, codec, acceptMsg, 30000))
        return fail(QStringLiteral("发送接收确认失败"));

    for (int order = 0; order < offer.files.size(); ++order) {
        const NearbyFileEntry &entry = offer.files[order];
        const QString partPath = NearbyProtocol::partFilePath(dir, entry.name);
        quint64 partSize = QFileInfo::exists(partPath) ? quint64(QFileInfo(partPath).size()) : 0;
        quint64 offset = NearbyProtocol::resolveResumeOffset(partSize, entry.size);
        if (partSize > 0 && offset == 0)
            QFile::remove(partPath);

        QJsonObject resume;
        resume.insert(QStringLiteral("type"), QStringLiteral("resume"));
        resume.insert(QStringLiteral("fileId"), int(entry.id));
        resume.insert(QStringLiteral("offset"), double(offset));
        if (!sendJson(io, codec, resume, 30000))
            return fail(QStringLiteral("发送续传协商失败"));

        QFile part(partPath);
        if (offset == 0) {
            if (!part.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return fail(QStringLiteral("无法创建临时文件：%1").arg(entry.name));
        } else {
            if (!part.open(QIODevice::ReadWrite))
                return fail(QStringLiteral("无法打开续传文件：%1").arg(entry.name));
        }

        NearbyCrypto::Sha256 hasher;
        if (offset > 0) {
            part.seek(0);
            QByteArray buffer(1024 * 1024, Qt::Uninitialized);
            quint64 remaining = offset;
            while (remaining > 0) {
                const int want = int(std::min<quint64>(remaining, quint64(buffer.size())));
                const qint64 n = part.read(buffer.data(), want);
                if (n <= 0)
                    return fail(QStringLiteral("读取续传文件失败"));
                hasher.update(buffer.left(int(n)));
                remaining -= quint64(n);
            }
            part.seek(qint64(offset));
        }

        NearbyFileResult result;
        result.id = entry.id;
        result.name = entry.name;
        result.size = entry.size;
        result.resumedFrom = offset;
        result.bytesOnWire = 0;
        quint64 written = offset;
        QElapsedTimer clock;
        clock.start();
        qint64 lastProgress = -1000;
        bool fileDone = false;

        while (!fileDone) {
            NearbyProtocol::Frame frame;
            st = recvMessage(io, codec, &frame, options.idleTimeoutMs, &errorText);
            if (st == RecvStatus::Timeout) {
                part.close();
                return fail(QStringLiteral("等待数据超时（已保留临时文件以便续传）"));
            }
            if (st == RecvStatus::Cancelled) {
                part.close();
                QFile::remove(partPath);
                return fail(QStringLiteral("已取消"));
            }
            if (st != RecvStatus::Ok) {
                part.close();
                return fail(errorText.isEmpty() ? statusText(st) : errorText);
            }
            if (frame.type == NearbyProtocol::MessageType::Data) {
                if (frame.fileId != entry.id) {
                    part.close();
                    return fail(QStringLiteral("数据块文件 ID 不匹配"));
                }
                const quint64 length = quint64(frame.body.size());
                result.bytesOnWire += length;
                if (frame.offset == written) {
                    if (written + length > entry.size) {
                        part.close();
                        QFile::remove(partPath);
                        sendJson(io, codec, completeObject(entry.id, false, QStringLiteral("size-overflow")), 5000);
                        return fail(QStringLiteral("数据超出文件大小"));
                    }
                    const qint64 n = part.write(frame.body);
                    if (n != frame.body.size()) {
                        part.close();
                        return fail(QStringLiteral("写入磁盘失败（空间不足？）"));
                    }
                    hasher.update(frame.body);
                    written += length;
                    QJsonObject ack;
                    ack.insert(QStringLiteral("type"), QStringLiteral("chunkAck"));
                    ack.insert(QStringLiteral("fileId"), int(entry.id));
                    ack.insert(QStringLiteral("nextOffset"), double(written));
                    if (!sendJson(io, codec, ack, 30000)) {
                        part.close();
                        return fail(QStringLiteral("发送确认失败"));
                    }
                    if (callbacks.onProgress && clock.elapsed() - lastProgress >= 100) {
                        lastProgress = clock.elapsed();
                        callbacks.onProgress(entry.id, entry.name, written, entry.size, order,
                                             int(offer.files.size()));
                    }
                } else {
                    // Duplicate (offset < written) or gap (offset > written):
                    // re-acknowledge what we have; gap data will be retransmitted.
                    QJsonObject ack;
                    ack.insert(QStringLiteral("type"), QStringLiteral("chunkAck"));
                    ack.insert(QStringLiteral("fileId"), int(entry.id));
                    ack.insert(QStringLiteral("nextOffset"), double(written));
                    sendJson(io, codec, ack, 30000);
                }
            } else {
                QJsonObject message;
                if (!NearbyProtocol::decodeJsonInner(frame.body, &message, &errorText)) {
                    part.close();
                    return fail(errorText);
                }
                const QString type = message.value(QStringLiteral("type")).toString();
                if (type == QStringLiteral("done")) {
                    if (quint32(message.value(QStringLiteral("fileId")).toInt()) != entry.id) {
                        part.close();
                        return fail(QStringLiteral("完成消息文件 ID 不匹配"));
                    }
                    const QString claimed = message.value(QStringLiteral("sha256")).toString();
                    const bool flushed = part.flush();
                    part.close();
                    const QByteArray digest = hasher.finish();
                    const QString actual = hexOf(digest);
                    bool ok = flushed && written == entry.size
                              && claimed.compare(actual, Qt::CaseInsensitive) == 0;
                    QString completeError;
                    if (written != entry.size)
                        completeError = QStringLiteral("size-mismatch");
                    else if (claimed.compare(actual, Qt::CaseInsensitive) != 0)
                        completeError = QStringLiteral("sha256-mismatch");
                    else if (!flushed)
                        completeError = QStringLiteral("flush-failed");
                    if (ok) {
                        const QString finalName = NearbyProtocol::keepBothName(dir, entry.name);
                        const QString finalPath = QDir(dir).filePath(finalName);
                        if (!QFile::rename(partPath, finalPath)) {
                            const std::wstring fromW = QDir::toNativeSeparators(partPath).toStdWString();
                            const std::wstring toW = QDir::toNativeSeparators(finalPath).toStdWString();
                            if (!MoveFileExW(fromW.c_str(), toW.c_str(), 0)) {
                                ok = false;
                                completeError = QStringLiteral("rename-failed");
                            }
                        }
                        if (ok) {
                            result.path = finalPath;
                            setFileMtime(finalPath, entry.mtimeMs);
                        }
                    }
                    if (!ok) {
                        QFile::remove(partPath);
                        result.error = completeError;
                        result.sha256 = actual;
                    } else {
                        result.sha256 = actual;
                    }
                    result.ok = ok;
                    if (results)
                        results->push_back(result);
                    if (!sendJson(io, codec, completeObject(entry.id, ok, completeError), 30000))
                        return fail(QStringLiteral("发送校验结果失败"));
                    if (!ok)
                        return fail(QStringLiteral("文件校验失败：%1").arg(completeError));
                    if (callbacks.onProgress)
                        callbacks.onProgress(entry.id, entry.name, entry.size, entry.size, order,
                                             int(offer.files.size()));
                    fileDone = true;
                } else if (type == QStringLiteral("cancel")) {
                    const QString reason = message.value(QStringLiteral("reason")).toString();
                    part.close();
                    if (reason == QStringLiteral("user"))
                        QFile::remove(partPath);
                    return fail(QStringLiteral("对方取消传输"));
                } else if (type == QStringLiteral("error")) {
                    part.close();
                    return fail(message.value(QStringLiteral("message")).toString());
                } else if (type == QStringLiteral("bye")) {
                    part.close();
                    return fail(QStringLiteral("传输提前结束"));
                }
            }
        }
    }

    // Wait briefly for the sender's bye.
    QJsonObject byeMsg;
    recvControl(io, codec, &byeMsg, 5000, &errorText);
    socket->disconnectFromHost();
    return true;
}

NearbyLoopbackResult NearbyTransport::runLoopbackTest(const QString &baseDir, quint64 fileSize,
                                                      bool interruptOnce)
{
    NearbyLoopbackResult out;
    out.fileSize = fileSize;
    QElapsedTimer timer;
    timer.start();

    QDir().mkpath(baseDir);
    const QString configA = QDir(baseDir).filePath(QStringLiteral("sender-cfg"));
    const QString configB = QDir(baseDir).filePath(QStringLiteral("receiver-cfg"));
    const QString outDir = QDir(baseDir).filePath(QStringLiteral("received"));
    QDir().mkpath(outDir);
    const QString srcPath = QDir(baseDir).filePath(QStringLiteral("send.bin"));

    {
        QFile file(srcPath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            out.error = QStringLiteral("无法创建测试源文件");
            return out;
        }
        quint32 state = 0x12345678u;
        QByteArray chunk(1024 * 1024, Qt::Uninitialized);
        quint64 remaining = fileSize;
        while (remaining > 0) {
            const int n = int(std::min<quint64>(remaining, quint64(chunk.size())));
            for (int i = 0; i < n; ++i) {
                state = state * 1664525u + 1013904223u;
                chunk[i] = char(state >> 24);
            }
            if (file.write(chunk.constData(), n) != n) {
                out.error = QStringLiteral("写入测试源文件失败");
                return out;
            }
            remaining -= quint64(n);
        }
    }
    {
        QFile file(srcPath);
        if (!file.open(QIODevice::ReadOnly)) {
            out.error = QStringLiteral("无法读取测试源文件");
            return out;
        }
        NearbyCrypto::Sha256 hasher;
        QByteArray buffer(1024 * 1024, Qt::Uninitialized);
        while (!file.atEnd()) {
            const qint64 n = file.read(buffer.data(), buffer.size());
            if (n <= 0)
                break;
            hasher.update(buffer.left(int(n)));
        }
        out.sha256 = hexOf(hasher.finish());
    }

    NearbyStore storeA(configA);
    NearbyStore storeB(configB);
    storeA.load();
    storeB.load();

    std::mutex serverMutex;
    std::condition_variable serverCv;
    bool serverReady = false;
    QString serverError;
    quint16 port = 0;
    std::atomic<bool> cancel{false};
    QVector<NearbyFileResult> receiverResults;
    QString receiverError;
    bool receiverOk = false;

    std::thread receiverThread([&]() {
        QTcpServer server;
        if (!server.listen(QHostAddress::LocalHost, 0)) {
            std::lock_guard<std::mutex> lock(serverMutex);
            serverError = QStringLiteral("本地监听失败");
            serverReady = true;
            serverCv.notify_all();
            return;
        }
        {
            std::lock_guard<std::mutex> lock(serverMutex);
            port = server.serverPort();
            serverReady = true;
        }
        serverCv.notify_all();
        const int maxSessions = interruptOnce ? 3 : 1;
        for (int session = 0; session < maxSessions; ++session) {
            if (!server.waitForNewConnection(15000))
                break;
            QTcpSocket *socket = server.nextPendingConnection();
            if (!socket)
                break;
            NearbyReceiverOptions options;
            options.directory = outDir;
            options.autoAccept = true;
            NearbyCallbacks callbacks;
            callbacks.onPeer = [](const QString &, const QString &, const QByteArray &, bool,
                                  const QString &) { return true; };
            callbacks.onOffer = [](const NearbyOffer &) { return true; };
            QVector<NearbyFileResult> sessionResults;
            QString sessionError;
            const bool ok = receiveSession(storeB, socket, options, callbacks, &sessionResults,
                                           &sessionError, &cancel);
            socket->disconnectFromHost();
            socket->close();
            if (ok) {
                receiverOk = true;
                receiverResults = sessionResults;
                break;
            }
            receiverError = sessionError;
            if (!interruptOnce)
                break;
        }
    });
    {
        std::unique_lock<std::mutex> lock(serverMutex);
        serverCv.wait(lock, [&]() { return serverReady; });
    }
    if (!serverError.isEmpty()) {
        receiverThread.join();
        out.error = serverError;
        return out;
    }

    NearbySenderOptions senderOptions;
    senderOptions.host = QStringLiteral("127.0.0.1");
    senderOptions.port = port;
    senderOptions.files = QStringList{srcPath};
    senderOptions.autoConfirm = true;
    senderOptions.reconnectDelayMs = 200;
    if (interruptOnce)
        senderOptions.failAfterBytes = std::max<quint64>(1, fileSize / 2);
    NearbyCallbacks senderCallbacks;
    senderCallbacks.onPeer = [](const QString &, const QString &, const QByteArray &, bool,
                                const QString &) { return true; };
    QVector<NearbyFileResult> senderResults;
    QString senderError;
    const bool senderOk =
        sendFiles(storeA, senderOptions, senderCallbacks, &senderResults, &senderError, &cancel);
    receiverThread.join();
    out.elapsedMs = timer.elapsed();
    if (!senderResults.isEmpty()) {
        out.bytesOnWire = senderResults.first().bytesOnWire;
        out.resumedFrom = senderResults.first().resumedFrom;
    }
    if (!receiverOk) {
        out.error = receiverError.isEmpty() ? QStringLiteral("接收端失败") : receiverError;
        return out;
    }
    if (!senderOk) {
        out.error = senderError.isEmpty() ? QStringLiteral("发送端失败") : senderError;
        return out;
    }
    if (receiverResults.isEmpty() || receiverResults.first().path.isEmpty()) {
        out.error = QStringLiteral("接收端未落盘");
        return out;
    }
    out.destPath = receiverResults.first().path;
    {
        QFile file(out.destPath);
        if (!file.open(QIODevice::ReadOnly)) {
            out.error = QStringLiteral("无法打开接收文件");
            return out;
        }
        NearbyCrypto::Sha256 hasher;
        QByteArray buffer(1024 * 1024, Qt::Uninitialized);
        while (!file.atEnd()) {
            const qint64 n = file.read(buffer.data(), buffer.size());
            if (n <= 0)
                break;
            hasher.update(buffer.left(int(n)));
        }
        const QString destHash = hexOf(hasher.finish());
        if (destHash != out.sha256) {
            out.error = QStringLiteral("接收文件 SHA-256 不一致");
            return out;
        }
    }
    if (interruptOnce && out.resumedFrom == 0) {
        out.error = QStringLiteral("中断后续传未从已有偏移继续");
        return out;
    }
    out.ok = true;
    return out;
}
