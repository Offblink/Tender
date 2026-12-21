#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "core/NearbyCrypto.h"
#include "core/NearbyProtocol.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace NearbyProtocol {

void appendU16(QByteArray &out, quint16 value)
{
    out.append(char((value >> 8) & 0xFF));
    out.append(char(value & 0xFF));
}

void appendU32(QByteArray &out, quint32 value)
{
    out.append(char((value >> 24) & 0xFF));
    out.append(char((value >> 16) & 0xFF));
    out.append(char((value >> 8) & 0xFF));
    out.append(char(value & 0xFF));
}

void appendU64(QByteArray &out, quint64 value)
{
    for (int shift = 56; shift >= 0; shift -= 8)
        out.append(char((value >> shift) & 0xFF));
}

bool readU16(const QByteArray &in, int &pos, quint16 *out)
{
    if (pos + 2 > in.size())
        return false;
    *out = quint16((quint8(in.at(pos)) << 8) | quint8(in.at(pos + 1)));
    pos += 2;
    return true;
}

bool readU32(const QByteArray &in, int &pos, quint32 *out)
{
    if (pos + 4 > in.size())
        return false;
    *out = (quint32(quint8(in.at(pos))) << 24) | (quint32(quint8(in.at(pos + 1))) << 16)
           | (quint32(quint8(in.at(pos + 2))) << 8) | quint32(quint8(in.at(pos + 3)));
    pos += 4;
    return true;
}

bool readU64(const QByteArray &in, int &pos, quint64 *out)
{
    if (pos + 8 > in.size())
        return false;
    quint64 value = 0;
    for (int i = 0; i < 8; ++i)
        value = (value << 8) | quint8(in.at(pos + i));
    pos += 8;
    *out = value;
    return true;
}

QString makeSsid(const QString &token)
{
    return QString::fromLatin1(kSsidPrefix) + token;
}

bool isValidToken(const QString &token)
{
    if (token.size() != kSsidTokenLength)
        return false;
    static const QString alphabet = QStringLiteral("0123456789ABCDEFGHJKMNPQRSTVWXYZ");
    for (const QChar ch : token) {
        if (!alphabet.contains(ch))
            return false;
    }
    return true;
}

QString tokenFromSsid(const QString &ssid)
{
    const QString prefix = QString::fromLatin1(kSsidPrefix);
    if (!ssid.startsWith(prefix))
        return {};
    const QString token = ssid.mid(prefix.size());
    return isValidToken(token) ? token : QString();
}

QString deriveHotspotPassphrase(const QString &token)
{
    if (token.isEmpty())
        return {};
    const QByteArray digest = NearbyCrypto::sha256(QByteArrayLiteral("Tender-Nearby-v1|") + token.toUtf8());
    const QString encoded = NearbyCrypto::base32Encode(digest);
    return QStringLiteral("T") + encoded.left(15);
}

QByteArray encodeJsonInner(const QJsonObject &object)
{
    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (json.size() > kMaxJsonBytes)
        return {};
    QByteArray out;
    out.reserve(json.size() + 1);
    out.append(char(MessageType::Json));
    out.append(json);
    return out;
}

