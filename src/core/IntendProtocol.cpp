#include "core/IntendProtocol.h"

#include <QRegularExpression>

namespace IntendProtocol {

bool isValidSid(const QString &sid)
{
    if (sid.isEmpty() || sid.size() > 64)
        return false;
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{1,64}$"));
    return re.match(sid).hasMatch();
}

bool isValidTicketId(const QString &id)
{
    if (id.size() != kTicketIdLength)
        return false;
    static const QRegularExpression re(QStringLiteral("^[0-9a-fA-F]{16}$"));
    return re.match(id).hasMatch();
}

bool isPhonePeerId(const QString &peerDeviceId)
{
    return peerDeviceId.startsWith(QStringLiteral("phone:"));
}

QString defaultPhoneName()
{
    return QString::fromUtf8(kDefaultPhoneName);
}

} // namespace IntendProtocol
