#include "core/AwayAgent.h"

#include "core/AwayStore.h"
#include "core/Settings.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace {

using namespace AwayProtocol;

QJsonObject errorJson(const QString &code, const QString &message)
{
    QJsonObject object;
    object.insert(QStringLiteral("ok"), false);
    object.insert(QStringLiteral("code"), code);
    object.insert(QStringLiteral("message"), message);
    return object;
}

void configureProxyFromRegistry(QNetworkAccessManager *nam)
{
    nam->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    QSettings reg(
        QStringLiteral(
            "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings"),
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
        if (part.startsWith(QStringLiteral("http="), Qt::CaseInsensitive))
            hostPort = part.mid(5);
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
}

struct HttpOutcome {
    int status = 0;
    QByteArray body;
    QString errorString;
    QNetworkReply::NetworkError netError = QNetworkReply::NoError;
    bool timedOut = false;
    qint64 elapsedMs = 0;
};

HttpOutcome postJsonOnce(const QUrl &url, const QString &apiKey, const QByteArray &payload,
                         qint64 timeoutMs)
{
    HttpOutcome out;
    QNetworkAccessManager nam;
    const QString host = url.host().toLower();
    if (host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1")
        || host == QLatin1String("::1")) {
        nam.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    } else {
        configureProxyFromRegistry(&nam);
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Tender-Away/1.0"));
    request.setRawHeader("Accept", "application/json");
    if (!apiKey.isEmpty())
        request.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + apiKey.toUtf8());

    QElapsedTimer timer;
    timer.start();
    QNetworkReply *reply = nam.post(request, payload);
    QEventLoop loop;
    bool timedOut = false;
    QTimer timeoutTimer;
    timeoutTimer.setSingleShot(true);
    QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timeoutTimer.start(int(qMax<qint64>(1, timeoutMs)));
    if (!reply->isFinished())
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    timeoutTimer.stop();

    out.elapsedMs = timer.elapsed();
    out.timedOut = timedOut;
    if (!timedOut) {
        out.netError = reply->error();
        out.errorString = reply->errorString();
        out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        out.body = reply->readAll();
    } else {
        out.errorString = QStringLiteral("模型请求超时");
    }
    reply->deleteLater();
    return out;
}

QString extractErrorDetail(const QByteArray &body)
{
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return QString();
    const QJsonObject root = doc.object();
    QJsonValue error = root.value(QStringLiteral("error"));
    if (error.isObject()) {
        const QJsonObject object = error.toObject();
        QString message = object.value(QStringLiteral("message")).toString().trimmed();
        if (message.isEmpty())
            message = object.value(QStringLiteral("code")).toString().trimmed();
        if (!message.isEmpty())
            return message.left(300);
    } else if (error.isString() && !error.toString().trimmed().isEmpty()) {
        return error.toString().trimmed().left(300);
    }
    QString message = root.value(QStringLiteral("message")).toString().trimmed();
    if (message.isEmpty())
        message = root.value(QStringLiteral("msg")).toString().trimmed();
    return message.left(300);
}

QString contentFromMessageValue(const QJsonValue &value)
{
    if (value.isString())
        return value.toString();
    if (!value.isArray())
        return QString();
    QStringList parts;
    for (const QJsonValue &part : value.toArray()) {
        if (part.isString()) {
            parts.push_back(part.toString());
            continue;
        }
        const QJsonObject object = part.toObject();
        const QString type = object.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("text") || object.contains(QStringLiteral("text"))) {
            const QJsonValue text = object.value(QStringLiteral("text"));
            if (text.isString())
                parts.push_back(text.toString());
            else
                parts.push_back(text.toObject().value(QStringLiteral("value")).toString());
        }
    }
    return parts.join(QString());
}

