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

void appendUpdateLog(const QString &line)
{
    QFile f(QDir(QDir::tempPath()).filePath(QStringLiteral("TenderUpdate-apply.log")));
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        f.write((QDateTime::currentDateTime().toString(Qt::ISODate) + QLatin1Char(' ') + line
                 + QLatin1Char('\n'))
                    .toUtf8());
}

bool waitProcessExit(qint64 pid, int timeoutMs)
{
    if (pid <= 0)
        return true;
#ifdef Q_OS_WIN
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid));
    if (!h)
        return true;
    const DWORD w = WaitForSingleObject(h, DWORD(timeoutMs));
    CloseHandle(h);
    return w == WAIT_OBJECT_0 || w == WAIT_ABANDONED;
#else
    Q_UNUSED(timeoutMs);
    return true;
#endif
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
        qint64 assetSize = 0;
        QString fallbackName;
        QString fallbackUrl;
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
            if (name.contains(QStringLiteral("win64"), Qt::CaseInsensitive)) {
                assetName = name;
                assetUrl = url;
                assetSize = size;
                break;
            }
            if (fallbackName.isEmpty()) {
                fallbackName = name;
                fallbackUrl = url;
                fallbackSize = size;
            }
        }
        if (assetUrl.isEmpty()) {
            assetName = fallbackName;
            assetUrl = fallbackUrl;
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
    m_autoTimer = new QTimer(this);
    m_autoTimer->setSingleShot(true);
    connect(m_autoTimer, &QTimer::timeout, this, &UpdateService::maybeAutoCheck);
    m_autoTimer->start(6000);
}

UpdateService::~UpdateService()
{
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
    m_downloadRetriedDirect = false;
    startDownloadRequest(true);
}

void UpdateService::startDownloadRequest(bool allowProxy)
{
    QFile::remove(m_partPath);
    m_file = new QFile(m_partPath, this);
    if (!m_file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString errText = m_file->errorString();
        delete m_file;
        m_file = nullptr;
        m_downloading = false;
        m_error = QStringLiteral("无法写入更新文件：%1").arg(errText);
        m_status = QStringLiteral("下载失败");
        emit changed();
        return;
    }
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
    req.setTransferTimeout(30000);
    QNetworkReply *reply = m_nam->get(req);
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
        if (m_file)
            m_file->write(reply->readAll());
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (!m_downloading)
            return;
        const qint64 denom = total > 0 ? total : m_latest.assetSize;
        if (denom <= 0)
            return;
        const qint64 pct64 = qBound<qint64>(qint64(0), received * 100 / denom, qint64(100));
        const int pct = int(pct64);
        if (pct != m_progress) {
            m_progress = pct;
            emit changed();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { onDownloadFinished(reply); });
}

void UpdateService::cancelDownload()
{
    if (!m_downloading)
        return;
    m_cancelled = true;
    if (m_reply)
        m_reply->abort();
}

void UpdateService::onDownloadFinished(QNetworkReply *reply)
{
    m_reply = nullptr;
    reply->deleteLater();
    if (m_file) {
        m_file->write(reply->readAll());
        m_file->flush();
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    const QNetworkReply::NetworkError netErr = reply->error();
    const QString netErrText = reply->errorString();
    const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int status = statusAttr.isValid() ? statusAttr.toInt() : 0;
    if (m_cancelled) {
        m_downloading = false;
        QFile::remove(m_partPath);
        m_status = QStringLiteral("已取消下载");
        m_progress = 0;
        m_cancelled = false;
        emit changed();
        return;
    }
    const bool failed = netErr != QNetworkReply::NoError || status >= 400;
    if (failed && m_downloadUsingProxy && !m_downloadRetriedDirect
        && (netErr != QNetworkReply::NoError || status == 403 || status == 429)) {
        m_downloadRetriedDirect = true;
        QFile::remove(m_partPath);
        startDownloadRequest(false);
        return;
    }
    m_downloading = false;
    if (failed) {
        QFile::remove(m_partPath);
        m_progress = 0;
        m_error = QStringLiteral("下载更新失败：%1")
                       .arg(status >= 400 ? QStringLiteral("HTTP %1").arg(status) : netErrText);
        m_status = QStringLiteral("下载失败");
        emit changed();
        return;
    }
    QFile::remove(m_zipPath);
    if (!QFile::rename(m_partPath, m_zipPath)) {
        QFile::remove(m_partPath);
        m_progress = 0;
        m_error = QStringLiteral("无法保存更新压缩包");
        m_status = QStringLiteral("下载失败");
        emit changed();
        return;
    }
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
        emit changed();
        return;
    }
    m_extractProc = new QProcess(this);
    connect(m_extractProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus exitStatus) {
                m_extractProc->deleteLater();
                m_extractProc = nullptr;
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
                    emit changed();
                    return;
                }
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
        emit changed();
        return;
    }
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

int UpdateService::applyUpdate(const QString &sourceDir, const QString &targetDir, qint64 oldPid,
                               bool noRestart, QString *error)
{
    auto fail = [&](const QString &msg) {
        if (error)
            *error = msg;
        appendUpdateLog(QStringLiteral("FAIL %1").arg(msg));
        return 1;
    };
    const QString src = QDir::cleanPath(QDir::fromNativeSeparators(sourceDir));
    const QString dst = QDir::cleanPath(QDir::fromNativeSeparators(targetDir));
    if (src.isEmpty() || dst.isEmpty())
        return fail(QStringLiteral("参数无效"));
    if (src.compare(dst, Qt::CaseInsensitive) == 0)
        return fail(QStringLiteral("更新源与目标目录相同"));
    const QString srcExe = QDir(src).filePath(QStringLiteral("Tender.exe"));
    if (!QFileInfo::exists(srcExe))
        return fail(QStringLiteral("更新源中缺少 Tender.exe: %1").arg(srcExe));
    appendUpdateLog(QStringLiteral("apply source=%1 target=%2 oldPid=%3").arg(src, dst).arg(oldPid));
    if (!waitProcessExit(oldPid, 15000))
        return fail(QStringLiteral("旧进程未在 15 秒内退出"));
    if (!QDir().mkpath(dst))
        return fail(QStringLiteral("无法创建目标目录: %1").arg(dst));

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
        return fail(QStringLiteral("更新源中缺少 Tender.exe"));

    auto copyOne = [&](const QString &file) -> bool {
        const QString out = QDir(dst).filePath(srcDir.relativeFilePath(file));
        QDir().mkpath(QFileInfo(out).absolutePath());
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
    for (const QString &file : regularFiles) {
        if (!copyOne(file))
            return fail(QStringLiteral("复制失败: %1").arg(srcDir.relativeFilePath(file)));
    }
    if (!copyOne(exeFile))
        return fail(QStringLiteral("复制 Tender.exe 失败"));

    const QByteArray srcHash = fileSha256(srcExe);
    const QString dstExe = QDir(dst).filePath(QStringLiteral("Tender.exe"));
    const QByteArray dstHash = fileSha256(dstExe);
    if (srcHash.isEmpty() || srcHash != dstHash)
        return fail(QStringLiteral("Tender.exe 校验失败"));
    appendUpdateLog(QStringLiteral("copy ok sha256=%1").arg(QString::fromLatin1(srcHash.toHex())));
    if (!noRestart) {
        if (!QProcess::startDetached(dstExe, {}, dst))
            return fail(QStringLiteral("无法启动新版本"));
        appendUpdateLog(QStringLiteral("restarted %1").arg(dstExe));
    }
    if (error)
        error->clear();
    return 0;
}
