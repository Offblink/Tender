#include "core/WeatherService.h"

#include "core/Settings.h"
#include "core/WeatherProtocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

namespace {

QString jsonText(const QJsonValue &value)
{
    if (value.isString())
        return value.toString();
    if (value.isDouble())
        return QString::number(value.toDouble(), 'g', 10);
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    return {};
}

QString cleanTemperature(QString value)
{
    value.remove(QStringLiteral("高温 "));
    value.remove(QStringLiteral("低温 "));
    value.remove(QStringLiteral("℃"));
    value.remove(QChar(0x2103));
    return value.trimmed();
}

void configureProxyFromRegistry(QNetworkAccessManager *nam, bool *hasProxy)
{
    *hasProxy = false;
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings"),
                  QSettings::NativeFormat);
    if (reg.value(QStringLiteral("ProxyEnable"), 0).toInt() == 0)
        return;
    const QString server = reg.value(QStringLiteral("ProxyServer")).toString().trimmed();
    if (server.isEmpty())
        return;
    QString hostPort = server;
    for (const QString &part : server.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        if (part.startsWith(QStringLiteral("https="), Qt::CaseInsensitive)) {
            hostPort = part.mid(6);
            break;
        }
        if (part.startsWith(QStringLiteral("http="), Qt::CaseInsensitive)) {
            hostPort = part.mid(5);
        }
    }
    hostPort.remove(QStringLiteral("http://"), Qt::CaseInsensitive);
    hostPort.remove(QStringLiteral("https://"), Qt::CaseInsensitive);
    const int colon = hostPort.lastIndexOf(QLatin1Char(':'));
    if (colon <= 0)
        return;
    bool ok = false;
    const int port = hostPort.mid(colon + 1).toInt(&ok);
    if (!ok || port <= 0)
        return;
    nam->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, hostPort.left(colon), quint16(port)));
    *hasProxy = true;
}

QStringList scanBssidLines(const QString &text)
{
    QStringList bssids;
    QSet<QString> seen;
    static const QRegularExpression re(
        QStringLiteral("BSSID\\s+\\d+\\s*:\\s*([0-9a-fA-F]{2}(?::[0-9a-fA-F]{2}){5})"));
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const QString addr = it.next().captured(1).toLower();
        if (!seen.contains(addr)) {
            seen.insert(addr);
            bssids.push_back(addr);
        }
    }
    return bssids;
}

} // namespace

WeatherService::WeatherService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_direct = new QNetworkAccessManager(this);
    m_direct->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    m_geo = new QNetworkAccessManager(this);
    configureProxyFromRegistry(m_geo, &m_geoHasProxy);

    m_refreshTimer.setInterval(30 * 60 * 1000);
    connect(&m_refreshTimer, &QTimer::timeout, this, &WeatherService::refresh);
}

WeatherService::~WeatherService()
{
    if (m_netsh && m_netsh->state() != QProcess::NotRunning) {
        m_netsh->kill();
        m_netsh->waitForFinished(500);
    }
}

void WeatherService::start()
{
    m_refreshTimer.start();
    QTimer::singleShot(1200, this, &WeatherService::refresh);
}

QString WeatherService::summary() const
{
    if (m_hasData)
        return m_type + QStringLiteral(" ") + m_temp + QStringLiteral("°");
    if (m_loading)
        return QStringLiteral("定位中…");
    return QStringLiteral("--°");
}

void WeatherService::setLoading(bool value)
{
    if (m_loading == value)
        return;
    m_loading = value;
    emit loadingChanged();
    emit weatherChanged();
}

void WeatherService::refresh()
{
    if (m_loading)
        return;
    ++m_generation;
    m_triedCache = false;
    m_message.clear();
    emit weatherChanged();
    setLoading(true);

    const QString overrideCity = m_settings->weatherCity().trimmed();
    if (!overrideCity.isEmpty()) {
        const QString code = weather::cityCodeForText(overrideCity);
        if (!code.isEmpty()) {
            requestWeather(code, QStringLiteral("手动城市"));
            return;
        }
    }
    beginLocation();
}

void WeatherService::setCityOverride(const QString &city)
{
    const QString trimmed = city.trimmed();
    if (!trimmed.isEmpty() && weather::cityCodeForText(trimmed).isEmpty())
        return;
    if (m_settings)
        m_settings->setWeatherCity(trimmed);
    refresh();
}

