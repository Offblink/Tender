#include "core/UpdateService.h"

#include "core/Settings.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

constexpr int kMaxProxyDownloadRetries = 3;
constexpr int kMaxDirectDownloadRetries = 2;
constexpr int kRetryBaseDelayMs = 1000;
constexpr int kWaitOldProcessExitMs = 60000;

QUrl updateApiUrl()
{
    const QString env = qEnvironmentVariable("TENDER_UPDATE_API_URL").trimmed();
    if (!env.isEmpty())
        return QUrl(env);
    return QUrl(QStringLiteral("https://api.github.com/repos/Offblink/Tender/releases?per_page=20"));
}

// Mirror AwayAgent::configureProxyFromRegistry: use the system proxy written in
// the registry (Clash etc.), but never proxy loopback endpoints.
QNetworkProxy proxyForUrl(const QUrl &url)
{
    const QString host = url.host().toLower();
    if (host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1")
        || host == QLatin1String("::1"))
        return QNetworkProxy(QNetworkProxy::NoProxy);
    QNetworkProxy proxy(QNetworkProxy::NoProxy);
    QSettings reg(
        QStringLiteral(
            "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings"),
        QSettings::NativeFormat);
    if (reg.value(QStringLiteral("ProxyEnable"), 0).toInt() == 0)
        return proxy;
    const QString server = reg.value(QStringLiteral("ProxyServer")).toString().trimmed();
    if (server.isEmpty())
        return proxy;
    QString hostPort = server;
    for (const QString &part : server.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        if (part.startsWith(QStringLiteral("https="), Qt::CaseInsensitive)) {
            hostPort = part.mid(6);
            break;
        }
        if (part.startsWith(QStringLiteral("http="), Qt::CaseInsensitive))
            hostPort = part.mid(5);
    }
    hostPort.remove(QStringLiteral("http://"), Qt::CaseInsensitive);
    hostPort.remove(QStringLiteral("https://"), Qt::CaseInsensitive);
    const int colon = hostPort.lastIndexOf(QLatin1Char(':'));
    if (colon <= 0)
        return proxy;
    bool ok = false;
    const int port = hostPort.mid(colon + 1).toInt(&ok);
    if (!ok || port <= 0)
        return proxy;
    return QNetworkProxy(QNetworkProxy::HttpProxy, hostPort.left(colon), quint16(port));
}

struct ParsedVersion {
    QList<int> nums;
    QString pre;
};

ParsedVersion parseVersion(QString raw)
{
    raw = raw.trimmed();
    if (raw.startsWith(QLatin1Char('v')) || raw.startsWith(QLatin1Char('V')))
        raw.remove(0, 1);
    ParsedVersion out;
    int dash = raw.indexOf(QLatin1Char('-'));
    QString core = dash >= 0 ? raw.left(dash) : raw;
    out.pre = dash >= 0 ? raw.mid(dash + 1) : QString();
    const int plus = out.pre.indexOf(QLatin1Char('+'));
    if (plus >= 0)
        out.pre = out.pre.left(plus);
    const int corePlus = core.indexOf(QLatin1Char('+'));
    if (corePlus >= 0)
        core = core.left(corePlus);
    for (const QString &part : core.split(QLatin1Char('.'), Qt::SkipEmptyParts))
        out.nums.append(part.toInt());
    while (out.nums.size() < 3)
        out.nums.append(0);
    return out;
}

QString sanitizeToken(const QString &raw)
{
    QString out;
    for (const QChar c : raw) {
        if (c.isLetterOrNumber() || c == QLatin1Char('.') || c == QLatin1Char('-')
            || c == QLatin1Char('_'))
            out.append(c);
    }
    return out.isEmpty() ? QStringLiteral("latest") : out.left(64);
}

QString updateLogPath()
{
    return QDir(Settings::configDir())
        .filePath(QStringLiteral("logs/update.log"));
}

void appendUpdateLog(const QString &line)
{
    const QString path = updateLogPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        f.write((QDateTime::currentDateTime().toString(Qt::ISODate) + QLatin1Char(' ') + line
                 + QLatin1Char('\n'))
                    .toUtf8());
}

bool parseContentRange(const QByteArray &value, qint64 *start, qint64 *total)
{
    const QByteArray v = value.trimmed();
    if (!v.startsWith("bytes "))
        return false;
    const QByteArray rest = v.mid(6);
    const int dash = rest.indexOf('-');
    if (dash <= 0)
        return false;
    bool ok = false;
    const qint64 begin = rest.left(dash).trimmed().toLongLong(&ok);
    if (!ok)
        return false;
    if (start)
        *start = begin;
    if (total) {
        *total = -1;
        const int slash = rest.indexOf('/');
        if (slash > dash) {
            const QByteArray totalText = rest.mid(slash + 1).trimmed();
            if (totalText != "*") {
                bool totalOk = false;
                const qint64 parsed = totalText.toLongLong(&totalOk);
                if (totalOk)
                    *total = parsed;
            }
        }
    }
    return true;
}

QString proxyDescription(const QNetworkProxy &proxy)
{
    if (proxy.type() == QNetworkProxy::NoProxy)
        return QStringLiteral("direct");
    return QStringLiteral("%1://%2:%3")
        .arg(proxy.type() == QNetworkProxy::HttpProxy ? QStringLiteral("http")
                                                      : QStringLiteral("proxy"))
        .arg(proxy.hostName())
        .arg(proxy.port());
}

QString updateFailedPath()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("logs/update-failed.txt"));
}

void writeUpdateFailed(const QString &message)
{
    const QString path = updateFailedPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        f.write((QDateTime::currentDateTime().toString(Qt::ISODate) + QLatin1Char(' ') + message
                 + QLatin1Char('\n'))
                    .toUtf8());
}

// Returns the stored failure message (timestamp stripped) without deleting the
// file; the file is cleared when a later check/install succeeds.
QString readUpdateFailed()
{
    QFile f(updateFailedPath());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    const QString text = QString::fromUtf8(f.readAll()).trimmed();
    if (text.isEmpty())
        return QString();
    const int sp = text.indexOf(QLatin1Char(' '));
    return sp > 0 ? text.mid(sp + 1).trimmed() : text;
}

void clearUpdateFailed()
{
    QFile::remove(updateFailedPath());
}

// Root TenderUpdate-<tag> temp directory containing sourceDir, or empty.
QString updateTempRootFor(const QString &sourceDir)
{
    const QDir tmp(QDir::tempPath());
    const QString rel = tmp.relativeFilePath(QDir::cleanPath(QDir::fromNativeSeparators(sourceDir)));
    if (rel.isEmpty() || rel.startsWith(QStringLiteral("..")) || QDir::isAbsolutePath(rel))
        return QString();
    const QString first = rel.section(QLatin1Char('/'), 0, 0);
    if (!first.startsWith(QStringLiteral("TenderUpdate-"), Qt::CaseInsensitive))
        return QString();
    return QDir::cleanPath(tmp.filePath(first));
}

