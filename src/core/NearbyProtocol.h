#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

/// Pure (non-WinRT, non-network) protocol v1 helpers for nearby transfer:
/// framing, hotspot SSID/passphrase derivation, filename sanitizing, resume
/// math, send-window flow control and session phase transitions.
namespace NearbyProtocol {

inline constexpr quint16 kPort = 47654;
inline constexpr int kVersion = 1;
inline constexpr quint32 kMaxFrameBytes = 8u * 1024u * 1024u;
inline constexpr quint32 kMaxChunkBytes = 4u * 1024u * 1024u;
inline constexpr int kMaxJsonBytes = 64 * 1024;
inline constexpr int kSendWindow = 4;
inline constexpr int kMaxRetransmits = 3;
inline constexpr qint64 kChunkAckTimeoutMs = 30000;
inline constexpr qint64 kHandshakeTimeoutMs = 15000;
inline constexpr qint64 kOfferTimeoutMs = 60000;
inline constexpr qint64 kSasTimeoutMs = 60000;
inline constexpr qint64 kIdleTimeoutMs = 120000;
inline constexpr int kListenIdleTimeoutMs = 5 * 60 * 1000;

inline constexpr const char *kSsidPrefix = "Tender-";
inline constexpr int kSsidTokenLength = 6;

/// BLE GATT identifiers shared with the nearby-probe binary and second PC.
inline constexpr const char *kBleServiceUuid = "7d3f0b2a-4c1e-4f8b-9a21-54d0e8c7b6a1";
inline constexpr const char *kBleCharacteristicUuid = "7d3f0b2b-4c1e-4f8b-9a21-54d0e8c7b6a1";

enum class MessageType : quint8 {
    Json = 0x01,
    Data = 0x02,
};

struct Frame {
    MessageType type = MessageType::Json;
    QByteArray body; // JSON bytes for Json frames; raw data bytes for Data frames
    quint64 fileId = 0;
    quint64 offset = 0;
};

// ---- Big-endian helpers -------------------------------------------------
void appendU16(QByteArray &out, quint16 value);
void appendU32(QByteArray &out, quint32 value);
void appendU64(QByteArray &out, quint64 value);
bool readU16(const QByteArray &in, int &pos, quint16 *out);
bool readU32(const QByteArray &in, int &pos, quint32 *out);
bool readU64(const QByteArray &in, int &pos, quint64 *out);

// ---- Hotspot identity derivation ---------------------------------------
QString makeSsid(const QString &token);
QString tokenFromSsid(const QString &ssid);
bool isValidToken(const QString &token);
QString deriveHotspotPassphrase(const QString &token);

// ---- Framing ------------------------------------------------------------
QByteArray encodeJsonInner(const QJsonObject &object);
bool decodeJsonInner(const QByteArray &frameBody, QJsonObject *out, QString *error = nullptr);
QByteArray encodeDataInner(quint64 fileId, quint64 offset, const QByteArray &bytes);
bool decodeInner(const QByteArray &plain, Frame *out, QString *error = nullptr);
QByteArray encodePlainFrame(const QJsonObject &object);
bool decodePlainFrame(const QByteArray &bytes, QJsonObject *out, QString *error = nullptr);

/// 12-byte GCM nonce from a 96-bit per-direction counter (big-endian).
QByteArray nonceForCounter(quint64 counter);
QByteArray frameAad(bool senderToReceiver);

// ---- File names and resume math ----------------------------------------
/// Returns a safe basename or an empty string when the name is unusable.
QString sanitizeFileName(const QString &name);
/// Mirrors FileTransferService::keepBothName: a.txt -> a (2).txt.
QString keepBothName(const QString &dir, const QString &name);
QString partFileName(const QString &name);
QString partFilePath(const QString &dir, const QString &name);
/// Clamp the existing .tender-part size to a valid resume offset.
quint64 resolveResumeOffset(quint64 partSize, quint64 fileSize);
quint64 freeDiskBytes(const QString &dir);
bool isFat32Volume(const QString &dir);

// ---- Send window flow control ------------------------------------------
struct ChunkRange {
    quint64 offset = 0;
    quint32 length = 0;
};

class ChunkWindow
{
public:
    ChunkWindow(quint64 fileSize, quint64 startOffset, quint32 chunkSize = kMaxChunkBytes,
                int window = kSendWindow, int maxRetransmits = kMaxRetransmits,
                qint64 ackTimeoutMs = kChunkAckTimeoutMs);

    /// New chunks to send, filling the window starting at sendOffset.
    QVector<ChunkRange> takeSendable(qint64 nowMs);
    /// Receiver ACK: nextOffset must not exceed what was sent; duplicate or
    /// older ACKs are accepted and ignored. Returns false on protocol error.
    bool applyAck(quint64 nextOffset, qint64 nowMs = 0);
    /// Chunks whose ACK timed out. `fatal` is set when retransmits are spent.
    QVector<ChunkRange> pollTimeouts(qint64 nowMs, bool *fatal = nullptr);
    bool done() const { return m_ackOffset >= m_fileSize; }
    quint64 ackOffset() const { return m_ackOffset; }
    quint64 sentOffset() const { return m_sendOffset; }
    quint64 fileSize() const { return m_fileSize; }
    int inFlight() const { return m_pending.size(); }
    int totalSentChunks() const { return m_totalSentChunks; }

private:
    struct Pending {
        quint64 offset = 0;
        quint32 length = 0;
        qint64 sentAtMs = 0;
        int attempts = 0;
    };
    quint64 m_fileSize = 0;
    quint64 m_ackOffset = 0;
    quint64 m_sendOffset = 0;
    quint32 m_chunkSize = kMaxChunkBytes;
    int m_window = kSendWindow;
    int m_maxRetransmits = kMaxRetransmits;
    qint64 m_ackTimeoutMs = kChunkAckTimeoutMs;
    QVector<Pending> m_pending;
    int m_totalSentChunks = 0;
};

// ---- Session state machine ---------------------------------------------
enum class SessionPhase {
    Idle,
    Handshaking,
    SasPending,
    OfferPending,
    Transferring,
    Completing,
    Done,
    Failed,
    Cancelled,
};

bool canTransition(SessionPhase from, SessionPhase to);
QString phaseName(SessionPhase phase);

} // namespace NearbyProtocol