bool decodeJsonInner(const QByteArray &frameBody, QJsonObject *out, QString *error)
{
    if (frameBody.size() > kMaxJsonBytes) {
        if (error)
            *error = QStringLiteral("控制消息过长");
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(frameBody, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("控制消息 JSON 解析失败");
        return false;
    }
    if (out)
        *out = doc.object();
    return true;
}

QByteArray encodeDataInner(quint64 fileId, quint64 offset, const QByteArray &bytes)
{
    if (bytes.size() > int(kMaxChunkBytes))
        return {};
    QByteArray out;
    out.reserve(bytes.size() + 1 + 8 + 8 + 4);
    out.append(char(MessageType::Data));
    appendU64(out, fileId);
    appendU64(out, offset);
    appendU32(out, quint32(bytes.size()));
    out.append(bytes);
    return out;
}

bool decodeInner(const QByteArray &plain, Frame *out, QString *error)
{
    if (plain.isEmpty()) {
        if (error)
            *error = QStringLiteral("空帧");
        return false;
    }
    const quint8 type = quint8(plain.at(0));
    Frame frame;
    if (type == quint8(MessageType::Json)) {
        frame.type = MessageType::Json;
        frame.body = plain.mid(1);
        if (frame.body.size() > kMaxJsonBytes) {
            if (error)
                *error = QStringLiteral("控制消息过长");
            return false;
        }
    } else if (type == quint8(MessageType::Data)) {
        int pos = 1;
        quint64 fileId = 0;
        quint64 offset = 0;
        quint32 len = 0;
        if (!readU64(plain, pos, &fileId) || !readU64(plain, pos, &offset)
            || !readU32(plain, pos, &len)) {
            if (error)
                *error = QStringLiteral("数据帧头截断");
            return false;
        }
        if (len > kMaxChunkBytes) {
            if (error)
                *error = QStringLiteral("数据块超过上限");
            return false;
        }
        if (pos + int(len) != plain.size()) {
            if (error)
                *error = QStringLiteral("数据帧长度不一致");
            return false;
        }
        frame.type = MessageType::Data;
        frame.fileId = fileId;
        frame.offset = offset;
        frame.body = plain.mid(pos, int(len));
    } else {
        if (error)
            *error = QStringLiteral("未知帧类型");
        return false;
    }
    if (out)
        *out = frame;
    return true;
}

QByteArray encodePlainFrame(const QJsonObject &object)
{
    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (json.size() > kMaxJsonBytes)
        return {};
    QByteArray out;
    appendU32(out, quint32(json.size()));
    out.append(json);
    return out;
}

bool decodePlainFrame(const QByteArray &bytes, QJsonObject *out, QString *error)
{
    int pos = 0;
    quint32 len = 0;
    if (!readU32(bytes, pos, &len) || len > quint32(kMaxJsonBytes)) {
        if (error)
            *error = QStringLiteral("握手帧长度非法");
        return false;
    }
    if (int(len) != bytes.size() - pos) {
        if (error)
            *error = QStringLiteral("握手帧长度不一致");
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes.mid(pos, int(len)), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("握手帧 JSON 解析失败");
        return false;
    }
    if (out)
        *out = doc.object();
    return true;
}

QByteArray nonceForCounter(quint64 counter)
{
    QByteArray nonce;
    nonce.reserve(12);
    appendU32(nonce, 0);
    appendU64(nonce, counter);
    return nonce;
}

QByteArray frameAad(bool senderToReceiver)
{
    return QByteArrayLiteral("Tender-Nearby-v1|")
        + (senderToReceiver ? QByteArrayLiteral("c2s") : QByteArrayLiteral("s2c"));
}

QString sanitizeFileName(const QString &name)
{
    if (name.isEmpty())
        return {};
    // Only the basename is ever considered: sender paths never reach disk.
    QString base = name;
    const int slash = std::max(base.lastIndexOf(QLatin1Char('/')), base.lastIndexOf(QLatin1Char('\\')));
    if (slash >= 0)
        base = base.mid(slash + 1);
    if (base.isEmpty() || base == QStringLiteral(".") || base == QStringLiteral(".."))
        return {};
    if (base.size() > 255)
        return {};
    if (base.endsWith(QLatin1Char('.')) || base.endsWith(QLatin1Char(' ')))
        return {};
    for (const QChar ch : base) {
        const ushort u = ch.unicode();
        if (u < 0x20)
            return {};
        switch (u) {
        case '/':
        case '\\':
        case ':':
        case '*':
        case '?':
        case '"':
        case '<':
        case '>':
        case '|':
            return {};
        default:
            break;
        }
    }
    QString stem = base.section(QLatin1Char('.'), 0, 0).trimmed().toUpper();
    if (stem.endsWith(QLatin1Char(' ')))
        stem = stem.trimmed();
    static const QSet<QString> reserved = {
        QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"), QStringLiteral("NUL"),
        QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
        QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
        QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"),
        QStringLiteral("LPT4"), QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"),
        QStringLiteral("LPT8"), QStringLiteral("LPT9"),
    };
    if (reserved.contains(stem))
        return {};
    return base;
}

QString keepBothName(const QString &dir, const QString &name)
{
    auto exists = [&dir](const QString &n) {
        return QFileInfo::exists(QDir(dir).filePath(n));
    };
    if (!exists(name))
        return name;
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    QString base = dot > 0 ? name.left(dot) : name;
    const QString ext = dot > 0 ? name.mid(dot) : QString();
    int start = 2;
    static const QRegularExpression suffixRe(QStringLiteral("^(.*) \\((\\d+)\\)$"));
    const QRegularExpressionMatch match = suffixRe.match(base);
    if (match.hasMatch()) {
        base = match.captured(1);
        start = match.captured(2).toInt() + 1;
        if (start < 2)
            start = 2;
    }
    for (int n = start; n < 100000; ++n) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext);
        if (!exists(candidate))
            return candidate;
    }
    return QStringLiteral("%1 (%2)%3")
        .arg(base)
        .arg(QDateTime::currentMSecsSinceEpoch())
        .arg(ext);
}

