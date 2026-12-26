#include "core/ModelDownloader.h"

#include "core/Settings.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace {

QNetworkProxy proxyFromRegistry()
{
    QSettings reg(
        QStringLiteral(
            "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings"),
        QSettings::NativeFormat);
    if (reg.value(QStringLiteral("ProxyEnable"), 0).toInt() == 0)
        return QNetworkProxy(QNetworkProxy::NoProxy);
    const QString server = reg.value(QStringLiteral("ProxyServer")).toString().trimmed();
    if (server.isEmpty())
        return QNetworkProxy(QNetworkProxy::NoProxy);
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
        return QNetworkProxy(QNetworkProxy::NoProxy);
    bool ok = false;
    const int port = hostPort.mid(colon + 1).toInt(&ok);
    if (!ok || port <= 0)
        return QNetworkProxy(QNetworkProxy::NoProxy);
    return QNetworkProxy(QNetworkProxy::HttpProxy, hostPort.left(colon), quint16(port));
}

bool removePath(const QString &path)
{
    QFileInfo info(path);
    if (!info.exists())
        return true;
    if (info.isDir())
        return QDir(path).removeRecursively();
    return QFile::remove(path);
}

} // namespace

qint64 ModelDownloadItem::weightBytes() const
{
    qint64 total = 0;
    for (const ModelFileExpectation &file : files) {
        if (file.size > 0)
            total += file.size;
    }
    return total;
}

namespace ModelCatalog {

const QString kYunetUrl =
    QStringLiteral("https://github.com/opencv/opencv_zoo/raw/main/models/"
                   "face_detection_yunet/face_detection_yunet_2023mar.onnx");
const QString kSfaceUrl =
    QStringLiteral("https://github.com/opencv/opencv_zoo/raw/main/models/"
                   "face_recognition_sface/face_recognition_sface_2021dec.onnx");
const QString kVoiceBaseUrl =
    QStringLiteral("https://github.com/k2-fsa/sherpa-onnx/releases/download");
const QString kVoiceSenseUrl =
    kVoiceBaseUrl + QStringLiteral("/asr-models/"
                   "sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2025-09-09.tar.bz2");
const QString kVoicePunctUrl =
    kVoiceBaseUrl + QStringLiteral("/punctuation-models/"
                   "sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8.tar.bz2");
const QString kVoiceVadUrl =
    kVoiceBaseUrl + QStringLiteral("/asr-models/silero_vad.onnx");

QString faceDir()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("face-models"));
}

QString voiceDir()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("models/voice"));
}

QList<ModelDownloadItem> faceItems()
{
    ModelDownloadItem yunet;
    yunet.label = QStringLiteral("人脸模型");
    yunet.tempName = QStringLiteral("face-yunet.onnx");
    yunet.urls = QStringList{kYunetUrl};
    yunet.files = {ModelFileExpectation{
        QStringLiteral("face_detection_yunet_2023mar.onnx"), QString(), 232589,
        QStringLiteral("8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4")}};

    ModelDownloadItem sface;
    sface.label = QStringLiteral("人脸模型");
    sface.tempName = QStringLiteral("face-sface.onnx");
    sface.urls = QStringList{kSfaceUrl};
    sface.files = {ModelFileExpectation{
        QStringLiteral("face_recognition_sface_2021dec.onnx"), QString(), 38696353,
        QStringLiteral("0ba9fbfa01b5270c96627c4ef784da859931e02f04419c829e83484087c34e79")}};

    return {yunet, sface};
}