AwayLlmResponse parseChatResponse(const HttpOutcome &http, qint64 elapsedMs)
{
    AwayLlmResponse out;
    out.httpStatus = http.status;
    out.elapsedMs = elapsedMs;

    if (http.timedOut) {
        out.errorCode = QStringLiteral("timeout");
        out.errorMessage = QStringLiteral("模型请求超时");
        out.retryable = true;
        return out;
    }
    if (http.status <= 0) {
        out.errorCode = QStringLiteral("offline");
        const QString reason = http.errorString.isEmpty()
                                   ? QStringLiteral("网络不可达")
                                   : http.errorString;
        out.errorMessage = QStringLiteral("无法连接模型端点：%1").arg(reason);
        out.retryable = true;
        return out;
    }
    if (http.netError != QNetworkReply::NoError && http.status < 400) {
        out.errorCode = QStringLiteral("offline");
        const QString reason = http.errorString.isEmpty()
                                   ? QStringLiteral("连接中断")
                                   : http.errorString;
        out.errorMessage = QStringLiteral("无法连接模型端点：%1").arg(reason);
        out.retryable = true;
        return out;
    }
    if (http.status != 200) {
        const QString detail = extractErrorDetail(http.body);
        const QString suffix = detail.isEmpty() ? QString() : QStringLiteral("：%1").arg(detail);
        if (http.status == 401 || http.status == 403) {
            out.errorCode = QStringLiteral("auth_failed");
            out.errorMessage = QStringLiteral("模型端点认证失败（HTTP %1），请检查 API Key")
                                   .arg(http.status);
            out.retryable = false;
        } else if (http.status == 429) {
            out.errorCode = QStringLiteral("rate_limited");
            out.errorMessage = QStringLiteral("模型端点限流（HTTP 429）%1").arg(suffix);
            out.retryable = true;
        } else if (http.status >= 500) {
            out.errorCode = QStringLiteral("server_error");
            out.errorMessage = QStringLiteral("模型端点服务错误（HTTP %1）%2")
                                   .arg(http.status)
                                   .arg(suffix);
            out.retryable = true;
        } else {
            out.errorCode = QStringLiteral("http_error");
            out.errorMessage =
                QStringLiteral("模型端点返回 HTTP %1%2").arg(http.status).arg(suffix);
            out.retryable = (http.status == 408);
        }
        return out;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(http.body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorCode = QStringLiteral("invalid_response");
        out.errorMessage = QStringLiteral("模型响应不是合法 JSON 对象");
        return out;
    }
    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("error")) && !root.value(QStringLiteral("error")).isNull()) {
        const QString detail = extractErrorDetail(http.body);
        out.errorCode = QStringLiteral("invalid_response");
        out.errorMessage = detail.isEmpty() ? QStringLiteral("模型返回了错误对象")
                                            : QStringLiteral("模型返回错误：%1").arg(detail);
        return out;
    }
    const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty()) {
        out.errorCode = QStringLiteral("invalid_response");
        out.errorMessage = QStringLiteral("模型响应缺少 choices");
        return out;
    }
    const QJsonObject message =
        choices.first().toObject().value(QStringLiteral("message")).toObject();
    out.content = contentFromMessageValue(message.value(QStringLiteral("content")));

    const QJsonArray rawCalls = message.value(QStringLiteral("tool_calls")).toArray();
    for (const QJsonValue &value : rawCalls) {
        const QJsonObject call = value.toObject();
        const QJsonObject fn = call.value(QStringLiteral("function")).toObject();
        const QString name = fn.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty())
            continue;
        QString arguments;
        const QJsonValue rawArgs = fn.value(QStringLiteral("arguments"));
        if (rawArgs.isString()) {
            arguments = rawArgs.toString();
        } else if (rawArgs.isObject()) {
            arguments = QString::fromUtf8(
                QJsonDocument(rawArgs.toObject()).toJson(QJsonDocument::Compact));
        } else {
            arguments = QStringLiteral("{}");
        }
        QString id = call.value(QStringLiteral("id")).toString().trimmed();
        if (id.isEmpty())
            id = QStringLiteral("call_%1").arg(generateId().left(8));
        QJsonObject normalizedFn;
        normalizedFn.insert(QStringLiteral("name"), name);
        normalizedFn.insert(QStringLiteral("arguments"), arguments);
        QJsonObject normalized;
        normalized.insert(QStringLiteral("id"), id);
        normalized.insert(QStringLiteral("type"), QStringLiteral("function"));
        normalized.insert(QStringLiteral("function"), normalizedFn);
        out.toolCalls.append(normalized);
    }
    if (out.content.trimmed().isEmpty() && rawCalls.isEmpty()) {
        out.errorCode = QStringLiteral("invalid_response");
        out.errorMessage = QStringLiteral("模型响应既无内容也无工具调用");
        return out;
    }
    out.ok = true;
    return out;
}

bool parseArgsObject(const QString &raw, QJsonObject *out, QString *error)
{
    if (error)
        error->clear();
    if (out)
        *out = QJsonObject();
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return true;
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("工具参数不是合法 JSON 对象");
        return false;
    }
    if (out)
        *out = doc.object();
    return true;
}

QString quoteJsonString(const QString &text)
{
    QByteArray bytes = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
    if (bytes.endsWith('\n'))
        bytes.chop(1);
    return QString::fromUtf8(bytes.mid(1, bytes.size() - 2));
}

QString canonicalJsonValue(const QJsonValue &value)
{
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        QStringList keys = object.keys();
        std::sort(keys.begin(), keys.end());
        QStringList parts;
        for (const QString &key : keys)
            parts.push_back(quoteJsonString(key) + QStringLiteral(":") + canonicalJsonValue(object.value(key)));
        return QStringLiteral("{") + parts.join(QLatin1Char(',')) + QStringLiteral("}");
    }
    if (value.isArray()) {
        QStringList parts;
        for (const QJsonValue &item : value.toArray())
            parts.push_back(canonicalJsonValue(item));
        return QStringLiteral("[") + parts.join(QLatin1Char(',')) + QStringLiteral("]");
    }
    if (value.isString())
        return quoteJsonString(value.toString());
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (value.isNull())
        return QStringLiteral("null");
    if (value.isDouble()) {
        QByteArray bytes = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
        if (bytes.endsWith('\n'))
            bytes.chop(1);
        return QString::fromUtf8(bytes.mid(1, bytes.size() - 2));
    }
    return QStringLiteral("null");
}

QString canonicalArgs(const QJsonObject &object)
{
    return canonicalJsonValue(QJsonValue(object));
}

QJsonObject makeProperty(const QString &type, const QString &description)
{
    QJsonObject object;
    object.insert(QStringLiteral("type"), type);
    object.insert(QStringLiteral("description"), description);
    return object;
}

QJsonObject makeEnumProperty(const QString &type, const QStringList &values,
                             const QString &description)
{
    QJsonObject object = makeProperty(type, description);
    QJsonArray array;
    for (const QString &value : values)
        array.append(value);
    object.insert(QStringLiteral("enum"), array);
    return object;
}

QJsonObject makeArrayProperty(const QString &itemType, const QString &description)
{
    QJsonObject object = makeProperty(QStringLiteral("array"), description);
    QJsonObject items;
    items.insert(QStringLiteral("type"), itemType);
    object.insert(QStringLiteral("items"), items);
    return object;
}

QJsonObject makeToolDefinition(const QString &name, const QString &description,
                               const QJsonObject &properties, const QStringList &required)
{
    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    if (!required.isEmpty()) {
        QJsonArray array;
        for (const QString &key : required)
            array.append(key);
        schema.insert(QStringLiteral("required"), array);
    }
    QJsonObject function;
    function.insert(QStringLiteral("name"), name);
    function.insert(QStringLiteral("description"), description);
    function.insert(QStringLiteral("parameters"), schema);
    QJsonObject tool;
    tool.insert(QStringLiteral("type"), QStringLiteral("function"));
    tool.insert(QStringLiteral("function"), function);
    return tool;
}