QString partFileName(const QString &name)
{
    if (name.size() + 12 <= 255)
        return QStringLiteral(".") + name + QStringLiteral(".tender-part");
    // Long names cannot take a 12-char suffix under the 255-char component limit;
    // derive a stable short part name from the file name.
    const QString digest = NearbyCrypto::base32Encode(NearbyCrypto::sha256(name.toUtf8())).left(20);
    return QStringLiteral(".tp-") + digest + QStringLiteral(".tender-part");
}

QString partFilePath(const QString &dir, const QString &name)
{
    return QDir(dir).filePath(partFileName(name));
}

quint64 resolveResumeOffset(quint64 partSize, quint64 fileSize)
{
    if (partSize > fileSize)
        return 0;
    return partSize;
}

quint64 freeDiskBytes(const QString &dir)
{
    const std::wstring wide = QDir::toNativeSeparators(dir).toStdWString();
    ULARGE_INTEGER available{};
    ULARGE_INTEGER total{};
    ULARGE_INTEGER free{};
    if (!GetDiskFreeSpaceExW(wide.c_str(), &available, &total, &free))
        return 0;
    return quint64(available.QuadPart);
}

bool isFat32Volume(const QString &dir)
{
    const std::wstring wide = QDir::toNativeSeparators(dir).toStdWString();
    wchar_t fsName[64]{};
    if (!GetVolumeInformationW(wide.c_str(), nullptr, 0, nullptr, nullptr, nullptr, fsName, 64))
        return false;
    return QString::fromWCharArray(fsName).compare(QStringLiteral("FAT32"), Qt::CaseInsensitive) == 0;
}

ChunkWindow::ChunkWindow(quint64 fileSize, quint64 startOffset, quint32 chunkSize, int window,
                         int maxRetransmits, qint64 ackTimeoutMs)
    : m_fileSize(fileSize)
    , m_ackOffset(std::min(startOffset, fileSize))
    , m_sendOffset(std::min(startOffset, fileSize))
    , m_chunkSize(chunkSize)
    , m_window(std::max(1, window))
    , m_maxRetransmits(std::max(0, maxRetransmits))
    , m_ackTimeoutMs(ackTimeoutMs)
{
}

QVector<ChunkRange> ChunkWindow::takeSendable(qint64 nowMs)
{
    QVector<ChunkRange> out;
    while (m_pending.size() < m_window && m_sendOffset < m_fileSize) {
        const quint64 remaining = m_fileSize - m_sendOffset;
        const quint32 len = quint32(std::min<quint64>(remaining, m_chunkSize));
        Pending pending;
        pending.offset = m_sendOffset;
        pending.length = len;
        pending.sentAtMs = nowMs;
        pending.attempts = 1;
        m_pending.push_back(pending);
        out.push_back({pending.offset, pending.length});
        m_sendOffset += len;
        ++m_totalSentChunks;
    }
    return out;
}