QByteArray fileSha256(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QByteArray();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f))
        return QByteArray();
    return hash.result();
}

} // namespace

int UpdateService::compareVersions(const QString &a, const QString &b)
{
    const ParsedVersion pa = parseVersion(a);
    const ParsedVersion pb = parseVersion(b);
    const int count = qMax(pa.nums.size(), pb.nums.size());
    for (int i = 0; i < count; ++i) {
        const int x = i < pa.nums.size() ? pa.nums.at(i) : 0;
        const int y = i < pb.nums.size() ? pb.nums.at(i) : 0;
        if (x != y)
            return x < y ? -1 : 1;
    }
    if (pa.pre.isEmpty() && pb.pre.isEmpty())
        return 0;
    if (pa.pre.isEmpty())
        return 1;
    if (pb.pre.isEmpty())
        return -1;
    const QStringList sa = pa.pre.split(QLatin1Char('.'));
    const QStringList sb = pb.pre.split(QLatin1Char('.'));
    const int n = qMax(sa.size(), sb.size());
    for (int i = 0; i < n; ++i) {
        if (i >= sa.size())
            return -1;
        if (i >= sb.size())
            return 1;
        bool xNum = false;
        bool yNum = false;
        const int xi = sa.at(i).toInt(&xNum);
        const int yi = sb.at(i).toInt(&yNum);
        if (xNum && yNum) {
            if (xi != yi)
                return xi < yi ? -1 : 1;
            continue;
        }
        if (xNum != yNum)
            return xNum ? -1 : 1;
        const int cmp = QString::compare(sa.at(i), sb.at(i), Qt::CaseInsensitive);
        if (cmp != 0)
            return cmp < 0 ? -1 : 1;
    }
    return 0;
}

bool UpdateService::pickRelease(const QByteArray &json, const QString &currentVersion,
                                ReleaseInfo *out, bool *updateAvailable, QString *error)
{
    auto fail = [&](const QString &msg) {
        if (error)
            *error = msg;
        return false;
    };
    if (error)
        error->clear();
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return fail(QStringLiteral("解析发布信息失败：%1").arg(parseError.errorString()));
    QJsonArray releases;
    if (doc.isArray())
        releases = doc.array();
    else if (doc.isObject())
        releases.append(doc.object());
    else
        return fail(QStringLiteral("发布信息格式无效"));

    ReleaseInfo best;
    bool haveBest = false;
    for (const QJsonValue &value : releases) {
        const QJsonObject rel = value.toObject();
        if (rel.value(QStringLiteral("draft")).toBool(false))
            continue;
        const QString tag = rel.value(QStringLiteral("tag_name")).toString().trimmed();
        if (tag.isEmpty())
            continue;
        QString assetName;
        QString assetUrl;
        QString assetDigest;
        qint64 assetSize = 0;
        QString fallbackName;
        QString fallbackUrl;
        QString fallbackDigest;
        qint64 fallbackSize = 0;
        const QJsonArray assets = rel.value(QStringLiteral("assets")).toArray();
        for (const QJsonValue &av : assets) {
            const QJsonObject asset = av.toObject();
            const QString name = asset.value(QStringLiteral("name")).toString();
            const QString url = asset.value(QStringLiteral("browser_download_url")).toString();
            if (name.isEmpty() || url.isEmpty())
                continue;
            if (!name.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
                continue;
            const qint64 size = qint64(asset.value(QStringLiteral("size")).toDouble(0));
            const QString digest =
                asset.value(QStringLiteral("digest")).toString().trimmed();
            if (name.contains(QStringLiteral("win64"), Qt::CaseInsensitive)) {
                assetName = name;
                assetUrl = url;
                assetDigest = digest;
                assetSize = size;
                break;
            }
            if (fallbackName.isEmpty()) {
                fallbackName = name;
                fallbackUrl = url;
                fallbackDigest = digest;
                fallbackSize = size;
            }
        }
        if (assetUrl.isEmpty()) {
            assetName = fallbackName;
            assetUrl = fallbackUrl;
            assetDigest = fallbackDigest;
            assetSize = fallbackSize;
        }
        if (assetUrl.isEmpty())
            continue;
        if (!haveBest || compareVersions(tag, best.tag) > 0) {
            best.tag = tag;
            best.name = rel.value(QStringLiteral("name")).toString();
            best.notes = rel.value(QStringLiteral("body")).toString().trimmed();
            best.htmlUrl = rel.value(QStringLiteral("html_url")).toString();
            best.assetName = assetName;
            best.assetUrl = assetUrl;
            best.assetDigest = assetDigest;
            best.assetSize = assetSize;
            haveBest = true;
        }
    }
    if (!haveBest)
        return fail(QStringLiteral("没有找到带 Windows 压缩包的发布版本"));
    if (out)
        *out = best;
    if (updateAvailable)
        *updateAvailable = compareVersions(best.tag, currentVersion) > 0;
    return true;
}

UpdateService::UpdateService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_nam = new QNetworkAccessManager(this);
    m_status = QStringLiteral("尚未检查更新");
    const QString previousFailure = readUpdateFailed();
    if (!previousFailure.isEmpty()) {
        m_status = QStringLiteral("上次更新失败");
        m_error = QStringLiteral("上次更新失败：%1").arg(previousFailure);
        appendUpdateLog(QStringLiteral("previousFailure %1").arg(previousFailure));
    }
    cleanupStaleUpdateDirs(QCoreApplication::applicationDirPath());
    m_autoTimer = new QTimer(this);
    m_autoTimer->setSingleShot(true);
    connect(m_autoTimer, &QTimer::timeout, this, &UpdateService::maybeAutoCheck);
    m_autoTimer->start(6000);
    m_retryTimer = new QTimer(this);
    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, [this]() {
        if (!m_downloading || m_cancelled)
            return;
        startDownloadRequest(m_pendingRetryProxy);
    });
}

UpdateService::~UpdateService()
{
    if (m_retryTimer)
        m_retryTimer->stop();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply = nullptr;
    }
    if (m_extractProc) {
        m_extractProc->disconnect(this);
        m_extractProc->kill();
        m_extractProc->waitForFinished(2000);
        m_extractProc = nullptr;
    }
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
}

bool UpdateService::autoCheck() const
{
    return m_settings ? m_settings->updateAutoCheck() : true;
}

void UpdateService::setAutoCheck(bool value)
{
    if (m_settings)
        m_settings->setUpdateAutoCheck(value);
    emit changed();
}

QString UpdateService::currentVersion() const
{
    return QCoreApplication::applicationVersion();
}