QString outcomeJsonText(const AwayRequestOutcome &outcome)
{
    QJsonObject object;
    object.insert(QStringLiteral("ok"), outcome.ok);
    if (!outcome.error.isEmpty())
        object.insert(QStringLiteral("error"), outcome.error);
    if (!outcome.errorCode.isEmpty())
        object.insert(QStringLiteral("code"), outcome.errorCode);
    object.insert(QStringLiteral("reply"), outcome.replyText);
    object.insert(QStringLiteral("needInput"), outcome.needInput);
    if (outcome.needInput)
        object.insert(QStringLiteral("needInputText"), outcome.needInputText);
    QJsonArray actions;
    for (const AwayAction &action : outcome.actions) {
        QJsonObject item;
        item.insert(QStringLiteral("op"), action.op);
        item.insert(QStringLiteral("path"), action.path);
        item.insert(QStringLiteral("ok"), action.ok);
        if (!action.error.isEmpty())
            item.insert(QStringLiteral("error"), action.error);
        if (!action.backupPath.isEmpty())
            item.insert(QStringLiteral("backupPath"), action.backupPath);
        actions.append(item);
    }
    object.insert(QStringLiteral("actions"), actions);
    QJsonArray transfers;
    for (const AwayTransfer &transfer : outcome.transfers) {
        QJsonObject item;
        item.insert(QStringLiteral("direction"), transfer.direction);
        item.insert(QStringLiteral("name"), transfer.name);
        item.insert(QStringLiteral("size"), double(transfer.size));
        item.insert(QStringLiteral("sha256"), transfer.sha256);
        item.insert(QStringLiteral("path"), transfer.path);
        item.insert(QStringLiteral("status"), transfer.status);
        transfers.append(item);
    }
    object.insert(QStringLiteral("transfers"), transfers);
    if (!outcome.summary.isEmpty())
        object.insert(QStringLiteral("summary"), outcome.summary);
    object.insert(QStringLiteral("exchangeId"), outcome.exchangeId);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QString cleanSummaryText(const QString &raw)
{
    QString text = raw;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text = text.trimmed();
    for (int i = 0; i < 3 && text.size() >= 2; ++i) {
        const QChar first = text.at(0);
        const QChar last = text.at(text.size() - 1);
        const bool quoted = (first == QLatin1Char('"') && last == QLatin1Char('"'))
                            || (first == QLatin1Char('\'') && last == QLatin1Char('\''))
                            || (first == QLatin1Char('`') && last == QLatin1Char('`'))
                            || (first == QChar(0x201C) && last == QChar(0x201D));
        if (!quoted)
            break;
        text = text.mid(1, text.size() - 2).trimmed();
    }
    if (text.startsWith(QStringLiteral("摘要：")) || text.startsWith(QStringLiteral("摘要:")))
        text = text.mid(3).trimmed();
    QString collapsed;
    bool lastSpace = false;
    for (const QChar ch : text) {
        if (ch.isSpace() || ch == QLatin1Char('\n') || ch == QLatin1Char('\t')) {
            if (!collapsed.isEmpty() && !lastSpace)
                collapsed.append(QLatin1Char(' '));
            lastSpace = true;
        } else {
            collapsed.append(ch);
            lastSpace = false;
        }
    }
    text = collapsed.trimmed();
    if (text.size() > 120)
        text = text.left(119) + QChar(0x2026);
    return text;
}

} // namespace

AwayAgentConfig AwayAgent::loadConfig(const QString &configDir)
{
    AwayAgentConfig config;
    config.configDir = configDir.trimmed().isEmpty() ? Settings::configDir() : configDir.trimmed();
    const QString iniPath = QDir(config.configDir).filePath(QStringLiteral("config.ini"));
    const QSettings ini(iniPath, QSettings::IniFormat);
    config.apiUrl = ini.value(QStringLiteral("away.apiUrl")).toString().trimmed();
    config.model = ini.value(QStringLiteral("away.model")).toString().trimmed();
    config.backupBeforeWrite =
        ini.value(QStringLiteral("away.backupBeforeWrite"), true).toBool();
    AwayStore store(config.configDir);
    QString warning;
    store.load(&warning);
    QString keyError;
    config.apiKey = store.apiKey(&keyError);
    return config;
}

bool AwayAgent::isConfigured(const AwayAgentConfig &config, QString *error)
{
    if (config.transport)
        return true;
    QString missing;
    if (config.apiUrl.trimmed().isEmpty())
        missing = QStringLiteral("API 地址");
    else if (config.model.trimmed().isEmpty())
        missing = QStringLiteral("模型");
    else if (config.apiKey.isEmpty())
        missing = QStringLiteral("API Key");
    if (missing.isEmpty())
        return true;
    if (error)
        *error = QStringLiteral("未配置 API：缺少 %1（请在设置中填写 API 地址、模型和 API Key）").arg(missing);
    return false;
}

QString AwayAgent::executorSystemPrompt()
{
    return QStringLiteral(
        "你是 Tender「离开一下」的文件操作执行者（executor）。\n"
        "你只能通过提供的文件工具完成已信任设备发来的请求；不要假装执行没有调用工具的操作，"
        "不要编造文件路径、内容或执行结果。\n"
        "你没有也不能获得 shell、命令执行、进程/服务/注册表、屏幕或键鼠控制能力，这些不在工具中。\n"
        "路径可以是绝对路径、%ENV% 环境变量、~ 或相对用户主目录；支持长路径。\n"
        "工具会自动处理写前备份：覆盖、追加和永久删除前会先备份；删除默认进回收站，"
        "只有请求明确要求永久删除时才传 permanent=true。\n"
        "每次操作后如实汇报路径、成功/失败和关键结果；失败时说明工具返回的错误。\n"
        "若缺少必要信息或无法完成，在最终答复里明确说明缺少什么，不要反问对话，"
        "因为对方只看到本轮的最终结果。\n"
        "最终答复用简洁中文，只输出给对方的结论，不要输出 JSON 或工具调用伪代码。");
}