QList<ModelDownloadItem> voiceItems()
{
    ModelDownloadItem sense;
    sense.label = QStringLiteral("语音模型");
    sense.tempName = QStringLiteral("sensevoice.tar.bz2");
    sense.urls = QStringList{kVoiceSenseUrl};
    sense.archive = true;
    sense.files = {
        ModelFileExpectation{
            QStringLiteral("sensevoice/model.int8.onnx"), QStringLiteral("model.int8.onnx"),
            237115547,
            QStringLiteral("12ca1a2ae7ecf3e0019ef2822307ee0b5cadc9196569e379b4c4026f8205276d")},
        ModelFileExpectation{
            QStringLiteral("sensevoice/tokens.txt"), QStringLiteral("tokens.txt"), 315894,
            QStringLiteral("f449eb28dc567533d7fa59be34e2abca8784f771850c78a47fb731a31429a1dc")},
    };

    ModelDownloadItem punct;
    punct.label = QStringLiteral("语音模型");
    punct.tempName = QStringLiteral("punct-ct-transformer.tar.bz2");
    punct.urls = QStringList{kVoicePunctUrl};
    punct.archive = true;
    punct.files = {ModelFileExpectation{
        QStringLiteral("punct/model.int8.onnx"), QStringLiteral("model.int8.onnx"), 75519198,
        QStringLiteral("65a3fb9f5ad7bfb96bf69e0dc4481df97f6ee60513c1d94ce981ba6effd524b1")}};

    ModelDownloadItem vad;
    vad.label = QStringLiteral("语音模型");
    vad.tempName = QStringLiteral("silero_vad.onnx");
    vad.urls = QStringList{kVoiceVadUrl};
    vad.files = {ModelFileExpectation{
        QStringLiteral("vad/silero_vad.onnx"), QString(), 643854,
        QStringLiteral("9e2449e1087496d8d4caba907f23e0bd3f78d91fa552479bb9c23ac09cbb1fd6")}};

    return {sense, punct, vad};
}

bool filePresent(const QString &dir, const ModelFileExpectation &file)
{
    const QString path = QDir(dir).filePath(file.relativePath);
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile())
        return false;
    if (file.size >= 0 && info.size() != file.size)
        return false;
    return true;
}

bool filesPresent(const QString &dir, const QList<ModelDownloadItem> &items, QString *errorOut)
{
    for (const ModelDownloadItem &item : items) {
        for (const ModelFileExpectation &file : item.files) {
            if (!filePresent(dir, file)) {
                if (errorOut)
                    *errorOut = QStringLiteral("缺少 %1").arg(file.relativePath);
                return false;
            }
        }
    }
    return true;
}

QStringList mirrorUrls(const QStringList &originals)
{
    static const char *const kMirrors[] = {
        "https://gh-proxy.com/",
        "https://ghfast.top/",
        "https://ghproxy.net/",
    };
    QStringList out;
    for (const QString &url : originals) {
        if (url.isEmpty())
            continue;
        out.append(url);
        if (url.startsWith(QStringLiteral("https://github.com/"), Qt::CaseInsensitive)
            || url.startsWith(QStringLiteral("https://raw.githubusercontent.com/"), Qt::CaseInsensitive)) {
            for (const char *mirror : kMirrors)
                out.append(QString::fromLatin1(mirror) + url);
        }
    }
    out.removeDuplicates();
    return out;
}

QString formatBytes(qint64 bytes)
{
    if (bytes < 0)
        return QStringLiteral("?");
    if (bytes < 1024LL * 1024LL)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 0);
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

} // namespace ModelCatalog

ModelDownloader::ModelDownloader(const QString &targetDir, const QList<ModelDownloadItem> &items,
                                 QObject *parent)
    : QObject(parent)
    , m_targetDir(QDir::cleanPath(targetDir))
    , m_items(items)
    , m_nam(new QNetworkAccessManager(this))
    , m_retryTimer(new QTimer(this))
{
    configureProxy();
    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, [this]() {
        if (active())
            downloadCurrentUrl();
    });
}

ModelDownloader::~ModelDownloader()
{
    m_cancelled = true;
    if (m_retryTimer)
        m_retryTimer->stop();
    cleanupReply();
    cleanupProcess();
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
}

bool ModelDownloader::active() const
{
    return m_state == QStringLiteral("downloading") || m_state == QStringLiteral("extracting")
        || m_state == QStringLiteral("verifying");
}

bool ModelDownloader::isComplete() const
{
    for (const ModelDownloadItem &item : m_items) {
        if (!itemComplete(item))
            return false;
    }
    return true;
}

bool ModelDownloader::itemComplete(const ModelDownloadItem &item) const
{
    for (const ModelFileExpectation &file : item.files) {
        if (!ModelCatalog::filePresent(m_targetDir, file))
            return false;
    }
    return true;
}

QString ModelDownloader::downloadDir() const
{
    return QDir(m_targetDir).filePath(QStringLiteral(".downloads"));
}