void UpdateService::maybeAutoCheck()
{
    if (!autoCheck() || m_checking || m_downloading || m_installing)
        return;
    QSettings ini(Settings::configFile(), QSettings::IniFormat);
    const qint64 last = ini.value(QStringLiteral("update.lastCheckMs"), qint64(0)).toLongLong();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (last > 0 && now - last < 20LL * 3600 * 1000)
        return;
    checkNow();
}

void UpdateService::startCheckRequest(bool allowProxy)
{
    const QUrl url = updateApiUrl();
    const QNetworkProxy proxy =
        allowProxy ? proxyForUrl(url) : QNetworkProxy(QNetworkProxy::NoProxy);
    m_checkUsingProxy = proxy.type() != QNetworkProxy::NoProxy;
    m_nam->setProxy(proxy);
    QNetworkRequest req(url);
    req.setRawHeader("Accept", QByteArrayLiteral("application/vnd.github+json"));
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("Tender/%1").arg(currentVersion()));
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_nam->get(req);
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { onCheckFinished(reply); });
}

void UpdateService::checkNow()
{
    if (m_checking || m_downloading || m_installing)
        return;
    m_checking = true;
    m_checkRetriedDirect = false;
    m_error.clear();
    m_status = QStringLiteral("正在检查更新…");
    emit changed();
    startCheckRequest(true);
}

void UpdateService::onCheckFinished(QNetworkReply *reply)
{
    m_reply = nullptr;
    reply->deleteLater();
    const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int status = statusAttr.isValid() ? statusAttr.toInt() : 0;
    const QByteArray body = reply->readAll();
    const QNetworkReply::NetworkError netErr = reply->error();
    const QString netErrText = reply->errorString();
    const bool failed = (netErr != QNetworkReply::NoError && status == 0) || status == 403
        || status == 429 || status >= 500;
    if (failed && m_checkUsingProxy && !m_checkRetriedDirect) {
        // Shared proxy egress IPs often hit GitHub API rate limits (403) or
        // reset; retry once without the system proxy before giving up.
        m_checkRetriedDirect = true;
        startCheckRequest(false);
        return;
    }
    m_checking = false;
    {
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("update.lastCheckMs"),
                     QDateTime::currentMSecsSinceEpoch());
        ini.sync();
    }
    if (netErr != QNetworkReply::NoError && status == 0) {
        m_error = QStringLiteral("检查更新失败：%1").arg(netErrText);
        m_status = QStringLiteral("检查更新失败");
        emit changed();
        return;
    }
    if (status != 200) {
        m_error = QStringLiteral("检查更新失败：GitHub 返回 HTTP %1").arg(status);
        if (status == 403 || status == 429)
            m_error += QStringLiteral("（可能触发 API 频率限制，请稍后再试）");
        m_status = QStringLiteral("检查更新失败");
        emit changed();
        return;
    }
    ReleaseInfo info;
    bool available = false;
    QString err;
    if (!pickRelease(body, currentVersion(), &info, &available, &err)) {
        m_error = err;
        m_status = QStringLiteral("检查更新失败");
        emit changed();
        return;
    }
    m_latest = info;
    m_available = available;
    m_error.clear();
    clearUpdateFailed();
    m_status = available
        ? QStringLiteral("发现新版本 %1（当前 %2）").arg(info.tag, currentVersion())
        : QStringLiteral("已是最新版本（%1）").arg(currentVersion());
    emit changed();
}

void UpdateService::installUpdate()
{
    if (!m_available || m_downloading || m_installing)
        return;
    if (m_latest.assetUrl.isEmpty()) {
        m_error = QStringLiteral("该发布没有可下载的 Windows 压缩包");
        m_status = QStringLiteral("无法更新");
        emit changed();
        return;
    }
    m_cancelled = false;
    m_downloading = true;
    m_progress = 0;
    m_error.clear();
    clearUpdateFailed();
    m_proxyRetryCount = 0;
    m_directRetryCount = 0;
    m_directFallbackUsed = false;
    m_resumeInvalid = false;
    m_resumeRestartAttempted = false;
    m_fatalDownloadError = false;
    m_fatalDownloadMessage.clear();
    m_requestedOffset = 0;
    m_remoteTotal = 0;
    if (m_retryTimer)
        m_retryTimer->stop();
    m_status = QStringLiteral("正在下载 %1…").arg(m_latest.assetName);
    emit changed();
    const QString base = QDir(QDir::tempPath()).filePath(
        QStringLiteral("TenderUpdate-%1").arg(sanitizeToken(m_latest.tag)));
    if (!QDir().mkpath(base)) {
        m_downloading = false;
        m_error = QStringLiteral("无法创建更新临时目录");
        m_status = QStringLiteral("下载失败");
        emit changed();
        return;
    }
    m_zipPath = QDir(base).filePath(m_latest.assetName.isEmpty()
                                        ? QStringLiteral("Tender-update.zip")
                                        : m_latest.assetName);
    m_partPath = m_zipPath + QStringLiteral(".part");
    appendUpdateLog(QStringLiteral("installStart tag=%1 asset=%2 size=%3 digest=%4 url=%5")
                        .arg(m_latest.tag, m_latest.assetName,
                             QString::number(m_latest.assetSize),
                             m_latest.assetDigest.isEmpty() ? QStringLiteral("none")
                                                            : m_latest.assetDigest,
                             m_latest.assetUrl));
    startDownloadRequest(true);
}

