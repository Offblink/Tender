#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

/// Constants and pure helpers for the InTend phone bridge (see docs/SPEC-INTEND.md).
/// The phone talks HTTP/1.1 to IntendHttpServer on a fixed LAN port; it is not
/// an Away (TCP 47656 / UDP 47657) or Nearby (TCP 47654) peer.
namespace IntendProtocol {

inline constexpr quint16 kPort = 47658;
inline constexpr quint32 kUploadPartMin = 4u * 1024u * 1024u;
inline constexpr quint32 kUploadMaxWindow = 16u * 1024u * 1024u;
inline constexpr int kTicketTtlHours = 24;
inline constexpr qint64 kEventsTapeGraceMs = 60 * 1000;
inline constexpr qint64 kUploadSessionTtlMs = 30 * 60 * 1000;
inline constexpr qint64 kPartTtlMs = 7LL * 24 * 3600 * 1000;
inline constexpr int kMaxJsonBody = 64 * 1024;
inline constexpr int kMaxUploadWindows = 4;
inline constexpr int kMaxTickets = 200;
inline constexpr int kMaxDirectDownloads = 4;
inline constexpr int kMaxMessageChars = 8000;
inline constexpr int kMaxRequestChars = 4000;
inline constexpr int kMaxPeerChars = 128;
inline constexpr int kTicketIdLength = 16;
inline constexpr const char *kPhoneDeviceId = "phone:owner";
inline constexpr const char *kDefaultPhoneName = "我的手机";
inline constexpr const char *kFirewallRuleName = "Tender InTend";
inline constexpr const char *kAuditFileName = "inten-audit.jsonl";
inline constexpr const char *kConfigFileName = "inten.json";
inline constexpr const char *kTicketsFileName = "inten-tickets.json";
inline constexpr const char *kPartsDirName = ".intend-parts";

/// Upload session id: [A-Za-z0-9_-]{1,64}.
bool isValidSid(const QString &sid);
/// 16 hex chars (reuses Away id shape).
bool isValidTicketId(const QString &id);
bool isPhonePeerId(const QString &peerDeviceId);
QString defaultPhoneName();

} // namespace IntendProtocol