void WeatherService::beginLocation()
{
    const int gen = m_generation;
    if (m_netsh) {
        m_netsh->disconnect(this);
        if (m_netsh->state() != QProcess::NotRunning)
            m_netsh->kill();
        m_netsh->deleteLater();
        m_netsh = nullptr;
    }
    m_netsh = new QProcess(this);
    m_netsh->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_netsh, &QProcess::finished, this, [this, gen](int exitCode, QProcess::ExitStatus) {
        if (gen != m_generation)
            return;
        const QString text = QString::fromLocal8Bit(m_netsh->readAll());
        m_netsh->deleteLater();
        m_netsh = nullptr;
        if (exitCode != 0 && text.isEmpty()) {
            finishWithError(QStringLiteral("扫描 Wi-Fi 失败"));
            return;
        }
        const QStringList bssids = scanBssidLines(text);
        if (bssids.isEmpty()) {
            finishWithError(QStringLiteral("未扫描到 Wi-Fi 热点"));
            return;
        }
        requestWloc(bssids);
    });
    connect(m_netsh, &QProcess::errorOccurred, this, [this, gen](QProcess::ProcessError err) {
        if (gen != m_generation || !m_netsh)
            return;
        if (err == QProcess::FailedToStart) {
            m_netsh->deleteLater();
            m_netsh = nullptr;
            finishWithError(QStringLiteral("无法启动 netsh 扫描 Wi-Fi"));
        }
    });
    QTimer::singleShot(8000, this, [this, gen]() {
        if (gen != m_generation || !m_netsh || m_netsh->state() == QProcess::NotRunning)
            return;
        m_netsh->kill();
    });
    m_netsh->start(QStringLiteral("netsh"),
                   {QStringLiteral("wlan"), QStringLiteral("show"),
                    QStringLiteral("networks"), QStringLiteral("mode=bssid")});
}

void WeatherService::requestWloc(const QStringList &bssids)
{
    const int gen = m_generation;
    QNetworkRequest req(QUrl(QStringLiteral("https://gs-loc-cn.apple.com/clls/wloc")));
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("locationd/1753.17 CFNetwork/889.9 Darwin/17.2.0"));
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader("Accept", "*/*");
    req.setTransferTimeout(12000);
    QNetworkReply *reply = m_direct->post(req, weather::buildWlocRequest(bssids));
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen]() {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            finishWithError(QStringLiteral("Apple 定位失败：%1").arg(reply->errorString()));
            return;
        }
        const QByteArray body = reply->readAll();
        const QList<weather::Coordinates> points = weather::parseWlocResponse(body);
        if (points.isEmpty()) {
            finishWithError(QStringLiteral("无法定位当前位置（当前 Wi-Fi 未收录）"));
            return;
        }
        const weather::Coordinates coord = weather::medianCoordinates(points);
        requestGeocode(coord.latitude, coord.longitude, m_geoHasProxy);
    });
}

void WeatherService::requestGeocode(double lat, double lon, bool proxyEnabled)
{
    const int gen = m_generation;
    QNetworkAccessManager *nam = proxyEnabled ? m_geo : m_direct;
    QUrl url(QStringLiteral("https://nominatim.openstreetmap.org/reverse"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("lat"), QString::number(lat, 'f', 6));
    query.addQueryItem(QStringLiteral("lon"), QString::number(lon, 'f', 6));
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    query.addQueryItem(QStringLiteral("accept-language"), QStringLiteral("zh"));
    url.setQuery(query);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Tender/0.1 (whereami)"));
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(12000);
    QNetworkReply *reply = nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, lat, lon, proxyEnabled]() {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            if (proxyEnabled) {
                requestGeocode(lat, lon, false);
                return;
            }
            finishWithError(QStringLiteral("逆地理编码失败"));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        const QJsonObject root = doc.object();
        const QString display = root.value(QStringLiteral("display_name")).toString();
        const QJsonObject address = root.value(QStringLiteral("address")).toObject();
        const QString code = weather::cityCodeForAddress(address, display);
        if (code.isEmpty()) {
            finishWithError(QStringLiteral("无法从位置匹配到城市"));
            return;
        }
        requestWeather(code, QStringLiteral("whereami 定位"));
    });
}