void UpdateService::startDownloadRequest(bool allowProxy)
{
    if (m_retryTimer)
        m_retryTimer->stop();
    QFileInfo partInfo(m_partPath);
    qint64 offset = partInfo.exists() ? partInfo.size() : 0;
    if (offset < 0)
        offset = 0;
    if (m_latest.assetSize > 0 && offset > m_latest.assetSize) {
        appendUpdateLog(QStringLiteral("partial larger than asset (%1 > %2); discarding")
                            .arg(offset)
                            .arg(m_latest.assetSize));
        QFile::remove(m_partPath);
        offset = 0;
    }
    m_requestedOffset = offset;
    m_resumeInvalid = false;
    m_fatalDownloadError = false;
    m_fatalDownloadMessage.clear();
    m_remoteTotal = 0;
    const QUrl url(m_latest.assetUrl);
    const QNetworkProxy proxy =
        allowProxy ? proxyForUrl(url) : QNetworkProxy(QNetworkProxy::NoProxy);
    m_downloadUsingProxy = proxy.type() != QNetworkProxy::NoProxy;
    m_nam->setProxy(proxy);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("Tender/%1").arg(currentVersion()));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    // Qt 6.8.3 over an HTTP proxy occasionally drops HTTP/2 asset streams;
    // HTTP/1.1 was stable in the issue repro. Keep downloads on HTTP/1.1.
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setTransferTimeout(30000);
    if (offset > 0)
        req.setRawHeader("Range",
                         QByteArrayLiteral("bytes=") + QByteArray::number(offset) + "-");
    m_attemptTimer.start();
    appendUpdateLog(QStringLiteral("downloadAttempt proxy=%1 url=%2 offset=%3 size=%4")
                        .arg(proxyDescription(proxy), m_latest.assetUrl)
                        .arg(offset)
                        .arg(m_latest.assetSize));
    if (offset > 0 && m_latest.assetSize > 0) {
        const int pct = int(
            qBound<qint64>(qint64(0), offset * 100 / m_latest.assetSize, qint64(100)));
        if (pct != m_progress) {
            m_progress = pct;
            emit changed();
        }
    }
    QNetworkReply *reply = m_nam->get(req);
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
        if (!m_downloading) {
            reply->readAll();
            return;
        }
        if (!ensureDownloadFile(reply)) {
            reply->readAll();
            return;
        }
        const QByteArray chunk = reply->readAll();
        if (chunk.isEmpty() || !m_file)
            return;
        if (m_file->write(chunk) != chunk.size()) {
            m_fatalDownloadError = true;
            m_fatalDownloadMessage =
                QStringLiteral("无法写入更新文件：%1").arg(m_file->errorString());
            appendUpdateLog(QStringLiteral("writeFailed %1").arg(m_fatalDownloadMessage));
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this,
            [this, reply](qint64 received, qint64 total) {
                if (!m_downloading)
                    return;
                const int status =
                    reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const qint64 base = status == 206 ? m_requestedOffset : 0;
                qint64 denom = 0;
                if (status == 206) {
                    if (m_remoteTotal > 0)
                        denom = m_remoteTotal;
                    else if (m_latest.assetSize > 0)
                        denom = m_latest.assetSize;
                    else if (total > 0)
                        denom = base + total;
                } else {
                    denom = total > 0 ? total : m_latest.assetSize;
                }
                if (denom <= 0)
                    return;
                const qint64 receivedTotal = base + received;
                const qint64 pct64 =
                    qBound<qint64>(qint64(0), receivedTotal * 100 / denom, qint64(100));
                const int pct = int(pct64);
                if (pct != m_progress) {
                    m_progress = pct;
                    emit changed();
                }
            });
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { onDownloadFinished(reply); });
}

bool UpdateService::ensureDownloadFile(QNetworkReply *reply)
{
    if (m_file)
        return true;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200 && status != 206)
        return false;
    qint64 offset = 0;
    QIODevice::OpenMode mode = QIODevice::WriteOnly | QIODevice::Truncate;
    if (status == 206) {
        qint64 start = -1;
        qint64 total = -1;
        const bool parsed = parseContentRange(reply->rawHeader("Content-Range"), &start, &total);
        const QFileInfo partInfo(m_partPath);
        if (!parsed || m_requestedOffset <= 0 || start != m_requestedOffset
            || !partInfo.exists() || partInfo.size() != m_requestedOffset) {
            appendUpdateLog(QStringLiteral("resumeInvalid requested=%1 contentRange=%2 parsed=%3 "
                                           "start=%4 exists=%5 partSize=%6")
                                .arg(m_requestedOffset)
                                .arg(QString::fromLatin1(reply->rawHeader("Content-Range")))
                                .arg(parsed)
                                .arg(start)
                                .arg(partInfo.exists())
                                .arg(partInfo.size()));
            m_resumeInvalid = true;
            if (!reply->isFinished())
                reply->abort();
            return false;
        }
        offset = m_requestedOffset;
        m_remoteTotal = total;
        mode = QIODevice::WriteOnly | QIODevice::Append;
    } else if (m_requestedOffset > 0) {
        appendUpdateLog(QStringLiteral("server ignored Range offset=%1; restarting from 0")
                            .arg(m_requestedOffset));
        m_progress = 0;
        emit changed();
    }
    m_file = new QFile(m_partPath, this);
    if (!m_file->open(mode)) {
        const QString errText = m_file->errorString();
        delete m_file;
        m_file = nullptr;
        m_fatalDownloadError = true;
        m_fatalDownloadMessage = QStringLiteral("无法写入更新文件：%1").arg(errText);
        appendUpdateLog(QStringLiteral("openFailed path=%1 err=%2").arg(m_partPath, errText));
        if (!reply->isFinished())
            reply->abort();
        return false;
    }
    return true;
}

void UpdateService::scheduleDownloadRetry(bool allowProxy, int delayMs, const QString &status)
{
    m_pendingRetryProxy = allowProxy;
    m_status = status;
    appendUpdateLog(QStringLiteral("retryScheduled delayMs=%1 allowProxy=%2 status=%3")
                        .arg(delayMs)
                        .arg(allowProxy ? 1 : 0)
                        .arg(status));
    emit changed();
    if (m_retryTimer)
        m_retryTimer->start(delayMs);
}

void UpdateService::failDownload(const QString &message)
{
    if (m_retryTimer)
        m_retryTimer->stop();
    m_downloading = false;
    m_installing = false;
    m_progress = 0;
    m_error = message;
    m_status = QStringLiteral("下载失败");
    appendUpdateLog(QStringLiteral("downloadFailed %1").arg(message));
    emit changed();
}

void UpdateService::cancelDownload()
{
    if (!m_downloading)
        return;
    m_cancelled = true;
    if (m_retryTimer)
        m_retryTimer->stop();
    if (m_reply) {
        m_reply->abort();
        return;
    }
    m_downloading = false;
    m_installing = false;
    QFile::remove(m_partPath);
    m_status = QStringLiteral("已取消下载");
    m_progress = 0;
    m_cancelled = false;
    appendUpdateLog(QStringLiteral("downloadCancelled (during retry backoff)"));
    emit changed();
}

