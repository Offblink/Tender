#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class QJsonObject;
class Settings;

/// Locates the current city with the whereami approach (Wi-Fi BSSIDs ->
/// Apple WLoc -> median coordinate -> Nominatim reverse geocode) and fetches
/// weather from 上知's source (t.weather.itboy.net, city codes from CITY_CODE).
class WeatherService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString city READ city NOTIFY weatherChanged)
    Q_PROPERTY(QString temp READ temp NOTIFY weatherChanged)
    Q_PROPERTY(QString type READ type NOTIFY weatherChanged)
    Q_PROPERTY(QString high READ high NOTIFY weatherChanged)
    Q_PROPERTY(QString low READ low NOTIFY weatherChanged)
    Q_PROPERTY(QString humidity READ humidity NOTIFY weatherChanged)
    Q_PROPERTY(QString wind READ wind NOTIFY weatherChanged)
    Q_PROPERTY(QString quality READ quality NOTIFY weatherChanged)
    Q_PROPERTY(QString pm25 READ pm25 NOTIFY weatherChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY weatherChanged)
    Q_PROPERTY(QString updated READ updated NOTIFY weatherChanged)
    Q_PROPERTY(QString source READ source NOTIFY weatherChanged)
    Q_PROPERTY(QString glyph READ glyph NOTIFY weatherChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY weatherChanged)
    Q_PROPERTY(bool hasData READ hasData NOTIFY weatherChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString message READ message NOTIFY weatherChanged)

public:
    explicit WeatherService(Settings *settings, QObject *parent = nullptr);
    ~WeatherService() override;

    void start();

    QString city() const { return m_city; }
    QString temp() const { return m_temp; }
    QString type() const { return m_type; }
    QString high() const { return m_high; }
    QString low() const { return m_low; }
    QString humidity() const { return m_humidity; }
    QString wind() const { return m_wind; }
    QString quality() const { return m_quality; }
    QString pm25() const { return m_pm25; }
    QString notice() const { return m_notice; }
    QString updated() const { return m_updated; }
    QString source() const { return m_source; }
    QString glyph() const { return m_glyph; }
    QString summary() const;
    bool hasData() const { return m_hasData; }
    bool loading() const { return m_loading; }
    QString message() const { return m_message; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setCityOverride(const QString &city);
    QString dumpJson() const;

signals:
    void weatherChanged();
    void loadingChanged();
    void refreshFinished(bool ok);

private:
    void setLoading(bool value);
    void beginLocation();
    void requestWloc(const QStringList &bssids);
    void requestGeocode(double lat, double lon, bool proxyEnabled);
    void requestWeather(const QString &code, const QString &source);
    void applyWeather(const QJsonObject &root, const QString &requestedCode, const QString &source);
    void finishWithError(const QString &message);

    Settings *m_settings = nullptr;
    QNetworkAccessManager *m_direct = nullptr;
    QNetworkAccessManager *m_geo = nullptr;
    QProcess *m_netsh = nullptr;
    QTimer m_refreshTimer;
    int m_generation = 0;

    bool m_loading = false;
    bool m_hasData = false;
    bool m_geoHasProxy = false;
    bool m_triedCache = false;
    QString m_city;
    QString m_temp;
    QString m_type;
    QString m_high;
    QString m_low;
    QString m_humidity;
    QString m_wind;
    QString m_quality;
    QString m_pm25;
    QString m_notice;
    QString m_updated;
    QString m_source;
    QString m_code;
    QString m_glyph;
    QString m_message;
};