bool ChunkWindow::applyAck(quint64 nextOffset, qint64 nowMs)
{
    if (nextOffset > m_sendOffset)
        return false;
    if (nextOffset <= m_ackOffset)
        return true; // duplicate / stale ACK
    m_ackOffset = nextOffset;
    for (int i = m_pending.size() - 1; i >= 0; --i) {
        Pending &pending = m_pending[i];
        if (pending.offset + pending.length <= m_ackOffset) {
            m_pending.removeAt(i);
        } else if (pending.offset < m_ackOffset) {
            // Partial ACK landed inside a chunk: slide the chunk forward.
            const quint64 skipped = m_ackOffset - pending.offset;
            pending.offset = m_ackOffset;
            pending.length -= quint32(skipped);
            pending.sentAtMs = nowMs;
            pending.attempts = 1;
        }
    }
    return true;
}

QVector<ChunkRange> ChunkWindow::pollTimeouts(qint64 nowMs, bool *fatal)
{
    if (fatal)
        *fatal = false;
    QVector<ChunkRange> out;
    for (Pending &pending : m_pending) {
        if (nowMs - pending.sentAtMs < m_ackTimeoutMs)
            continue;
        if (pending.attempts >= 1 + m_maxRetransmits) {
            if (fatal)
                *fatal = true;
            continue;
        }
        ++pending.attempts;
        pending.sentAtMs = nowMs;
        out.push_back({pending.offset, pending.length});
        ++m_totalSentChunks;
    }
    return out;
}

bool canTransition(SessionPhase from, SessionPhase to)
{
    if (from == to)
        return true;
    switch (from) {
    case SessionPhase::Idle:
        return to == SessionPhase::Handshaking;
    case SessionPhase::Handshaking:
        return to == SessionPhase::SasPending || to == SessionPhase::OfferPending
               || to == SessionPhase::Failed || to == SessionPhase::Cancelled
               || to == SessionPhase::Idle;
    case SessionPhase::SasPending:
        return to == SessionPhase::OfferPending || to == SessionPhase::Transferring
               || to == SessionPhase::Failed || to == SessionPhase::Cancelled;
    case SessionPhase::OfferPending:
        return to == SessionPhase::Transferring || to == SessionPhase::Failed
               || to == SessionPhase::Cancelled;
    case SessionPhase::Transferring:
        return to == SessionPhase::Completing || to == SessionPhase::Failed
               || to == SessionPhase::Cancelled;
    case SessionPhase::Completing:
        return to == SessionPhase::Done || to == SessionPhase::Transferring
               || to == SessionPhase::Failed || to == SessionPhase::Cancelled;
    case SessionPhase::Done:
    case SessionPhase::Failed:
    case SessionPhase::Cancelled:
        return to == SessionPhase::Idle;
    }
    return false;
}

QString phaseName(SessionPhase phase)
{
    switch (phase) {
    case SessionPhase::Idle:
        return QStringLiteral("idle");
    case SessionPhase::Handshaking:
        return QStringLiteral("handshaking");
    case SessionPhase::SasPending:
        return QStringLiteral("sas");
    case SessionPhase::OfferPending:
        return QStringLiteral("offer");
    case SessionPhase::Transferring:
        return QStringLiteral("transferring");
    case SessionPhase::Completing:
        return QStringLiteral("completing");
    case SessionPhase::Done:
        return QStringLiteral("done");
    case SessionPhase::Failed:
        return QStringLiteral("failed");
    case SessionPhase::Cancelled:
        return QStringLiteral("cancelled");
    }
    return QStringLiteral("unknown");
}

} // namespace NearbyProtocol