void UpdateService::onDownloadFinished(QNetworkReply *reply)
{
    m_reply = nullptr;
    if (m_retryTimer)
        m_retryTimer->stop();
    const QNetworkReply::NetworkError netErr = reply->error();
    const QString netErrText = reply->errorString();
    const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int status = statusAttr.isValid() ? statusAttr.toInt() : 0;
    const qint64 elapsedMs = m_attemptTimer.isValid() ? m_attemptTimer.elapsed() : 0;
    if (m_cancelled) {
        reply->readAll();
        reply->deleteLater();
        if (m_file) {
            m_file->close();
            delete m_file;
            m_file = nullptr;
        }
        m_downloading = false;
        m_installing = false;
        QFile::remove(m_partPath);
        m_status = QStringLiteral("已取消下载");
        m_progress = 0;
        m_cancelled = false;
        appendUpdateLog(QStringLiteral("downloadCancelled"));
        emit changed();
        return;
    }
    const bool validStatus = status == 200 || status == 206;
    if (validStatus && !m_fatalDownloadError && !m_resumeInvalid)
        ensureDownloadFile(reply);
    if (validStatus && m_file && !m_fatalDownloadError && !m_resumeInvalid) {
        const QByteArray tail = reply->readAll();
        if (!tail.isEmpty() && m_file->write(tail) != tail.size()) {
            m_fatalDownloadError = true;
            m_fatalDownloadMessage =
                QStringLiteral("无法写入更新文件：%1").arg(m_file->errorString());
            appendUpdateLog(QStringLiteral("writeFailed %1").arg(m_fatalDownloadMessage));
        }
    } else {
        reply->readAll();
    }
    qint64 fileSize = 0;
    if (m_file) {
        m_file->flush();
        fileSize = m_file->size();
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    appendUpdateLog(QStringLiteral("attemptFinished proxy=%1 status=%2 err=%3(%4) fileBytes=%5 "
                                   "requestedOffset=%6 elapsedMs=%7")
                        .arg(m_downloadUsingProxy ? QStringLiteral("proxy")
                                                  : QStringLiteral("direct"))
                        .arg(status)
                        .arg(int(netErr))
                        .arg(netErrText)
                        .arg(fileSize)
                        .arg(m_requestedOffset)
                        .arg(elapsedMs));
    reply->deleteLater();
    if (m_fatalDownloadError) {
        failDownload(m_fatalDownloadMessage);
        return;
    }
    if (m_resumeInvalid) {
        if (!m_resumeRestartAttempted) {
            m_resumeRestartAttempted = true;
            QFile::remove(m_partPath);
            appendUpdateLog(QStringLiteral("resumeInvalid; restarting full download"));
            m_status = QStringLiteral("续传校验失败，正在重新下载…");
            emit changed();
            startDownloadRequest(m_downloadUsingProxy);
            return;
        }
        failDownload(QStringLiteral("下载更新失败：续传校验失败"));
        return;
    }
    if (status == 416 && m_requestedOffset > 0 && !m_resumeRestartAttempted) {
        m_resumeRestartAttempted = true;
        QFile::remove(m_partPath);
        appendUpdateLog(QStringLiteral("http416 offset=%1; restarting full download")
                            .arg(m_requestedOffset));
        m_status = QStringLiteral("正在重新下载…");
        emit changed();
        startDownloadRequest(m_downloadUsingProxy);
        return;
    }
    bool incomplete = false;
    bool failed = netErr != QNetworkReply::NoError || !validStatus;
    QString failureDetail;
    if (status >= 400)
        failureDetail = QStringLiteral("HTTP %1").arg(status);
    else if (netErr != QNetworkReply::NoError)
        failureDetail = netErrText;
    else if (!validStatus)
        failureDetail = QStringLiteral("HTTP %1").arg(status);
    if (!failed && m_latest.assetSize > 0 && fileSize != m_latest.assetSize) {
        incomplete = true;
        failed = true;
        failureDetail =
            QStringLiteral("数据不完整（%1/%2 字节）").arg(fileSize).arg(m_latest.assetSize);
        appendUpdateLog(QStringLiteral("sizeMismatch got=%1 expected=%2")
                            .arg(fileSize)
                            .arg(m_latest.assetSize));
    }
    if (failed) {
        const bool retryable = netErr != QNetworkReply::NoError || incomplete || status == 403
            || status == 408 || status == 429 || status >= 500;
        if (!retryable) {
            failDownload(QStringLiteral("下载更新失败：%1").arg(failureDetail));
            return;
        }
        if (m_downloadUsingProxy) {
            if (m_proxyRetryCount < kMaxProxyDownloadRetries) {
                ++m_proxyRetryCount;
                const int delayMs = kRetryBaseDelayMs << (m_proxyRetryCount - 1);
                appendUpdateLog(QStringLiteral("proxyFail detail=%1 retry=%2/%3 delayMs=%4")
                                    .arg(failureDetail)
                                    .arg(m_proxyRetryCount)
                                    .arg(kMaxProxyDownloadRetries)
                                    .arg(delayMs));
                scheduleDownloadRetry(
                    true, delayMs,
                    QStringLiteral("代理连接中断，%1 秒后重试（%2/%3）…")
                        .arg(delayMs / 1000)
                        .arg(m_proxyRetryCount)
                        .arg(kMaxProxyDownloadRetries));
                return;
            }
            if (!m_directFallbackUsed) {
                m_directFallbackUsed = true;
                appendUpdateLog(
                    QStringLiteral("proxyRetriesExhausted detail=%1; falling back to direct")
                        .arg(failureDetail));
                scheduleDownloadRetry(false, 800, QStringLiteral("代理重试失败，正在直连重试…"));
                return;
            }
        } else if (m_directRetryCount < kMaxDirectDownloadRetries) {
            ++m_directRetryCount;
            const int delayMs = kRetryBaseDelayMs << (m_directRetryCount - 1);
            appendUpdateLog(QStringLiteral("directFail detail=%1 retry=%2/%3 delayMs=%4")
                                .arg(failureDetail)
                                .arg(m_directRetryCount)
                                .arg(kMaxDirectDownloadRetries)
                                .arg(delayMs));
            scheduleDownloadRetry(false, delayMs,
                                  QStringLiteral("下载中断，%1 秒后重试（%2/%3）…")
                                      .arg(delayMs / 1000)
                                      .arg(m_directRetryCount)
                                      .arg(kMaxDirectDownloadRetries));
            return;
        }
        failDownload(QStringLiteral("下载更新失败：%1").arg(failureDetail));
        return;
    }
    appendUpdateLog(QStringLiteral("downloadComplete file=%1 bytes=%2 elapsedMs=%3")
                        .arg(m_zipPath)
                        .arg(fileSize)
                        .arg(elapsedMs));
    QFile::remove(m_zipPath);
    if (!QFile::rename(m_partPath, m_zipPath)) {
        failDownload(QStringLiteral("无法保存更新压缩包"));
        return;
    }
    const QString digest = m_latest.assetDigest.trimmed();
    if (digest.startsWith(QStringLiteral("sha256:"), Qt::CaseInsensitive)) {
        const QString expectedHex = digest.mid(7).trimmed().toLower();
        const QString gotHex = QString::fromLatin1(fileSha256(m_zipPath).toHex());
        if (!expectedHex.isEmpty()
            && (gotHex.isEmpty() || gotHex.compare(expectedHex, Qt::CaseInsensitive) != 0)) {
            appendUpdateLog(QStringLiteral("digestMismatch expected=%1 got=%2")
                                .arg(expectedHex, gotHex));
            QFile::remove(m_zipPath);
            const QString tempRoot = updateTempRootFor(m_zipPath);
            if (!tempRoot.isEmpty())
                QDir(tempRoot).removeRecursively();
            failDownload(QStringLiteral("更新包校验失败（SHA-256 不匹配）"));
            return;
        }
        appendUpdateLog(QStringLiteral("digestOk sha256=%1").arg(expectedHex));
    } else {
        appendUpdateLog(QStringLiteral("digestSkipped (release has no sha256 digest)"));
    }
    m_downloading = false;
    m_progress = 100;
    m_installing = true;
    m_status = QStringLiteral("正在解压更新…");
    emit changed();
    m_extractDir = QDir(QFileInfo(m_zipPath).absolutePath()).filePath(QStringLiteral("extracted"));
    QDir(m_extractDir).removeRecursively();
    QDir().mkpath(m_extractDir);
    QString tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
    if (tar.isEmpty()) {
        const QString sysTar = QDir(qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows")))
                                   .filePath(QStringLiteral("System32/tar.exe"));
        if (QFileInfo::exists(sysTar))
            tar = sysTar;
    }
    if (tar.isEmpty()) {
        m_installing = false;
        m_error = QStringLiteral("找不到 tar.exe，无法解压更新包");
        m_status = QStringLiteral("更新失败");
        appendUpdateLog(QStringLiteral("extractFailed tar not found"));
        emit changed();
        return;
    }
    appendUpdateLog(QStringLiteral("extractStart tar=%1 zip=%2 dir=%3")
                        .arg(tar, m_zipPath, m_extractDir));
    m_extractProc = new QProcess(this);
    connect(m_extractProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus exitStatus) {
                m_extractProc->deleteLater();
                m_extractProc = nullptr;
                appendUpdateLog(QStringLiteral("extractFinished exit=%1 status=%2")
                                    .arg(code)
                                    .arg(int(exitStatus)));
                if (m_cancelled) {
                    m_installing = false;
                    m_status = QStringLiteral("已取消更新");
                    m_cancelled = false;
                    emit changed();
                    return;
                }
                if (exitStatus != QProcess::NormalExit || code != 0) {
                    m_installing = false;
                    m_error = QStringLiteral("解压更新包失败（tar exit %1）").arg(code);
                    m_status = QStringLiteral("更新失败");
                    emit changed();
                    return;
                }
                QString sourceDir;
                if (QFileInfo::exists(QDir(m_extractDir).filePath(QStringLiteral("dist/Tender.exe"))))
                    sourceDir = QDir(m_extractDir).filePath(QStringLiteral("dist"));
                else if (QFileInfo::exists(QDir(m_extractDir).filePath(QStringLiteral("Tender.exe"))))
                    sourceDir = m_extractDir;
                if (sourceDir.isEmpty()) {
                    m_installing = false;
                    m_error = QStringLiteral("更新包内容不完整：未找到 Tender.exe");
                    m_status = QStringLiteral("更新失败");
                    appendUpdateLog(QStringLiteral("extractFailed missing Tender.exe"));
                    emit changed();
                    return;
                }
                appendUpdateLog(QStringLiteral("extractReady source=%1").arg(sourceDir));
                launchApply(sourceDir);
            });
    m_extractProc->start(tar, {QStringLiteral("-xf"), m_zipPath, QStringLiteral("-C"), m_extractDir});
}

void UpdateService::launchApply(const QString &sourceDir)
{
    const QString newExe = QDir(sourceDir).filePath(QStringLiteral("Tender.exe"));
    const QString targetDir = QFileInfo(QCoreApplication::applicationFilePath()).absolutePath();
    const QStringList args = {QStringLiteral("--update-apply"), targetDir,
                              QStringLiteral("--update-old-pid"),
                              QString::number(QCoreApplication::applicationPid())};
    if (!QProcess::startDetached(newExe, args, sourceDir)) {
        m_installing = false;
        m_error = QStringLiteral("无法启动更新程序");
        m_status = QStringLiteral("更新失败");
        appendUpdateLog(QStringLiteral("launchApplyFailed exe=%1 source=%2")
                            .arg(newExe, sourceDir));
        emit changed();
        return;
    }
    appendUpdateLog(QStringLiteral("launchApply exe=%1 source=%2 target=%3")
                        .arg(newExe, sourceDir, targetDir));
    m_status = QStringLiteral("正在重启并应用更新…");
    emit changed();
    emit restartRequested();
}

bool UpdateService::probeToFile(const QString &outFile)
{
    QVariantMap root;
    root.insert(QStringLiteral("ok"), false);
    root.insert(QStringLiteral("currentVersion"), QCoreApplication::applicationVersion());
    const QUrl url = updateApiUrl();

    struct ProbeOutcome {
        int status = 0;
        QByteArray body;
        QString error;
        bool usedProxy = false;
    };
    auto fetch = [&url](bool allowProxy) {
        ProbeOutcome out;
        QNetworkAccessManager nam;
        const QNetworkProxy proxy =
            allowProxy ? proxyForUrl(url) : QNetworkProxy(QNetworkProxy::NoProxy);
        out.usedProxy = proxy.type() != QNetworkProxy::NoProxy;
        nam.setProxy(proxy);
        QNetworkRequest req(url);
        req.setRawHeader("Accept", QByteArrayLiteral("application/vnd.github+json"));
        req.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Tender/%1").arg(QCoreApplication::applicationVersion()));
        req.setTransferTimeout(15000);
        QNetworkReply *reply = nam.get(req);
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        bool timedOut = false;
        QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
            timedOut = true;
            reply->abort();
        });
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        timer.start(16000);
        if (!reply->isFinished())
            loop.exec();
        const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        out.status = statusAttr.isValid() ? statusAttr.toInt() : 0;
        out.body = reply->readAll();
        if (timedOut)
            out.error = QStringLiteral("检查更新超时");
        else if (reply->error() != QNetworkReply::NoError && out.status == 0)
            out.error = QStringLiteral("检查更新失败：%1").arg(reply->errorString());
        else if (out.status != 200)
            out.error = QStringLiteral("GitHub 返回 HTTP %1").arg(out.status);
        reply->deleteLater();
        return out;
    };

    ProbeOutcome outcome = fetch(true);
    if (outcome.usedProxy && outcome.status != 200)
        outcome = fetch(false);
    QString err = outcome.error;
    if (err.isEmpty() && outcome.status == 200) {
        ReleaseInfo info;
        bool available = false;
        if (pickRelease(outcome.body, QCoreApplication::applicationVersion(), &info, &available,
                        &err)) {
            root.insert(QStringLiteral("ok"), true);
            root.insert(QStringLiteral("updateAvailable"), available);
            root.insert(QStringLiteral("latestTag"), info.tag);
            root.insert(QStringLiteral("latestName"), info.name);
            root.insert(QStringLiteral("assetName"), info.assetName);
            root.insert(QStringLiteral("assetDigest"), info.assetDigest);
            root.insert(QStringLiteral("assetSize"), info.assetSize);
            root.insert(QStringLiteral("assetUrl"), info.assetUrl);
            root.insert(QStringLiteral("htmlUrl"), info.htmlUrl);
        }
    }
    if (!err.isEmpty())
        root.insert(QStringLiteral("error"), err);
    if (outFile.isEmpty())
        return root.value(QStringLiteral("ok")).toBool();
    QFile f(outFile);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    f.write(QJsonDocument(QJsonObject::fromVariantMap(root)).toJson(QJsonDocument::Indented));
    return root.value(QStringLiteral("ok")).toBool();
}