QString ModelDownloader::partPath(const ModelDownloadItem &item) const
{
    return QDir(downloadDir()).filePath(item.tempName);
}

void ModelDownloader::start()
{
    if (active())
        return;
    if (m_retryTimer)
        m_retryTimer->stop();
    cleanupReply();
    cleanupProcess();
    m_cancelled = false;
    m_errorText.clear();
    m_totalWeight = 0;
    for (const ModelDownloadItem &item : m_items)
        m_totalWeight += item.weightBytes();
    m_doneWeight = 0;
    m_progress = 0;
    QDir().mkpath(m_targetDir);
    QDir().mkpath(downloadDir());
    m_itemIndex = -1;
    startNextItem();
}

void ModelDownloader::cancel()
{
    if (!active())
        return;
    m_cancelled = true;
    if (m_retryTimer)
        m_retryTimer->stop();
    cleanupReply();
    cleanupProcess();
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    setState(QStringLiteral("canceled"), QStringLiteral("已取消下载"));
    emit finished(false);
}

void ModelDownloader::startNextItem()
{
    int index = m_itemIndex + 1;
    while (index < m_items.size() && itemComplete(m_items.at(index))) {
        m_doneWeight += m_items.at(index).weightBytes();
        ++index;
    }
    if (index >= m_items.size()) {
        m_progress = 100;
        emit progressChanged();
        setState(QStringLiteral("done"), QStringLiteral("模型已就绪"));
        emit finished(true);
        return;
    }
    startItem(index);
}

void ModelDownloader::startItem(int index)
{
    m_itemIndex = index;
    const ModelDownloadItem &item = m_items.at(m_itemIndex);
    m_activeUrls = ModelCatalog::mirrorUrls(item.urls);
    m_urlIndex = 0;
    m_retryCount = 0;
    if (m_activeUrls.isEmpty()) {
        setError(QStringLiteral("%1下载地址为空").arg(item.label));
        return;
    }
    downloadCurrentUrl();
}

void ModelDownloader::configureProxy()
{
    m_proxy = proxyFromRegistry();
    m_nam->setProxy(m_proxy);
}

void ModelDownloader::cleanupReply()
{
    if (!m_reply)
        return;
    m_reply->disconnect(this);
    m_reply->abort();
    m_reply->deleteLater();
    m_reply = nullptr;
}

void ModelDownloader::cleanupProcess()
{
    if (!m_process)
        return;
    m_process->disconnect(this);
    if (m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(2000);
    }
    m_process->deleteLater();
    m_process = nullptr;
}

void ModelDownloader::setState(const QString &state, const QString &status)
{
    m_state = state;
    if (!status.isNull())
        m_statusText = status;
    emit stateChanged();
}

void ModelDownloader::setError(const QString &message)
{
    if (m_retryTimer)
        m_retryTimer->stop();
    cleanupReply();
    cleanupProcess();
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    m_errorText = message;
    setState(QStringLiteral("error"), message);
    emit finished(false);
}

void ModelDownloader::updateProgress()
{
    const qint64 itemWeight = (m_itemIndex >= 0 && m_itemIndex < m_items.size())
        ? m_items.at(m_itemIndex).weightBytes()
        : 0;
    double within = 0.0;
    if (m_currentTotal > 0)
        within = std::clamp(double(m_baseOffset + m_received) / double(m_currentTotal), 0.0, 1.0);
    else if (itemWeight > 0)
        within = std::clamp(double(m_baseOffset + m_received) / double(itemWeight), 0.0, 1.0);
    const double weighted = double(m_doneWeight) + double(itemWeight) * within;
    const int value = m_totalWeight > 0
        ? std::clamp(int(weighted * 100.0 / double(m_totalWeight)), 0, 99)
        : 0;
    if (value != m_progress) {
        m_progress = value;
        emit progressChanged();
    }
}

