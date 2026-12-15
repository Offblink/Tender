#include "core/WeatherProtocol.h"

#include <QJsonValue>

#include <algorithm>
#include <cmath>

namespace weather {

namespace {

struct CityEntry {
    QString name;
    QString code;
};

const QList<CityEntry> &cityTable()
{
    // City dictionary mirrored from 上知 (shangzhi.pyw CITY_CODE).
    static const QList<CityEntry> table = {
    {QStringLiteral("北京"), QStringLiteral("101010100")}, {QStringLiteral("上海"), QStringLiteral("101020100")}, {QStringLiteral("天津"), QStringLiteral("101030100")},
    {QStringLiteral("重庆"), QStringLiteral("101040100")}, {QStringLiteral("哈尔滨"), QStringLiteral("101050101")}, {QStringLiteral("齐齐哈尔"), QStringLiteral("101050201")},
    {QStringLiteral("牡丹江"), QStringLiteral("101050301")}, {QStringLiteral("佳木斯"), QStringLiteral("101050401")}, {QStringLiteral("大庆"), QStringLiteral("101050901")},
    {QStringLiteral("长春"), QStringLiteral("101060101")}, {QStringLiteral("吉林"), QStringLiteral("101060201")}, {QStringLiteral("延吉"), QStringLiteral("101060301")},
    {QStringLiteral("沈阳"), QStringLiteral("101070101")}, {QStringLiteral("大连"), QStringLiteral("101070201")}, {QStringLiteral("鞍山"), QStringLiteral("101070301")},
    {QStringLiteral("呼和浩特"), QStringLiteral("101080101")}, {QStringLiteral("包头"), QStringLiteral("101080201")}, {QStringLiteral("鄂尔多斯"), QStringLiteral("101080701")},
    {QStringLiteral("石家庄"), QStringLiteral("101090101")}, {QStringLiteral("保定"), QStringLiteral("101090201")}, {QStringLiteral("唐山"), QStringLiteral("101090501")},
    {QStringLiteral("秦皇岛"), QStringLiteral("101091101")}, {QStringLiteral("邯郸"), QStringLiteral("101091001")}, {QStringLiteral("太原"), QStringLiteral("101100101")},
    {QStringLiteral("大同"), QStringLiteral("101100201")}, {QStringLiteral("西安"), QStringLiteral("101110101")}, {QStringLiteral("咸阳"), QStringLiteral("101110201")},
    {QStringLiteral("延安"), QStringLiteral("101110301")}, {QStringLiteral("济南"), QStringLiteral("101120101")}, {QStringLiteral("青岛"), QStringLiteral("101120201")},
    {QStringLiteral("淄博"), QStringLiteral("101120301")}, {QStringLiteral("烟台"), QStringLiteral("101120501")}, {QStringLiteral("潍坊"), QStringLiteral("101120601")},
    {QStringLiteral("威海"), QStringLiteral("101121301")}, {QStringLiteral("日照"), QStringLiteral("101121501")}, {QStringLiteral("临沂"), QStringLiteral("101120901")},
    {QStringLiteral("乌鲁木齐"), QStringLiteral("101130101")}, {QStringLiteral("克拉玛依"), QStringLiteral("101130201")}, {QStringLiteral("拉萨"), QStringLiteral("101140101")},
    {QStringLiteral("日喀则"), QStringLiteral("101140201")}, {QStringLiteral("西宁"), QStringLiteral("101150101")}, {QStringLiteral("兰州"), QStringLiteral("101160101")},
    {QStringLiteral("天水"), QStringLiteral("101160901")}, {QStringLiteral("敦煌"), QStringLiteral("101160801")}, {QStringLiteral("银川"), QStringLiteral("101170101")},
    {QStringLiteral("郑州"), QStringLiteral("101180101")}, {QStringLiteral("开封"), QStringLiteral("101180801")}, {QStringLiteral("洛阳"), QStringLiteral("101180901")},
    {QStringLiteral("安阳"), QStringLiteral("101180201")}, {QStringLiteral("南阳"), QStringLiteral("101180701")}, {QStringLiteral("南京"), QStringLiteral("101190101")},
    {QStringLiteral("苏州"), QStringLiteral("101190401")}, {QStringLiteral("无锡"), QStringLiteral("101190201")}, {QStringLiteral("常州"), QStringLiteral("101191101")},
    {QStringLiteral("徐州"), QStringLiteral("101190801")}, {QStringLiteral("南通"), QStringLiteral("101190501")}, {QStringLiteral("扬州"), QStringLiteral("101190601")},
    {QStringLiteral("镇江"), QStringLiteral("101190301")}, {QStringLiteral("盐城"), QStringLiteral("101190701")}, {QStringLiteral("连云港"), QStringLiteral("101191001")},
    {QStringLiteral("武汉"), QStringLiteral("101200101")}, {QStringLiteral("宜昌"), QStringLiteral("101200901")}, {QStringLiteral("襄阳"), QStringLiteral("101200201")},
    {QStringLiteral("荆州"), QStringLiteral("101200801")}, {QStringLiteral("十堰"), QStringLiteral("101201101")}, {QStringLiteral("杭州"), QStringLiteral("101210101")},
    {QStringLiteral("宁波"), QStringLiteral("101210401")}, {QStringLiteral("温州"), QStringLiteral("101210701")}, {QStringLiteral("嘉兴"), QStringLiteral("101210301")},
    {QStringLiteral("湖州"), QStringLiteral("101210201")}, {QStringLiteral("绍兴"), QStringLiteral("101210501")}, {QStringLiteral("金华"), QStringLiteral("101210901")},
    {QStringLiteral("舟山"), QStringLiteral("101211101")}, {QStringLiteral("台州"), QStringLiteral("101210601")}, {QStringLiteral("丽水"), QStringLiteral("101210801")},
    {QStringLiteral("合肥"), QStringLiteral("101220101")}, {QStringLiteral("芜湖"), QStringLiteral("101220301")}, {QStringLiteral("黄山"), QStringLiteral("101221001")},
    {QStringLiteral("福州"), QStringLiteral("101230101")}, {QStringLiteral("厦门"), QStringLiteral("101230201")}, {QStringLiteral("泉州"), QStringLiteral("101230501")},
    {QStringLiteral("漳州"), QStringLiteral("101230601")}, {QStringLiteral("龙岩"), QStringLiteral("101230701")}, {QStringLiteral("三明"), QStringLiteral("101230801")},
    {QStringLiteral("南平"), QStringLiteral("101230901")}, {QStringLiteral("南昌"), QStringLiteral("101240101")}, {QStringLiteral("九江"), QStringLiteral("101240201")},
    {QStringLiteral("景德镇"), QStringLiteral("101240801")}, {QStringLiteral("长沙"), QStringLiteral("101250101")}, {QStringLiteral("株洲"), QStringLiteral("101250301")},
    {QStringLiteral("湘潭"), QStringLiteral("101250201")}, {QStringLiteral("衡阳"), QStringLiteral("101250401")}, {QStringLiteral("岳阳"), QStringLiteral("101251001")},
    {QStringLiteral("张家界"), QStringLiteral("101251101")}, {QStringLiteral("凤凰"), QStringLiteral("101251401")}, {QStringLiteral("贵阳"), QStringLiteral("101260101")},
    {QStringLiteral("遵义"), QStringLiteral("101260201")}, {QStringLiteral("成都"), QStringLiteral("101270101")}, {QStringLiteral("绵阳"), QStringLiteral("101270401")},
    {QStringLiteral("乐山"), QStringLiteral("101271401")}, {QStringLiteral("泸州"), QStringLiteral("101271001")}, {QStringLiteral("宜宾"), QStringLiteral("101271101")},
    {QStringLiteral("南充"), QStringLiteral("101270501")}, {QStringLiteral("自贡"), QStringLiteral("101270301")}, {QStringLiteral("德阳"), QStringLiteral("101272001")},
    {QStringLiteral("眉山"), QStringLiteral("101271501")}, {QStringLiteral("广元"), QStringLiteral("101272101")}, {QStringLiteral("阿坝"), QStringLiteral("101271901")},
    {QStringLiteral("甘孜"), QStringLiteral("101271801")}, {QStringLiteral("凉山"), QStringLiteral("101271601")}, {QStringLiteral("西昌"), QStringLiteral("101271610")},
    {QStringLiteral("广州"), QStringLiteral("101280101")}, {QStringLiteral("深圳"), QStringLiteral("101280601")}, {QStringLiteral("珠海"), QStringLiteral("101280701")},
    {QStringLiteral("汕头"), QStringLiteral("101280501")}, {QStringLiteral("佛山"), QStringLiteral("101280801")}, {QStringLiteral("东莞"), QStringLiteral("101281601")},
    {QStringLiteral("中山"), QStringLiteral("101281701")}, {QStringLiteral("惠州"), QStringLiteral("101280301")}, {QStringLiteral("江门"), QStringLiteral("101281101")},
    {QStringLiteral("湛江"), QStringLiteral("101281001")}, {QStringLiteral("肇庆"), QStringLiteral("101280901")}, {QStringLiteral("清远"), QStringLiteral("101281301")},
    {QStringLiteral("潮州"), QStringLiteral("101281501")}, {QStringLiteral("揭阳"), QStringLiteral("101281901")}, {QStringLiteral("茂名"), QStringLiteral("101282001")},
    {QStringLiteral("韶关"), QStringLiteral("101280201")}, {QStringLiteral("梅州"), QStringLiteral("101280401")}, {QStringLiteral("南宁"), QStringLiteral("101300101")},
    {QStringLiteral("桂林"), QStringLiteral("101300501")}, {QStringLiteral("柳州"), QStringLiteral("101300301")}, {QStringLiteral("北海"), QStringLiteral("101301301")},
    {QStringLiteral("昆明"), QStringLiteral("101290101")}, {QStringLiteral("大理"), QStringLiteral("101290201")}, {QStringLiteral("丽江"), QStringLiteral("101291401")},
    {QStringLiteral("西双版纳"), QStringLiteral("101291601")}, {QStringLiteral("香格里拉"), QStringLiteral("101291301")}, {QStringLiteral("腾冲"), QStringLiteral("101290501")},
    {QStringLiteral("海口"), QStringLiteral("101310101")}, {QStringLiteral("三亚"), QStringLiteral("101310201")}, {QStringLiteral("香港"), QStringLiteral("101320101")},
    {QStringLiteral("澳门"), QStringLiteral("101330101")}, {QStringLiteral("台北"), QStringLiteral("101340101")}, {QStringLiteral("高雄"), QStringLiteral("101340201")},
    {QStringLiteral("台中"), QStringLiteral("101340401")}, {QStringLiteral("台南"), QStringLiteral("101340301")},
    };
    return table;
}

void appendVarint(QByteArray &out, quint64 value)
{
    while (value >= 0x80) {
        out.append(char((value & 0x7F) | 0x80));
        value >>= 7;
    }
    out.append(char(value));
}

void appendTag(QByteArray &out, int field, int wireType)
{
    appendVarint(out, quint64((field << 3) | wireType));
}

void appendBytesField(QByteArray &out, int field, const QByteArray &payload)
{
    appendTag(out, field, 2);
    appendVarint(out, quint64(payload.size()));
    out.append(payload);
}

bool readVarint(const QByteArray &data, int &pos, quint64 &value)
{
    value = 0;
    int shift = 0;
    while (pos < data.size() && shift < 64) {
        const quint8 byte = quint8(data.at(pos++));
        value |= quint64(byte & 0x7F) << shift;
        if ((byte & 0x80) == 0)
            return true;
        shift += 7;
    }
    return false;
}

bool skipField(const QByteArray &data, int &pos, int wireType)
{
    quint64 ignored = 0;
    switch (wireType) {
    case 0:
        return readVarint(data, pos, ignored);
    case 1:
        pos += 8;
        return pos <= data.size();
    case 2: {
        quint64 len = 0;
        if (!readVarint(data, pos, len))
            return false;
        if (len > quint64(data.size() - pos))
            return false;
        pos += int(len);
        return true;
    }
    case 5:
        pos += 4;
        return pos <= data.size();
    default:
        return false;
    }
}

} // namespace

QByteArray buildWlocRequest(const QStringList &bssids)
{
    QByteArray payload;
    for (const QString &raw : bssids) {
        const QByteArray bssid = raw.trimmed().toLower().toLatin1();
        if (bssid.size() != 17)
            continue;
        QByteArray device;
        appendBytesField(device, 1, bssid);
        appendBytesField(payload, 2, device);
    }
    // whereami sets both optional scalars to 0; protobuf still emits them.
    appendTag(payload, 3, 0);
    appendVarint(payload, 0);
    appendTag(payload, 4, 0);
    appendVarint(payload, 0);

    QByteArray envelope;
    envelope.append(char(0x00));
    envelope.append(char(0x01));
    envelope.append(QByteArray("\x00\x05" "en_US", 7));
    envelope.append(QByteArray("\x00\x13" "com.apple.locationd", 21));
    envelope.append(QByteArray("\x00\x0a" "8.1.12B411", 12));
    const quint32 version = 1;
    const quint32 length = quint32(payload.size());
    envelope.append(char((version >> 24) & 0xFF));
    envelope.append(char((version >> 16) & 0xFF));
    envelope.append(char((version >> 8) & 0xFF));
    envelope.append(char(version & 0xFF));
    envelope.append(char((length >> 24) & 0xFF));
    envelope.append(char((length >> 16) & 0xFF));
    envelope.append(char((length >> 8) & 0xFF));
    envelope.append(char(length & 0xFF));
    envelope.append(payload);
    return envelope;
}

QList<Coordinates> parseWlocResponse(const QByteArray &body)
{
    QList<Coordinates> results;
    const int start = body.size() > 10 ? 10 : 0;
    const QByteArray data = body.mid(start);
    int pos = 0;
    while (pos < data.size()) {
        quint64 tag = 0;
        if (!readVarint(data, pos, tag))
            break;
        const int field = int(tag >> 3);
        const int wireType = int(tag & 0x7);
        if (field == 2 && wireType == 2) {
            quint64 deviceLen = 0;
            if (!readVarint(data, pos, deviceLen) || deviceLen > quint64(data.size() - pos))
                break;
            const QByteArray device = data.mid(pos, int(deviceLen));
            pos += int(deviceLen);
            int dpos = 0;
            while (dpos < device.size()) {
                quint64 dtag = 0;
                if (!readVarint(device, dpos, dtag))
                    break;
                const int dfield = int(dtag >> 3);
                const int dwire = int(dtag & 0x7);
                if (dfield == 2 && dwire == 2) {
                    quint64 locLen = 0;
                    if (!readVarint(device, dpos, locLen) || locLen > quint64(device.size() - dpos))
                        break;
                    const QByteArray loc = device.mid(dpos, int(locLen));
                    dpos += int(locLen);
                    qint64 lat = 0;
                    qint64 lon = 0;
                    bool hasLat = false;
                    bool hasLon = false;
                    int lpos = 0;
                    while (lpos < loc.size()) {
                        quint64 ltag = 0;
                        if (!readVarint(loc, lpos, ltag))
                            break;
                        const int lfield = int(ltag >> 3);
                        const int lwire = int(ltag & 0x7);
                        if (lwire == 0) {
                            quint64 value = 0;
                            if (!readVarint(loc, lpos, value))
                                break;
                            if (lfield == 1) {
                                lat = qint64(value);
                                hasLat = true;
                            } else if (lfield == 2) {
                                lon = qint64(value);
                                hasLon = true;
                            }
                        } else if (!skipField(loc, lpos, lwire)) {
                            break;
                        }
                    }
                    if (hasLat && hasLon) {
                        const double la = double(lat) * 1e-8;
                        const double lo = double(lon) * 1e-8;
                        if (!(std::abs(la) < 1e-9 && std::abs(lo) < 1e-9)
                            && !(std::abs(la + 180.0) < 1e-9 && std::abs(lo + 180.0) < 1e-9)) {
                            results.push_back({la, lo});
                        }
                    }
                } else if (!skipField(device, dpos, dwire)) {
                    break;
                }
            }
        } else if (!skipField(data, pos, wireType)) {
            break;
        }
    }
    return results;
}

Coordinates medianCoordinates(const QList<Coordinates> &points)
{
    Coordinates out;
    if (points.isEmpty())
        return out;
    QList<double> lats;
    QList<double> lons;
    lats.reserve(points.size());
    lons.reserve(points.size());
    for (const Coordinates &p : points) {
        lats.push_back(p.latitude);
        lons.push_back(p.longitude);
    }
    std::sort(lats.begin(), lats.end());
    std::sort(lons.begin(), lons.end());
    const int n = lats.size();
    auto median = [n](const QList<double> &v) {
        return n % 2 ? v.at(n / 2) : (v.at(n / 2 - 1) + v.at(n / 2)) / 2.0;
    };
    out.latitude = median(lats);
    out.longitude = median(lons);
    return out;
}

QString cityCodeForText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return {};
    bool allDigits = trimmed.size() == 9;
    for (const QChar ch : trimmed) {
        if (!ch.isDigit()) {
            allDigits = false;
            break;
        }
    }
    if (allDigits)
        return trimmed;

    QString bestCode;
    int bestLen = 0;
    for (const CityEntry &entry : cityTable()) {
        if (entry.name.size() > bestLen && trimmed.contains(entry.name)) {
            bestCode = entry.code;
            bestLen = entry.name.size();
        }
    }
    return bestCode;
}

QString cityCodeForAddress(const QJsonObject &address, const QString &displayName)
{
    const QStringList keys = {QStringLiteral("city"), QStringLiteral("state"),
                              QStringLiteral("county"), QStringLiteral("town"),
                              QStringLiteral("village"), QStringLiteral("municipality")};
    for (const QString &key : keys) {
        const QString code = cityCodeForText(address.value(key).toString());
        if (!code.isEmpty())
            return code;
    }
    return cityCodeForText(displayName);
}

QString cityNameForCode(const QString &code)
{
    for (const CityEntry &entry : cityTable()) {
        if (entry.code == code)
            return entry.name;
    }
    return {};
}

QString glyphForType(const QString &type)
{
    if (type.contains(QStringLiteral("晴")))
        return QString(QChar(0xE706));
    return QString(QChar(0xE753));
}

} // namespace weather