bool UpdateService::stopOldProcess(qint64 pid, const QString &expectedExe, int timeoutMs,
                                   QString *error)
{
    if (error)
        error->clear();
    if (pid <= 0)
        return true;
#ifdef Q_OS_WIN
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE,
                           FALSE, DWORD(pid));
    bool canQuery = h != nullptr;
    if (!h) {
        const DWORD firstError = GetLastError();
        if (firstError == ERROR_ACCESS_DENIED) {
            // Protected/elevated old instance: we can still wait for it, but we
            // cannot verify its image path and must never force-kill it.
            h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid));
            canQuery = false;
        }
        if (!h)
            return true; // already exited
    }
    const QString expected = QDir::cleanPath(QDir::fromNativeSeparators(expectedExe));
    auto imagePath = [&]() -> QString {
        if (!canQuery)
            return QString();
        wchar_t buf[4096];
        DWORD size = DWORD(sizeof(buf) / sizeof(buf[0]));
        if (!QueryFullProcessImageNameW(h, 0, buf, &size))
            return QString();
        return QDir::cleanPath(
            QDir::fromNativeSeparators(QString::fromWCharArray(buf, int(size))));
    };
    const QString initialImage = imagePath();
    if (!initialImage.isEmpty() && initialImage.compare(expected, Qt::CaseInsensitive) != 0) {
        appendUpdateLog(QStringLiteral("oldPidReused pid=%1 image=%2 expected=%3")
                            .arg(pid)
                            .arg(initialImage, expected));
        CloseHandle(h);
        return true;
    }
    QElapsedTimer timer;
    timer.start();
    int nextLogAt = 5000;
    for (;;) {
        const qint64 remaining = qint64(timeoutMs) - timer.elapsed();
        const DWORD slice = remaining > 0 ? DWORD(qMin<qint64>(remaining, 5000)) : 0;
        const DWORD waited = WaitForSingleObject(h, slice);
        if (waited == WAIT_OBJECT_0 || waited == WAIT_ABANDONED) {
            appendUpdateLog(QStringLiteral("oldProcessExited pid=%1 waitedMs=%2")
                                .arg(pid)
                                .arg(timer.elapsed()));
            CloseHandle(h);
            return true;
        }
        if (timer.elapsed() >= timeoutMs)
            break;
        if (timer.elapsed() >= nextLogAt) {
            appendUpdateLog(QStringLiteral("waitOldPid pid=%1 waitedMs=%2 timeoutMs=%3")
                                .arg(pid)
                                .arg(timer.elapsed())
                                .arg(timeoutMs));
            nextLogAt = int(timer.elapsed()) + 5000;
        }
    }
    const QString image = imagePath();
    if (image.isEmpty()) {
        appendUpdateLog(QStringLiteral("oldPidTimeoutUnverified pid=%1 waitedMs=%2")
                            .arg(pid)
                            .arg(timer.elapsed()));
        if (error)
            *error = QStringLiteral("无法校验旧进程路径，未强制结束");
        CloseHandle(h);
        return false;
    }
    if (image.compare(expected, Qt::CaseInsensitive) != 0) {
        appendUpdateLog(QStringLiteral("oldPidReused pid=%1 image=%2 expected=%3")
                            .arg(pid)
                            .arg(image, expected));
        CloseHandle(h);
        return true;
    }
    appendUpdateLog(QStringLiteral("terminateOldPid pid=%1 image=%2 waitedMs=%3")
                        .arg(pid)
                        .arg(image)
                        .arg(timer.elapsed()));
    if (!TerminateProcess(h, 1)) {
        const DWORD e = GetLastError();
        appendUpdateLog(QStringLiteral("terminateOldPidFailed pid=%1 err=%2").arg(pid).arg(e));
        if (error)
            *error = QStringLiteral("强制结束旧进程失败（错误 %1）").arg(e);
        CloseHandle(h);
        return false;
    }
    const DWORD afterKill = WaitForSingleObject(h, 5000);
    CloseHandle(h);
    if (afterKill != WAIT_OBJECT_0 && afterKill != WAIT_ABANDONED) {
        if (error)
            *error = QStringLiteral("强制结束后旧进程仍未退出");
        return false;
    }
    appendUpdateLog(QStringLiteral("terminateOldPid ok pid=%1 waitedMs=%2")
                        .arg(pid)
                        .arg(timer.elapsed()));
    return true;