void ModelDownloader::updateDownloadStatus()
{
    if (m_itemIndex < 0 || m_itemIndex >= m_items.size())
        return;
    const ModelDownloadItem &item = m_items.at(m_itemIndex);
    const qint64 received = m_baseOffset + m_received;
    int itemPercent = 0;
    if (m_currentTotal > 0)
        itemPercent = std::clamp(int(double(received) * 100.0 / double(m_currentTotal)), 0, 100);
    else if (item.weightBytes() > 0)
        itemPercent = std::clamp(int(double(received) * 100.0 / double(item.weightBytes())), 0, 100);
    QString text = QStringLiteral("正在下载%1… %2%").arg(item.label).arg(itemPercent);
    if (m_currentTotal > 0) {
        text += QStringLiteral("（%1 / %2）")
                    .arg(ModelCatalog::formatBytes(received),
                         ModelCatalog::formatBytes(m_currentTotal));
    } else if (received > 0) {
        text += QStringLiteral("（%1）").arg(ModelCatalog::formatBytes(received));
    }
    m_statusText = text;
    emit stateChanged();
}

void ModelDownloader::downloadCurrentUrl()
{
    if (m_cancelled || m_itemIndex < 0 || m_itemIndex >= m_items.size())
        return;
    const ModelDownloadItem &item = m_items.at(m_itemIndex);
    if (m_urlIndex >= m_activeUrls.size()) {
        advanceUrlOrFail(QStringLiteral("没有更多下载地址"));
        return;
    }
    const QString part = partPath(item);
    QDir().mkpath(QFileInfo(part).absolutePath());
    m_resumeOffset = QFileInfo(part).exists() ? QFileInfo(part).size() : 0;
    m_baseOffset = m_resumeOffset;
    m_received = 0;
    m_currentTotal = -1;
    m_firstChunk = true;
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    m_file = new QFile(part);
    const QIODevice::OpenMode mode = m_resumeOffset > 0
        ? (QIODevice::WriteOnly | QIODevice::Append)
        : (QIODevice::WriteOnly | QIODevice::Truncate);
    if (!m_file->open(mode)) {
        setError(QStringLiteral("无法写入模型下载缓存：%1").arg(QDir::toNativeSeparators(part)));
        return;
    }

    const QUrl requestUrl(m_activeUrls.at(m_urlIndex));
    const QString host = requestUrl.host().toLower();
    const bool loopback = host == QStringLiteral("localhost") || host == QStringLiteral("127.0.0.1")
        || host == QStringLiteral("::1");
    m_nam->setProxy(loopback ? QNetworkProxy(QNetworkProxy::NoProxy) : m_proxy);
    QNetworkRequest request{requestUrl};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Tender"));
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                         QNetworkRequest::AlwaysNetwork);
    if (m_resumeOffset > 0)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(m_resumeOffset) + "-");
    m_reply = m_nam->get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, &ModelDownloader::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &ModelDownloader::onReplyFinished);
    setState(QStringLiteral("downloading"),
             QStringLiteral("正在下载%1…").arg(item.label));
    updateProgress();
}

void ModelDownloader::onReadyRead()
{
    if (!m_reply || !m_file)
        return;
    if (m_firstChunk) {
        m_firstChunk = false;
        const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 200 && m_resumeOffset > 0) {
            // The server ignored Range: restart from byte 0.
            m_file->close();
            if (!m_file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                setError(QStringLiteral("无法写入模型下载缓存"));
                return;
            }
            m_baseOffset = 0;
            m_received = 0;
            m_resumeOffset = 0;
        }
        const qint64 length =
            m_reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (length > 0)
            m_currentTotal = m_baseOffset + length;
    }
    const QByteArray chunk = m_reply->readAll();
    if (chunk.isEmpty())
        return;
    if (m_file->write(chunk) != chunk.size()) {
        setError(QStringLiteral("写入模型下载缓存失败：%1")
                     .arg(QDir::toNativeSeparators(partPath(m_items.at(m_itemIndex)))));
        return;
    }
    m_received += chunk.size();
    updateProgress();
    updateDownloadStatus();
}