void WeatherService::finishWithError(const QString &message)
{
    if (m_hasData && m_settings) {
        // Keep showing the last good weather, but report the refresh failure.
        m_message = message;
        emit weatherChanged();
        setLoading(false);
        emit refreshFinished(false);
        return;
    }
    if (m_settings && !m_triedCache) {
        const QString last = m_settings->weatherLast();
        const int sep = last.indexOf(QLatin1Char('|'));
        if (sep > 0) {
            m_triedCache = true;
            requestWeather(last.left(sep), QStringLiteral("上次定位"));
            return;
        }
    }
    m_message = message;
    emit weatherChanged();
    setLoading(false);
    emit refreshFinished(false);
}

void WeatherService::requestWeather(const QString &code, const QString &source)
{
    const int gen = m_generation;
    const QUrl url(QStringLiteral("http://t.weather.itboy.net/api/weather/city/%1").arg(code));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0"));
    req.setTransferTimeout(12000);
    QNetworkReply *reply = m_direct->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, code, source]() {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            finishWithError(QStringLiteral("天气接口失败：%1").arg(reply->errorString()));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject()) {
            finishWithError(QStringLiteral("天气数据解析失败"));
            return;
        }
        const QJsonObject root = doc.object();
        if (root.value(QStringLiteral("status")).toInt() != 200) {
            finishWithError(QStringLiteral("天气数据状态异常"));
            return;
        }
        applyWeather(root, code, source);
    });
}

void WeatherService::applyWeather(const QJsonObject &root, const QString &requestedCode, const QString &source)
{
    const QJsonObject cityInfo = root.value(QStringLiteral("cityInfo")).toObject();
    const QJsonObject data = root.value(QStringLiteral("data")).toObject();
    const QJsonArray forecast = data.value(QStringLiteral("forecast")).toArray();
    const QJsonObject today = forecast.isEmpty() ? QJsonObject() : forecast.at(0).toObject();

    m_city = cityInfo.value(QStringLiteral("city")).toString();
    if (m_city.isEmpty())
        m_city = weather::cityNameForCode(requestedCode);
    m_temp = jsonText(data.value(QStringLiteral("wendu")));
    m_type = today.value(QStringLiteral("type")).toString(QStringLiteral("未知"));
    m_high = cleanTemperature(today.value(QStringLiteral("high")).toString());
    m_low = cleanTemperature(today.value(QStringLiteral("low")).toString());
    m_humidity = jsonText(data.value(QStringLiteral("shidu")));
    const QString windDir = today.value(QStringLiteral("fx")).toString();
    const QString windLevel = today.value(QStringLiteral("fl")).toString();
    m_wind = windLevel.isEmpty() ? windDir : (windDir + QStringLiteral(" ") + windLevel);
    m_quality = jsonText(data.value(QStringLiteral("quality")));
    m_pm25 = jsonText(data.value(QStringLiteral("pm25")));
    m_notice = today.value(QStringLiteral("notice")).toString();
    m_updated = cityInfo.value(QStringLiteral("updateTime")).toString();
    m_source = source;
    m_code = weather::cityCodeForText(requestedCode).isEmpty() ? requestedCode : weather::cityCodeForText(requestedCode);
    m_glyph = weather::glyphForType(m_type);
    m_hasData = !m_temp.isEmpty() && m_temp != QStringLiteral("--");
    m_message.clear();

    if (m_settings) {
        const QString shortName = weather::cityNameForCode(m_code);
        m_settings->setWeatherLast(m_code + QLatin1Char('|') + (shortName.isEmpty() ? m_city : shortName));
    }
    emit weatherChanged();
    setLoading(false);
    emit refreshFinished(true);
}

QString WeatherService::dumpJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("city"), m_city);
    o.insert(QStringLiteral("code"), m_code);
    o.insert(QStringLiteral("temp"), m_temp);
    o.insert(QStringLiteral("type"), m_type);
    o.insert(QStringLiteral("high"), m_high);
    o.insert(QStringLiteral("low"), m_low);
    o.insert(QStringLiteral("humidity"), m_humidity);
    o.insert(QStringLiteral("wind"), m_wind);
    o.insert(QStringLiteral("quality"), m_quality);
    o.insert(QStringLiteral("pm25"), m_pm25);
    o.insert(QStringLiteral("notice"), m_notice);
    o.insert(QStringLiteral("updated"), m_updated);
    o.insert(QStringLiteral("source"), m_source);
    o.insert(QStringLiteral("summary"), summary());
    o.insert(QStringLiteral("loading"), m_loading);
    o.insert(QStringLiteral("hasData"), m_hasData);
    o.insert(QStringLiteral("message"), m_message);
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented));
}