#else
    Q_UNUSED(expectedExe);
    Q_UNUSED(timeoutMs);
    return true;
#endif
}

void UpdateService::cleanupStaleUpdateDirs(const QString &keepDir)
{
    const QDir tmp(QDir::tempPath());
    const QString keep = QDir::cleanPath(QDir::fromNativeSeparators(keepDir));
    const QDateTime cutoff = QDateTime::currentDateTimeUtc().addSecs(-3600);
    const QStringList dirs =
        tmp.entryList({QStringLiteral("TenderUpdate-*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : dirs) {
        const QString full = QDir::cleanPath(tmp.filePath(name));
        if (!keep.isEmpty()
            && (keep.compare(full, Qt::CaseInsensitive) == 0
                || keep.startsWith(full + QLatin1Char('/'), Qt::CaseInsensitive)))
            continue;
        const QDateTime modified = QFileInfo(full).lastModified().toUTC();
        if (!modified.isValid() || modified > cutoff)
            continue;
        if (QDir(full).removeRecursively())
            appendUpdateLog(QStringLiteral("cleanedStaleTemp %1").arg(full));
    }
}

int UpdateService::applyUpdate(const QString &sourceDir, const QString &targetDir, qint64 oldPid,
                               bool noRestart, QString *error)
{
    const QString src = QDir::cleanPath(QDir::fromNativeSeparators(sourceDir));
    const QString dst = QDir::cleanPath(QDir::fromNativeSeparators(targetDir));
    const QString dstExe = dst.isEmpty() ? QString()
                                         : QDir(dst).filePath(QStringLiteral("Tender.exe"));
    const QString srcTempRoot = updateTempRootFor(src);
    QString backupDir;

    auto finishFailure = [&](const QString &msg, bool oldStateUsable) -> int {
        if (error)
            *error = msg;
        QString note = msg;
        if (!backupDir.isEmpty())
            QDir(backupDir).removeRecursively();
        if (!noRestart && oldStateUsable && QFileInfo::exists(dstExe)) {
            if (QProcess::startDetached(dstExe, {}, dst)) {
                note += QStringLiteral("（已恢复旧版本并重新启动）");
                appendUpdateLog(QStringLiteral("restartedOld %1").arg(dstExe));
            } else {
                note += QStringLiteral("（重启旧版本失败）");
                appendUpdateLog(QStringLiteral("restartOldFailed %1").arg(dstExe));
            }
        }
        appendUpdateLog(QStringLiteral("FAIL %1").arg(msg));
        writeUpdateFailed(note);
        if (!srcTempRoot.isEmpty())
            QDir(srcTempRoot).removeRecursively();
        return 1;
    };

    if (src.isEmpty() || dst.isEmpty())
        return finishFailure(QStringLiteral("参数无效"), false);
    if (src.compare(dst, Qt::CaseInsensitive) == 0)
        return finishFailure(QStringLiteral("更新源与目标目录相同"), false);
    const QString srcExe = QDir(src).filePath(QStringLiteral("Tender.exe"));
    if (!QFileInfo::exists(srcExe))
        return finishFailure(QStringLiteral("更新源中缺少 Tender.exe: %1").arg(srcExe), true);
    appendUpdateLog(QStringLiteral("apply source=%1 target=%2 oldPid=%3").arg(src, dst).arg(oldPid));
    QString waitError;
    if (!stopOldProcess(oldPid, dstExe, kWaitOldProcessExitMs, &waitError)) {
        return finishFailure(QStringLiteral("旧进程未在 %1 秒内退出：%2")
                                 .arg(kWaitOldProcessExitMs / 1000)
                                 .arg(waitError),
                             false);
    }
    if (!QDir().mkpath(dst))
        return finishFailure(QStringLiteral("无法创建目标目录: %1").arg(dst), true);

    QDir srcDir(src);
    QStringList regularFiles;
    QString exeFile;
    QDirIterator it(src, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        if (srcDir.relativeFilePath(file).compare(QStringLiteral("Tender.exe"), Qt::CaseInsensitive)
            == 0)
            exeFile = file;
        else
            regularFiles.append(file);
    }
    if (exeFile.isEmpty())
        return finishFailure(QStringLiteral("更新源中缺少 Tender.exe"), true);

    QStringList relativePaths;
    for (const QString &file : regularFiles)
        relativePaths.append(srcDir.relativeFilePath(file));
    relativePaths.append(srcDir.relativeFilePath(exeFile));

    // Back up every destination file that will be replaced so a failed copy or
    // verification can roll back to the previous version.
    backupDir = QDir(QDir::tempPath()).filePath(
        QStringLiteral("TenderUpdate-backup-%1").arg(QCoreApplication::applicationPid()));
    QDir(backupDir).removeRecursively();
    if (!QDir().mkpath(backupDir))
        return finishFailure(QStringLiteral("无法创建更新备份目录"), true);
    QStringList backedUp;
    QStringList newFiles;
    for (const QString &rel : relativePaths) {
        const QString target = QDir(dst).filePath(rel);
        const QFileInfo tf(target);
        if (tf.exists() && tf.isFile()) {
            const QString bk = QDir(backupDir).filePath(rel);
            if (!QDir().mkpath(QFileInfo(bk).absolutePath()) || !QFile::copy(target, bk))
                return finishFailure(QStringLiteral("备份旧文件失败: %1").arg(rel), true);
            backedUp.append(rel);
        } else {
            newFiles.append(rel);
        }
    }
    appendUpdateLog(QStringLiteral("backup done dir=%1 replaced=%2 new=%3")
                        .arg(backupDir)
                        .arg(backedUp.size())
                        .arg(newFiles.size()));

    auto copyOne = [&](const QString &file) -> bool {
        const QString out = QDir(dst).filePath(srcDir.relativeFilePath(file));
        if (!QDir().mkpath(QFileInfo(out).absolutePath()))
            return false;
        for (int attempt = 0; attempt < 50; ++attempt) {
            if (QFile::exists(out) && !QFile::remove(out)) {
                QThread::msleep(150);
                continue;
            }
            if (QFile::copy(file, out))
                return true;
            QThread::msleep(150);
        }
        return false;
    };
    bool rollbackOk = true;
    auto rollback = [&]() {
        rollbackOk = true;
        for (const QString &rel : backedUp) {
            const QString bk = QDir(backupDir).filePath(rel);
            const QString target = QDir(dst).filePath(rel);
            if (QFile::exists(target) && !QFile::remove(target)) {
                rollbackOk = false;
                appendUpdateLog(QStringLiteral("rollbackRemoveFailed %1").arg(target));
                continue;
            }
            if (!QFile::copy(bk, target)) {
                rollbackOk = false;
                appendUpdateLog(QStringLiteral("rollbackCopyFailed %1").arg(target));
            }
        }
        for (const QString &rel : newFiles) {
            const QString target = QDir(dst).filePath(rel);
            if (QFile::exists(target) && !QFile::remove(target)) {
                rollbackOk = false;
                appendUpdateLog(QStringLiteral("rollbackNewRemoveFailed %1").arg(target));
            }
        }
        appendUpdateLog(QStringLiteral("rollback %1 restored=%2 removedNew=%3")
                            .arg(rollbackOk ? QStringLiteral("ok") : QStringLiteral("FAILED"))
                            .arg(backedUp.size())
                            .arg(newFiles.size()));
        return rollbackOk;
    };
    auto failCopy = [&](const QString &msg) -> int {
        const bool ok = rollback();
        return finishFailure(msg, ok);
    };

    for (const QString &rel : relativePaths) {
        const QString file = QDir(src).filePath(rel);
        if (!copyOne(file))
            return failCopy(QStringLiteral("复制失败: %1").arg(rel));
        const QByteArray want = fileSha256(file);
        const QByteArray got = fileSha256(QDir(dst).filePath(rel));
        if (want.isEmpty() || got != want)
            return failCopy(QStringLiteral("文件校验失败: %1").arg(rel));
    }

    const QByteArray srcHash = fileSha256(srcExe);
    const QByteArray dstHash = fileSha256(dstExe);
    if (srcHash.isEmpty() || srcHash != dstHash)
        return failCopy(QStringLiteral("Tender.exe 校验失败"));
    appendUpdateLog(QStringLiteral("copy ok sha256=%1").arg(QString::fromLatin1(srcHash.toHex())));
    QDir(backupDir).removeRecursively();
    backupDir.clear();
    clearUpdateFailed();
    if (!noRestart) {
        if (!QProcess::startDetached(dstExe, {}, dst)) {
            const QString msg = QStringLiteral("更新已应用但无法启动新版本");
            if (error)
                *error = msg;
            appendUpdateLog(QStringLiteral("FAIL %1").arg(msg));
            writeUpdateFailed(msg);
            if (!srcTempRoot.isEmpty())
                QDir(srcTempRoot).removeRecursively();
            return 1;
        }
        appendUpdateLog(QStringLiteral("restarted %1").arg(dstExe));
    }
    if (!srcTempRoot.isEmpty())
        QDir(srcTempRoot).removeRecursively();
    if (error)
        error->clear();
    return 0;
}