void ModelDownloader::onReplyFinished()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply)
        return;
    if (reply != m_reply) {
        reply->deleteLater();
        return;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError netError = reply->error();
    const QString netErrorText = reply->errorString();
    const QString part = partPath(m_items.at(m_itemIndex));
    if (m_file) {
        m_file->flush();
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    cleanupReply();
    if (m_cancelled)
        return;

    const bool statusOk = (status == 200 || status == 206);
    if (!statusOk || netError != QNetworkReply::NoError) {
        if (status == 416)
            QFile::remove(part);
        const QString reason = status > 0
            ? QStringLiteral("HTTP %1").arg(status)
            : (netErrorText.isEmpty() ? QStringLiteral("网络连接失败") : netErrorText);
        retryOrNextUrl(reason);
        return;
    }
    if (m_currentTotal > 0 && m_baseOffset + m_received < m_currentTotal) {
        retryOrNextUrl(QStringLiteral("下载中断"));
        return;
    }
    if (!QFileInfo(part).exists() || QFileInfo(part).size() <= 0) {
        retryOrNextUrl(QStringLiteral("下载内容为空"));
        return;
    }
    handleDownloadComplete();
}

void ModelDownloader::retryOrNextUrl(const QString &reason)
{
    if (m_cancelled)
        return;
    ++m_retryCount;
    if (m_retryCount <= 2) {
        const int delay = 1200 * m_retryCount;
        setState(QStringLiteral("downloading"),
                 QStringLiteral("下载中断，正在重试…（%1）").arg(reason));
        m_retryTimer->start(delay);
        return;
    }
    advanceUrlOrFail(reason);
}

void ModelDownloader::advanceUrlOrFail(const QString &reason)
{
    if (m_cancelled)
        return;
    ++m_urlIndex;
    m_retryCount = 0;
    if (m_urlIndex < m_activeUrls.size()) {
        downloadCurrentUrl();
        return;
    }
    setError(QStringLiteral("%1下载失败：%2").arg(m_items.at(m_itemIndex).label, reason));
}

bool ModelDownloader::verifyFile(const QString &path, const ModelFileExpectation &expect,
                                 QString *error) const
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        if (error)
            *error = QStringLiteral("模型文件不存在：%1").arg(expect.relativePath);
        return false;
    }
    if (expect.size >= 0 && info.size() != expect.size) {
        if (error)
            *error = QStringLiteral("模型文件大小不符：%1（%2 ≠ %3）")
                         .arg(expect.relativePath)
                         .arg(info.size())
                         .arg(expect.size);
        return false;
    }
    if (!expect.sha256.isEmpty()) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = QStringLiteral("无法读取模型文件：%1").arg(expect.relativePath);
            return false;
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        while (!file.atEnd()) {
            const QByteArray data = file.read(1 << 20);
            if (data.isEmpty() && file.error() != QFileDevice::NoError) {
                if (error)
                    *error = QStringLiteral("读取模型文件失败：%1").arg(expect.relativePath);
                return false;
            }
            hash.addData(data);
        }
        const QString actual = QString::fromLatin1(hash.result().toHex());
        if (actual != expect.sha256.toLower()) {
            if (error)
                *error = QStringLiteral("模型文件校验失败：%1").arg(expect.relativePath);
            return false;
        }
    }
    return true;
}

bool ModelDownloader::installDirectItem(QString *error)
{
    const ModelDownloadItem &item = m_items.at(m_itemIndex);
    if (item.files.isEmpty()) {
        if (error)
            *error = QStringLiteral("模型配置为空");
        return false;
    }
    const ModelFileExpectation &expect = item.files.first();
    const QString part = partPath(item);
    if (!verifyFile(part, expect, error))
        return false;
    const QString target = QDir(m_targetDir).filePath(expect.relativePath);
    QDir().mkpath(QFileInfo(target).absolutePath());
    removePath(target);
    if (!QFile::rename(part, target)) {
        if (!QFile::copy(part, target)) {
            if (error)
                *error = QStringLiteral("无法写入模型文件：%1").arg(expect.relativePath);
            return false;
        }
        QFile::remove(part);
    }
    return true;
}

QString ModelDownloader::findExtractedFile(const QString &root, const QString &name)
{
    QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (QFileInfo(path).fileName() == name)
            return path;
    }
    return QString();
}