QString AwayAgent::requesterSystemPrompt()
{
    return QStringLiteral(
        "你是 Tender「离开一下」的请求方助手（requester）。用户会给你一条自然语言消息和目标设备名。\n"
        "你的任务：把用户意图整理成适合远端文件 Agent 执行的请求文本，并调用 ask_peer 工具"
        "（peer 填目标设备，text 填清晰、具体的请求）。\n"
        "一次用户发言最多调用一次 ask_peer；调用后收到结果，用简洁中文向用户解释结果"
        "（成功或失败、执行了哪些操作、传输了哪些文件）。\n"
        "不要自动追问，也不要再次调用 ask_peer；如果信息不足无法发起请求，直接用文字向用户说明"
        "需要补充什么，不要调用工具。\n"
        "不要编造工具没有返回的结果，只能依据工具返回内容解释。");
}

QJsonArray AwayAgent::executorToolDefinitions()
{
    QJsonArray tools;
    {
        QJsonObject props;
        props.insert(QStringLiteral("query"), makeProperty(QStringLiteral("string"),
                                                          QStringLiteral("文件名或路径关键词")));
        props.insert(QStringLiteral("limit"), makeProperty(QStringLiteral("integer"),
                                                           QStringLiteral("最多返回条数，1-100")));
        tools.append(makeToolDefinition(QStringLiteral("search_files"),
                                        QStringLiteral("全机搜索文件/文件夹（Everything 优先，不可用时回退有界遍历）"),
                                        props, {QStringLiteral("query")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("path"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("目录路径")));
        tools.append(makeToolDefinition(QStringLiteral("list_directory"),
                                        QStringLiteral("列出目录内容（不递归，最多 5000 项）"), props,
                                        {QStringLiteral("path")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("path"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("文件或目录路径")));
        tools.append(makeToolDefinition(QStringLiteral("stat_path"),
                                        QStringLiteral("查看路径是否存在及类型、大小、时间、只读/隐藏等属性"),
                                        props, {QStringLiteral("path")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("path"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("文件路径")));
        props.insert(QStringLiteral("offset"),
                     makeProperty(QStringLiteral("integer"), QStringLiteral("起始字节偏移，默认 0")));
        props.insert(QStringLiteral("maxBytes"),
                     makeProperty(QStringLiteral("integer"),
                                  QStringLiteral("最多读取字节数，上限 65536")));
        tools.append(makeToolDefinition(QStringLiteral("read_file"),
                                        QStringLiteral("读取文件片段（文本按 UTF-8，二进制自动返回 base64）"),
                                        props, {QStringLiteral("path")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("path"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("目标文件路径")));
        props.insert(QStringLiteral("content"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("要写入的内容")));
        props.insert(QStringLiteral("encoding"),
                     makeEnumProperty(QStringLiteral("string"),
                                      {QStringLiteral("utf8"), QStringLiteral("base64")},
                                      QStringLiteral("内容编码，默认 utf8")));
        props.insert(QStringLiteral("mode"),
                     makeEnumProperty(QStringLiteral("string"),
                                      {QStringLiteral("create"), QStringLiteral("overwrite"),
                                       QStringLiteral("append")},
                                      QStringLiteral("写入模式，默认 create（已存在会报 exists）")));
        props.insert(QStringLiteral("createParents"),
                     makeProperty(QStringLiteral("boolean"),
                                  QStringLiteral("父目录不存在时自动创建，默认 false")));
        tools.append(makeToolDefinition(QStringLiteral("write_file"),
                                        QStringLiteral("创建/覆盖/追加文件；overwrite 与 append 前自动备份，overwrite 原子替换"),
                                        props, {QStringLiteral("path"), QStringLiteral("content")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("path"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("目录路径")));
        tools.append(makeToolDefinition(QStringLiteral("create_directory"),
                                        QStringLiteral("递归创建目录（已存在无操作）"), props,
                                        {QStringLiteral("path")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("src"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("源路径")));
        props.insert(QStringLiteral("dst"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("目标路径")));
        props.insert(QStringLiteral("overwrite"),
                     makeProperty(QStringLiteral("boolean"),
                                  QStringLiteral("目标存在时是否覆盖（覆盖前备份），默认 false")));
        tools.append(makeToolDefinition(QStringLiteral("move_path"),
                                        QStringLiteral("移动文件或目录（同卷移动/跨卷复制后删源）"), props,
                                        {QStringLiteral("src"), QStringLiteral("dst")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("src"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("源路径")));
        props.insert(QStringLiteral("dst"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("目标路径")));
        props.insert(QStringLiteral("overwrite"),
                     makeProperty(QStringLiteral("boolean"),
                                  QStringLiteral("目标存在时是否覆盖（覆盖前备份），默认 false")));
        tools.append(makeToolDefinition(QStringLiteral("copy_path"),
                                        QStringLiteral("复制文件或目录（不跟随符号链接）"), props,
                                        {QStringLiteral("src"), QStringLiteral("dst")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("path"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("要改名的路径")));
        props.insert(QStringLiteral("newName"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("新名称（不含路径分隔符）")));
        tools.append(makeToolDefinition(QStringLiteral("rename_path"),
                                        QStringLiteral("同目录内重命名文件或目录"), props,
                                        {QStringLiteral("path"), QStringLiteral("newName")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("path"),
                     makeProperty(QStringLiteral("string"), QStringLiteral("要删除的文件或目录")));
        props.insert(QStringLiteral("permanent"),
                     makeProperty(QStringLiteral("boolean"),
                                  QStringLiteral("true 为永久删除（先备份），默认 false 进回收站")));
        tools.append(makeToolDefinition(QStringLiteral("delete_path"),
                                        QStringLiteral("删除文件或目录；默认进回收站，永久删除前先备份"),
                                        props, {QStringLiteral("path")}));
    }
    {
        QJsonObject props;
        props.insert(QStringLiteral("paths"),
                     makeArrayProperty(QStringLiteral("string"),
                                       QStringLiteral("要发送给对方的文件路径列表（不能是目录）")));
        tools.append(makeToolDefinition(QStringLiteral("send_files"),
                                        QStringLiteral("在当前 exchange 内把文件发送给对端（对端自动接收，不覆盖同名文件）"),
                                        props, {QStringLiteral("paths")}));
    }
    return tools;
}

QJsonArray AwayAgent::requesterToolDefinitions()
{
    QJsonArray tools;
    QJsonObject props;
    props.insert(QStringLiteral("peer"),
                 makeProperty(QStringLiteral("string"), QStringLiteral("目标设备 deviceId 或名称")));
    props.insert(QStringLiteral("text"),
                 makeProperty(QStringLiteral("string"),
                              QStringLiteral("发给目标设备文件 Agent 的完整请求文本")));
    tools.append(makeToolDefinition(QStringLiteral("ask_peer"),
                                    QStringLiteral("向已信任目标设备发送一次请求并等待最终结果；每次用户发言最多调用一次"),
                                    props,
                                    {QStringLiteral("peer"), QStringLiteral("text")}));
    return tools;
}

AwayLlmResponse AwayAgent::callLlm(const AwayAgentConfig &config, const QJsonObject &body)
{
    if (config.transport) {
        QElapsedTimer timer;
        timer.start();
        try {
            AwayLlmResponse response = config.transport(body);
            if (response.elapsedMs == 0)
                response.elapsedMs = timer.elapsed();
            return response;
        } catch (const std::exception &ex) {
            AwayLlmResponse response;
            response.errorCode = QStringLiteral("llm_failed");
            response.errorMessage = QStringLiteral("模型传输异常：%1").arg(QString::fromUtf8(ex.what()));
            response.elapsedMs = timer.elapsed();
            return response;
        } catch (...) {
            AwayLlmResponse response;
            response.errorCode = QStringLiteral("llm_failed");
            response.errorMessage = QStringLiteral("模型传输异常");
            response.elapsedMs = timer.elapsed();
            return response;
        }
    }

    QString configError;
    if (!isConfigured(config, &configError)) {
        AwayLlmResponse response;
        response.errorCode = QStringLiteral("not_configured");
        response.errorMessage = configError;
        return response;
    }
    const QUrl url(config.apiUrl.trimmed());
    if (!url.isValid() || url.host().isEmpty()
        || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))) {
        AwayLlmResponse response;
        response.errorCode = QStringLiteral("not_configured");
        response.errorMessage =
            QStringLiteral("未配置 API：API 地址无效（需要 http:// 或 https:// 开头的完整地址）");
        return response;
    }

    const QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
    const int attempts = 1 + qBound(0, config.maxRetries, 3);
    AwayLlmResponse last;
    qint64 totalElapsed = 0;
    for (int attempt = 0; attempt < attempts; ++attempt) {
        QElapsedTimer timer;
        timer.start();
        const HttpOutcome http =
            postJsonOnce(url, config.apiKey, payload, qMax<qint64>(1, config.timeoutMs));
        last = parseChatResponse(http, timer.elapsed());
        totalElapsed += timer.elapsed();
        if (last.ok)
            return last;
        if (!last.retryable || attempt + 1 >= attempts)
            break;
        const qint64 base =
            qBound<qint64>(qint64(0), config.retryBackoffMs, qint64(2000));
        const qint64 backoff = qMin<qint64>(qint64(2000), base * (qint64(1) << attempt));
        if (backoff > 0)
            QThread::msleep(static_cast<unsigned long>(backoff));
    }
    last.elapsedMs = totalElapsed;
    return last;
}

namespace {

AwayHandlerReply runExecutorMessages(QJsonArray messages, AwayToolContext ctx,
                                     const AwayAgentConfig &config, AwaySession *session)
{
    AwayHandlerReply reply;
    reply.ok = true;
    const QJsonArray tools = AwayAgent::executorToolDefinitions();
    AwayProtocol::ToolLoopGuard guard;
    QElapsedTimer wallClock;
    wallClock.start();
    AwayLlmResponse lastResponse;

    for (;;) {
        if (wallClock.elapsed() > AwayProtocol::kExchangeWallClockMs) {
            reply.ok = false;
            reply.errorCode = QStringLiteral("budget_exhausted");
            reply.errorMessage = QStringLiteral("单 exchange 墙钟时间超过上限");
            reply.reply = reply.errorMessage;
            return reply;
        }
        if (!guard.beginRound()) {
            reply.ok = false;
            reply.errorCode = guard.errorCode().isEmpty() ? QStringLiteral("budget_exhausted")
                                                          : guard.errorCode();
            reply.errorMessage = guard.lastError();
            reply.reply = reply.errorMessage;
            return reply;
        }

        QJsonObject body;
        body.insert(QStringLiteral("model"), config.model);
        body.insert(QStringLiteral("messages"), messages);
        body.insert(QStringLiteral("tools"), tools);
        body.insert(QStringLiteral("stream"), false);
        lastResponse = AwayAgent::callLlm(config, body);
        if (!lastResponse.ok) {
            reply.ok = false;
            if (lastResponse.errorCode == QLatin1String("not_configured")) {
                reply.errorCode = QStringLiteral("not_configured");
                reply.errorMessage = lastResponse.errorMessage;
            } else {
                reply.errorCode = QStringLiteral("llm_failed");
                reply.errorMessage = QStringLiteral("LLM 调用失败：%1").arg(lastResponse.errorMessage);
            }
            reply.retryable = lastResponse.retryable;
            reply.reply = reply.errorMessage;
            return reply;
        }

        if (lastResponse.toolCalls.isEmpty()) {
            QString content = lastResponse.content.trimmed();
            if (content.isEmpty())
                content = QStringLiteral("已完成");
            if (content.size() > 8000)
                content = content.left(7999) + QChar(0x2026);
            reply.ok = true;
            reply.reply = content;
            return reply;
        }

        QJsonObject assistant;
        assistant.insert(QStringLiteral("role"), QStringLiteral("assistant"));
        assistant.insert(QStringLiteral("content"), lastResponse.content);
        assistant.insert(QStringLiteral("tool_calls"), lastResponse.toolCalls);
        messages.append(assistant);

        QStringList executedNames;
        for (const QJsonValue &value : lastResponse.toolCalls) {
            const QJsonObject call = value.toObject();
            QString callId = call.value(QStringLiteral("id")).toString();
            if (callId.isEmpty())
                callId = QStringLiteral("call_%1").arg(generateId().left(8));
            const QJsonObject fn = call.value(QStringLiteral("function")).toObject();
            const QString name = fn.value(QStringLiteral("name")).toString().trimmed();
            const QString rawArgs = fn.value(QStringLiteral("arguments")).toString();
            QJsonObject args;
            QString argsError;
            if (!parseArgsObject(rawArgs, &args, &argsError)) {
                QJsonObject toolError = errorJson(QStringLiteral("invalid_arguments"), argsError);
                AwayAction action;
                action.op = name;
                action.ok = false;
                action.error = QStringLiteral("invalid_arguments");
                reply.actions.push_back(action);
                QJsonObject toolMessage;
                toolMessage.insert(QStringLiteral("role"), QStringLiteral("tool"));
                toolMessage.insert(QStringLiteral("tool_call_id"), callId);
                toolMessage.insert(QStringLiteral("name"), name);
                toolMessage.insert(QStringLiteral("content"),
                                   QString::fromUtf8(
                                       QJsonDocument(toolError).toJson(QJsonDocument::Compact)));
                messages.append(toolMessage);
                continue;
            }
            if (!guard.recordToolCall(name, canonicalArgs(args))) {
                reply.ok = false;
                reply.errorCode = guard.errorCode().isEmpty() ? QStringLiteral("budget_exhausted")
                                                              : guard.errorCode();
                reply.errorMessage = guard.lastError();
                reply.reply = reply.errorMessage;
                return reply;
            }
            AwayAction action;
            const QJsonObject result = AwayTools::execute(name, args, ctx, &action);
            reply.actions.push_back(action);
            if (!name.isEmpty())
                executedNames.push_back(name);
            QJsonObject toolMessage;
            toolMessage.insert(QStringLiteral("role"), QStringLiteral("tool"));
            toolMessage.insert(QStringLiteral("tool_call_id"), callId);
            toolMessage.insert(QStringLiteral("name"), name);
            toolMessage.insert(QStringLiteral("content"),
                               QString::fromUtf8(
                                   QJsonDocument(result).toJson(QJsonDocument::Compact)));
            messages.append(toolMessage);
        }

        if (session && session->exchangeOpen() && !executedNames.isEmpty())
            session->sendProgress(QStringLiteral("已执行工具：%1").arg(executedNames.join(QStringLiteral("、"))));
    }
}

} // namespace

AwayHandlerReply AwayAgent::handleRequest(const QString &requestText, const QJsonArray &ops,
                                          const AwayToolContext &context,
                                          const AwayAgentConfig &config,
                                          AwaySession *session)
{
    AwayHandlerReply reply;
    reply.ok = true;
    QString configError;
    if (!config.transport && !isConfigured(config, &configError)) {
        reply.ok = false;
        reply.errorCode = QStringLiteral("not_configured");
        reply.errorMessage = configError;
        reply.reply = configError;
        return reply;
    }
    if (requestText.trimmed().isEmpty()) {
        reply.ok = false;
        reply.errorCode = QStringLiteral("invalid_request");
        reply.errorMessage = QStringLiteral("请求文本为空");
        reply.reply = reply.errorMessage;
        return reply;
    }

    AwayToolContext ctx = context;
    if (!ctx.session && session)
        ctx.session = session;

    QJsonArray messages;
    {
        QJsonObject system;
        system.insert(QStringLiteral("role"), QStringLiteral("system"));
        system.insert(QStringLiteral("content"), executorSystemPrompt());
        messages.append(system);
        QString userText = requestText;
        if (!ops.isEmpty()) {
            userText += QStringLiteral("\n\n附加上下文（ops，仅供参考）：");
            userText += QString::fromUtf8(QJsonDocument(ops).toJson(QJsonDocument::Compact));
        }
        QJsonObject user;
        user.insert(QStringLiteral("role"), QStringLiteral("user"));
        user.insert(QStringLiteral("content"), userText);
        messages.append(user);
    }

    return runExecutorMessages(messages, ctx, config, session);
}

AwayHandlerReply AwayAgent::handleChat(const QVector<AwayChatMessage> &history,
                                       const AwayToolContext &context,
                                       const AwayAgentConfig &config)
{
    AwayHandlerReply reply;
    reply.ok = true;
    QString configError;
    if (!config.transport && !isConfigured(config, &configError)) {
        reply.ok = false;
        reply.errorCode = QStringLiteral("not_configured");
        reply.errorMessage = configError;
        reply.reply = configError;
        return reply;
    }
    if (history.isEmpty()) {
        reply.ok = false;
        reply.errorCode = QStringLiteral("invalid_request");
        reply.errorMessage = QStringLiteral("会话为空");
        reply.reply = reply.errorMessage;
        return reply;
    }

    QJsonArray messages;
    {
        QJsonObject system;
        system.insert(QStringLiteral("role"), QStringLiteral("system"));
        system.insert(QStringLiteral("content"),
                      executorSystemPrompt()
                          + QStringLiteral(
                              "\n你正在一段持续会话中回复对方。下面包含本会话此前的消息记录："
                              "对方的消息是 user，你（信使）此前的回复是 assistant。"
                              "只处理最后一条对方消息；更早的消息只作为上下文，不要重复执行已经完成的操作。"));
        messages.append(system);
    }

    const int maxMessages = 20;
    const int maxCharsPerMessage = 2000;
    const int maxTotalChars = 12000;
    const int start = qMax(0, history.size() - maxMessages);
    QJsonArray contextMessages;
    int totalChars = 0;
    for (int i = history.size() - 1; i >= start; --i) {
        const AwayChatMessage &message = history.at(i);
        QString text = message.text.trimmed();
        if (text.isEmpty())
            continue;
        if (text.size() > maxCharsPerMessage)
            text = text.left(maxCharsPerMessage - 1) + QChar(0x2026);
        if (totalChars + text.size() > maxTotalChars) {
            if (!contextMessages.isEmpty())
                break;
            text = text.left(qMax(200, maxTotalChars - 1)) + QChar(0x2026);
        }
        totalChars += text.size();
        QJsonObject item;
        item.insert(QStringLiteral("role"),
                    message.sender == QLatin1String("me") ? QStringLiteral("assistant")
                                                          : QStringLiteral("user"));
        item.insert(QStringLiteral("content"), text);
        contextMessages.prepend(item);
    }
    for (const QJsonValue &value : contextMessages)
        messages.append(value);
    if (messages.size() < 2) {
        reply.ok = false;
        reply.errorCode = QStringLiteral("invalid_request");
        reply.errorMessage = QStringLiteral("会话没有可回复的消息");
        reply.reply = reply.errorMessage;
        return reply;
    }

    AwayToolContext ctx = context;
    return runExecutorMessages(messages, ctx, config, nullptr);
}

QString AwayAgent::summarize(const AwayProtocol::AwayExchange &exchange,
                             const AwayAgentConfig &config, bool *usedLlm)
{
    if (usedLlm)
        *usedLlm = false;
    const QString fallback = AwayProtocol::fallbackSummary(exchange);
    QString configError;
    if (!config.transport && !isConfigured(config, &configError))
        return fallback;

    QString actionsText;
    const int actionLimit = qMin<int>(20, exchange.actions.size());
    for (int i = 0; i < actionLimit; ++i) {
        const AwayAction &action = exchange.actions.at(i);
        if (i > 0)
            actionsText += QStringLiteral("; ");
        actionsText += QStringLiteral("%1 %2 %3")
                           .arg(action.op, action.ok ? QStringLiteral("ok") : QStringLiteral("failed"),
                                action.path);
        if (!action.error.isEmpty())
            actionsText += QStringLiteral(" (%1)").arg(action.error.left(120));
    }
    if (exchange.actions.size() > actionLimit)
        actionsText += QStringLiteral("; …");
    QString transfersText;
    const int transferLimit = qMin<int>(20, exchange.transfers.size());
    for (int i = 0; i < transferLimit; ++i) {
        const AwayTransfer &transfer = exchange.transfers.at(i);
        if (i > 0)
            transfersText += QStringLiteral("; ");
        transfersText += QStringLiteral("%1 %2 %3 %4")
                             .arg(transfer.direction, transfer.name,
                                  QString::number(transfer.size), transfer.status);
    }
    if (exchange.transfers.size() > transferLimit)
        transfersText += QStringLiteral("; …");

    const QString peer = exchange.peerName.isEmpty() ? exchange.peerDeviceId : exchange.peerName;
    const QString userText = QStringLiteral(
        "对方：%1\n角色：%2\n状态：%3\n请求：%4\n答复：%5\n操作：%6\n文件：%7")
                                 .arg(peer.isEmpty() ? QStringLiteral("对方") : peer,
                                      exchange.role, exchange.status,
                                      exchange.requestText.left(600),
                                      exchange.replyText.left(600),
                                      actionsText.left(1500),
                                      transfersText.left(1000));

    QJsonArray messages;
    QJsonObject system;
    system.insert(QStringLiteral("role"), QStringLiteral("system"));
    system.insert(QStringLiteral("content"),
                  QStringLiteral("你是对话摘要助手。用一句简洁中文概括下面这次文件操作请求与结果，"
                                 "不超过120个字。只输出摘要正文，不要输出引号、Markdown、列表或前缀。"));
    messages.append(system);
    QJsonObject user;
    user.insert(QStringLiteral("role"), QStringLiteral("user"));
    user.insert(QStringLiteral("content"), userText);
    messages.append(user);

    QJsonObject body;
    body.insert(QStringLiteral("model"), config.model);
    body.insert(QStringLiteral("messages"), messages);
    body.insert(QStringLiteral("stream"), false);

    AwayAgentConfig summaryConfig = config;
    summaryConfig.timeoutMs = config.summaryTimeoutMs;
    summaryConfig.maxRetries = 0;
    const AwayLlmResponse response = callLlm(summaryConfig, body);
    if (!response.ok)
        return fallback;
    const QString cleaned = cleanSummaryText(response.content);
    if (cleaned.isEmpty())
        return fallback;
    if (usedLlm)
        *usedLlm = true;
    return cleaned;
}

AwayRequesterResult AwayAgent::runRequesterTurn(const QString &userText, const QString &peer,
                                                const AwayAgentConfig &config,
                                                const AskPeerCallback &askPeer)
{
    AwayRequesterResult result;
    QString configError;
    if (!config.transport && !isConfigured(config, &configError)) {
        result.errorCode = QStringLiteral("not_configured");
        result.error = configError;
        return result;
    }
    if (userText.trimmed().isEmpty()) {
        result.errorCode = QStringLiteral("invalid_argument");
        result.error = QStringLiteral("用户消息不能为空");
        return result;
    }

    QJsonArray messages;
    QJsonObject system;
    system.insert(QStringLiteral("role"), QStringLiteral("system"));
    system.insert(QStringLiteral("content"), requesterSystemPrompt());
    messages.append(system);
    QJsonObject user;
    user.insert(QStringLiteral("role"), QStringLiteral("user"));
    user.insert(QStringLiteral("content"),
                QStringLiteral("目标设备：%1\n用户消息：%2").arg(peer, userText));
    messages.append(user);

    QJsonObject body;
    body.insert(QStringLiteral("model"), config.model);
    body.insert(QStringLiteral("messages"), messages);
    body.insert(QStringLiteral("tools"), requesterToolDefinitions());
    body.insert(QStringLiteral("stream"), false);

    const AwayLlmResponse first = callLlm(config, body);
    if (!first.ok) {
        result.errorCode = first.errorCode == QLatin1String("not_configured")
                               ? QStringLiteral("not_configured")
                               : QStringLiteral("llm_failed");
        result.error = first.errorCode == QLatin1String("not_configured")
                           ? first.errorMessage
                           : QStringLiteral("LLM 调用失败：%1").arg(first.errorMessage);
        return result;
    }
    if (first.toolCalls.isEmpty()) {
        result.reply = first.content.trimmed();
        if (result.reply.isEmpty()) {
            result.errorCode = QStringLiteral("invalid_response");
            result.error = QStringLiteral("模型未返回内容");
            return result;
        }
        result.ok = true;
        return result;
    }

    AwayToolContext ctx;
    ctx.configDir = config.configDir.trimmed().isEmpty() ? Settings::configDir()
                                                         : config.configDir.trimmed();
    ctx.peer = peer;
    ctx.backupBeforeWrite = config.backupBeforeWrite;
    ctx.askPeer = [&askPeer, &result, &ctx](const QString &peerArg,
                                            const QString &text) -> QJsonObject {
        if (!askPeer) {
            result.errorCode = QStringLiteral("forbidden");
            result.error = QStringLiteral("当前没有可用的 ask_peer 回调");
            return errorJson(result.errorCode, result.error);
        }
        AwayRequestOutcome outcome = askPeer(peerArg.trimmed(), text);
        result.outcome = outcome;
        result.requestText = text;
        result.askedPeer = true;
        ctx.exchangeId = outcome.exchangeId;
        QJsonParseError parseError{};
        const QJsonDocument doc =
            QJsonDocument::fromJson(outcomeJsonText(outcome).toUtf8(), &parseError);
        return doc.isObject() ? doc.object()
                              : errorJson(QStringLiteral("invalid_response"),
                                          QStringLiteral("ask_peer 返回格式无效"));
    };

    QJsonObject assistant;
    assistant.insert(QStringLiteral("role"), QStringLiteral("assistant"));
    assistant.insert(QStringLiteral("content"), first.content);
    QJsonArray normalizedCalls;
    QJsonArray toolMessages;
    for (const QJsonValue &value : first.toolCalls) {
        const QJsonObject call = value.toObject();
        QString callId = call.value(QStringLiteral("id")).toString();
        if (callId.isEmpty())
            callId = QStringLiteral("call_%1").arg(generateId().left(8));
        const QJsonObject fn = call.value(QStringLiteral("function")).toObject();
        const QString name = fn.value(QStringLiteral("name")).toString().trimmed();
        const QString rawArgs = fn.value(QStringLiteral("arguments")).toString();
        QJsonObject normalizedFn;
        normalizedFn.insert(QStringLiteral("name"), name);
        normalizedFn.insert(QStringLiteral("arguments"),
                            rawArgs.trimmed().isEmpty() ? QStringLiteral("{}") : rawArgs);
        QJsonObject normalizedCall;
        normalizedCall.insert(QStringLiteral("id"), callId);
        normalizedCall.insert(QStringLiteral("type"), QStringLiteral("function"));
        normalizedCall.insert(QStringLiteral("function"), normalizedFn);
        normalizedCalls.append(normalizedCall);

        QJsonObject toolResult;
        if (name == QLatin1String("ask_peer")) {
            const bool alreadyTried = result.askedPeer;
            if (alreadyTried) {
                toolResult =
                    errorJson(QStringLiteral("budget_exhausted"),
                              QStringLiteral("一次用户发言最多调用一次 ask_peer"));
            } else {
                QJsonObject args;
                QString argsError;
                if (!parseArgsObject(rawArgs, &args, &argsError)) {
                    toolResult = errorJson(QStringLiteral("invalid_arguments"), argsError);
                } else {
                    AwayAction action;
                    toolResult = AwayTools::execute(QStringLiteral("ask_peer"), args, ctx, &action);
                }
            }
        } else {
            toolResult = errorJson(QStringLiteral("unknown_tool"),
                                   QStringLiteral("未知工具：%1").arg(name));
        }
        QJsonObject toolMessage;
        toolMessage.insert(QStringLiteral("role"), QStringLiteral("tool"));
        toolMessage.insert(QStringLiteral("tool_call_id"), callId);
        toolMessage.insert(QStringLiteral("name"), name);
        toolMessage.insert(QStringLiteral("content"),
                           QString::fromUtf8(
                               QJsonDocument(toolResult).toJson(QJsonDocument::Compact)));
        toolMessages.append(toolMessage);
    }
    assistant.insert(QStringLiteral("tool_calls"), normalizedCalls);
    messages.append(assistant);
    for (const QJsonValue &message : toolMessages)
        messages.append(message);

    if (!result.askedPeer) {
        result.reply = first.content.trimmed();
        if (result.reply.isEmpty())
            result.reply = QStringLiteral("无法发起请求：模型调用了不可用的工具");
        result.ok = true;
        return result;
    }

    QJsonObject followBody;
    followBody.insert(QStringLiteral("model"), config.model);
    followBody.insert(QStringLiteral("messages"), messages);
    followBody.insert(QStringLiteral("stream"), false);
    const AwayLlmResponse follow = callLlm(config, followBody);
    QString explanation = follow.ok ? follow.content.trimmed() : QString();
    if (explanation.isEmpty()) {
        explanation = result.outcome.replyText.trimmed();
        if (explanation.isEmpty())
            explanation = result.outcome.error.trimmed();
        if (explanation.isEmpty())
            explanation = result.outcome.ok ? QStringLiteral("请求已完成")
                                            : QStringLiteral("请求失败");
    }
    if (explanation.size() > 8000)
        explanation = explanation.left(7999) + QChar(0x2026);
    result.reply = explanation;
    result.ok = result.outcome.ok;
    if (!result.outcome.ok) {
        result.error = result.outcome.error;
        result.errorCode = result.outcome.errorCode.isEmpty() ? QStringLiteral("request_failed")
                                                              : result.outcome.errorCode;
    }
    return result;
}