bool ModelDownloader::installArchiveItem(const QString &stagingDir, QString *error)
{
    const ModelDownloadItem &item = m_items.at(m_itemIndex);
    for (const ModelFileExpectation &expect : item.files) {
        const QString found = findExtractedFile(stagingDir, expect.archiveMember);
        if (found.isEmpty()) {
            if (error)
                *error = QStringLiteral("压缩包内缺少 %1").arg(expect.archiveMember);
            return false;
        }
        if (!verifyFile(found, expect, error))
            return false;
        const QString target = QDir(m_targetDir).filePath(expect.relativePath);
        QDir().mkpath(QFileInfo(target).absolutePath());
        removePath(target);
        if (!QFile::rename(found, target)) {
            if (!QFile::copy(found, target)) {
                if (error)
                    *error = QStringLiteral("无法写入模型文件：%1").arg(expect.relativePath);
                return false;
            }
        }
    }
    return true;
}

QString ModelDownloader::findTarExecutable()
{
    QString tar = QStandardPaths::findExecutable(QStringLiteral("tar.exe"));
    if (!tar.isEmpty())
        return tar;
    const QString root = qEnvironmentVariable("SystemRoot");
    if (!root.isEmpty()) {
        const QString candidate = QDir(root).filePath(QStringLiteral("System32/tar.exe"));
        if (QFileInfo::exists(candidate))
            return candidate;
    }
    return QString();
}

void ModelDownloader::handleDownloadComplete()
{
    const ModelDownloadItem &item = m_items.at(m_itemIndex);
    if (item.archive) {
        startExtract();
        return;
    }
    setState(QStringLiteral("verifying"), QStringLiteral("正在校验%1…").arg(item.label));
    QString error;
    if (!installDirectItem(&error)) {
        QFile::remove(partPath(item));
        advanceUrlOrFail(error);
        return;
    }
    completeCurrentItem();
}

void ModelDownloader::startExtract()
{
    const ModelDownloadItem &item = m_items.at(m_itemIndex);
    const QString tar = findTarExecutable();
    if (tar.isEmpty()) {
        setError(QStringLiteral("找不到系统 tar.exe，无法解压%1").arg(item.label));
        return;
    }
    const QString stagingDir = QDir(m_targetDir).filePath(QStringLiteral(".staging-") + item.tempName);
    removePath(stagingDir);
    if (!QDir().mkpath(stagingDir)) {
        setError(QStringLiteral("无法创建解压临时目录"));
        return;
    }
    cleanupProcess();
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            &ModelDownloader::onExtractFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        cleanupProcess();
        QFile::remove(partPath(m_items.at(m_itemIndex)));
        advanceUrlOrFail(QStringLiteral("无法启动解压程序"));
    });
    setState(QStringLiteral("extracting"), QStringLiteral("正在解压%1…").arg(item.label));
    m_process->start(tar, QStringList{QStringLiteral("-xjf"), partPath(item),
                                      QStringLiteral("-C"), stagingDir});
}

void ModelDownloader::onExtractFinished(int exitCode, int exitStatus)
{
    const ModelDownloadItem &item = m_items.at(m_itemIndex);
    const QString stagingDir = QDir(m_targetDir).filePath(QStringLiteral(".staging-") + item.tempName);
    const QProcess::ExitStatus status =
        static_cast<QProcess::ExitStatus>(exitStatus);
    cleanupProcess();
    if (m_cancelled)
        return;
    if (exitCode != 0 || status != QProcess::NormalExit) {
        QFile::remove(partPath(item));
        removePath(stagingDir);
        advanceUrlOrFail(QStringLiteral("解压失败"));
        return;
    }
    setState(QStringLiteral("verifying"), QStringLiteral("正在校验%1…").arg(item.label));
    QString error;
    if (!installArchiveItem(stagingDir, &error)) {
        QFile::remove(partPath(item));
        removePath(stagingDir);
        advanceUrlOrFail(error);
        return;
    }
    QFile::remove(partPath(item));
    removePath(stagingDir);
    completeCurrentItem();
}

void ModelDownloader::completeCurrentItem()
{
    if (m_itemIndex >= 0 && m_itemIndex < m_items.size())
        m_doneWeight += m_items.at(m_itemIndex).weightBytes();
    const int value = m_totalWeight > 0
        ? std::clamp(int(double(m_doneWeight) * 100.0 / double(m_totalWeight)), 0, 100)
        : 100;
    if (value != m_progress) {
        m_progress = value;
        emit progressChanged();
    }
    startNextItem();
}
