#include "core/FileContextMenuClient.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>

#include <memory>

namespace {

QVariantMap makeSeparator()
{
    QVariantMap m;
    m.insert(QStringLiteral("id"), QString());
    m.insert(QStringLiteral("label"), QString());
    m.insert(QStringLiteral("shortcut"), QString());
    m.insert(QStringLiteral("enabled"), false);
    m.insert(QStringLiteral("checked"), false);
    m.insert(QStringLiteral("separator"), true);
    m.insert(QStringLiteral("submenu"), QVariantList());
    return m;
}

bool isSeparatorMap(const QVariant &v)
{
    return v.toMap().value(QStringLiteral("separator")).toBool();
}

void trimSeparators(QVariantList *list)
{
    while (!list->isEmpty() && isSeparatorMap(list->first()))
        list->removeFirst();
    while (!list->isEmpty() && isSeparatorMap(list->last()))
        list->removeLast();
    for (int i = list->size() - 1; i > 0; --i) {
        if (isSeparatorMap(list->at(i)) && isSeparatorMap(list->at(i - 1)))
            list->removeAt(i);
    }
}

bool isPropertiesItem(const QString &rawId, const QString &label)
{
    if (rawId.compare(QStringLiteral("verb:properties"), Qt::CaseInsensitive) == 0)
        return true;
    return label == QStringLiteral("属性") || label.startsWith(QStringLiteral("属性("));
}

QString shellItemId(const QString &rawId)
{
    return rawId.isEmpty() ? QString() : QStringLiteral("shell:") + rawId;
}

QVariantList flattenSubmenu(const QJsonArray &rawSub, const QString &prefix);

QVariantList normalizeTopLevel(const QJsonArray &rawItems)
{
    QVariantList out;
    for (const QJsonValue &v : rawItems) {
        if (!v.isObject())
            continue;
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("separator")).toBool(false)) {
            if (!out.isEmpty() && !isSeparatorMap(out.last()))
                out.append(makeSeparator());
            continue;
        }
        const QString rawId = o.value(QStringLiteral("id")).toString();
        const QString label = o.value(QStringLiteral("label")).toString();
        if (isPropertiesItem(rawId, label))
            continue;
        QVariantMap m;
        m.insert(QStringLiteral("id"), shellItemId(rawId));
        m.insert(QStringLiteral("label"), label);
        m.insert(QStringLiteral("shortcut"), o.value(QStringLiteral("shortcut")).toString());
        m.insert(QStringLiteral("enabled"), o.value(QStringLiteral("enabled")).toBool(true));
        m.insert(QStringLiteral("checked"), o.value(QStringLiteral("checked")).toBool(false));
        m.insert(QStringLiteral("separator"), false);
        QVariantList sub;
        const QJsonArray rawSub = o.value(QStringLiteral("submenu")).toArray();
        if (!rawSub.isEmpty())
            sub = flattenSubmenu(rawSub, QString());
        trimSeparators(&sub);
        m.insert(QStringLiteral("submenu"), sub);
        if (rawId.isEmpty() && sub.isEmpty())
            continue;
        out.append(m);
    }
    trimSeparators(&out);
    return out;
}

QVariantList flattenSubmenu(const QJsonArray &rawSub, const QString &prefix)
{
    // FileMenu supports one submenu level; deeper Shell trees are flattened
    // into leaf entries with a "Parent › Child" label.
    QVariantList out;
    for (const QJsonValue &v : rawSub) {
        if (!v.isObject())
            continue;
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("separator")).toBool(false)) {
            if (!out.isEmpty() && !isSeparatorMap(out.last()))
                out.append(makeSeparator());
            continue;
        }
        const QString rawId = o.value(QStringLiteral("id")).toString();
        QString label = o.value(QStringLiteral("label")).toString();
        if (isPropertiesItem(rawId, label))
            continue;
        if (!prefix.isEmpty() && !label.isEmpty())
            label = prefix + QStringLiteral(" › ") + label;
        const QJsonArray sub = o.value(QStringLiteral("submenu")).toArray();
        if (!sub.isEmpty()) {
            const QVariantList leaves = flattenSubmenu(sub, label);
            for (const QVariant &leaf : leaves)
                out.append(leaf);
            continue;
        }
        if (rawId.isEmpty())
            continue;
        QVariantMap m;
        m.insert(QStringLiteral("id"), shellItemId(rawId));
        m.insert(QStringLiteral("label"), label);
        m.insert(QStringLiteral("shortcut"), o.value(QStringLiteral("shortcut")).toString());
        m.insert(QStringLiteral("enabled"), o.value(QStringLiteral("enabled")).toBool(true));
        m.insert(QStringLiteral("checked"), o.value(QStringLiteral("checked")).toBool(false));
        m.insert(QStringLiteral("separator"), false);
        m.insert(QStringLiteral("submenu"), QVariantList());
        out.append(m);
    }
    return out;
}

QString canonicalShellLabel(const QString &raw)
{
    QString s = raw.trimmed();
    for (;;) {
        if (s.endsWith(QStringLiteral("…")))
            s.chop(1);
        else if (s.endsWith(QStringLiteral("...")))
            s.chop(3);
        else
            break;
        s = s.trimmed();
    }
    return s;
}

void trimSeparators(QVariantList *list);

} // namespace

bool FileContextMenuClient::isDuplicateShellItem(const QVariantMap &item, bool background)
{
    if (item.value(QStringLiteral("separator")).toBool())
        return false;
    QString id = item.value(QStringLiteral("id")).toString();
    if (id.startsWith(QStringLiteral("shell:")))
        id = id.mid(6);
    const QString verb = id.startsWith(QStringLiteral("verb:")) ? id.mid(5).toLower()
                                                                : QString();
    const QString label = canonicalShellLabel(item.value(QStringLiteral("label")).toString());
    const QString lower = label.toLower();
    if (background) {
        if (verb == QStringLiteral("new") || label == QStringLiteral("新建") || lower == QStringLiteral("new"))
            return true;
        if (verb == QStringLiteral("refresh") || verb == QStringLiteral("refreshmenu")
            || label == QStringLiteral("刷新") || lower == QStringLiteral("refresh"))
            return true;
        if (label.startsWith(QStringLiteral("在终端中打开"))
            || lower == QStringLiteral("open in terminal")
            || lower.startsWith(QStringLiteral("open in windows terminal")))
            return true;
        return false;
    }
    if (verb == QStringLiteral("open") || label == QStringLiteral("打开") || lower == QStringLiteral("open"))
        return true;
    if (verb == QStringLiteral("openas") || label == QStringLiteral("打开方式")
        || lower == QStringLiteral("open with"))
        return true;
    if (verb == QStringLiteral("rename") || label == QStringLiteral("重命名")
        || lower == QStringLiteral("rename"))
        return true;
    // Tender's own 复制文件地址 (Ctrl+Shift+C) makes the Shell verb redundant.
    if (verb == QStringLiteral("copyaspath") || label == QStringLiteral("复制文件地址")
        || lower == QStringLiteral("copy as path"))
        return true;
    return false;
}

QVariantList FileContextMenuClient::filterDuplicateShellItems(const QVariantList &items,
                                                              bool background)
{
    QVariantList out;
    for (const QVariant &v : items) {
        const QVariantMap m = v.toMap();
        if (isDuplicateShellItem(m, background)) {
            // A submenu entry (e.g. 新建 ▸) is dropped as a whole.
            continue;
        }
        out.append(v);
    }
    trimSeparators(&out);
    return out;
}

FileContextMenuClient::FileContextMenuClient(QObject *parent)
    : QObject(parent)
{
}

FileContextMenuClient::~FileContextMenuClient()
{
    if (m_enumProcess) {
        m_enumProcess->kill();
        m_enumProcess->waitForFinished(200);
        m_enumProcess = nullptr;
    }
    if (m_process) {
        m_process->kill();
        m_process->waitForFinished(300);
        m_process = nullptr;
    }
}

QString FileContextMenuClient::defaultHostProgram()
{
    const QString override = QString::fromLocal8Bit(qgetenv("TENDER_CONTEXT_HOST_PROGRAM"));
    if (!override.isEmpty())
        return override;
    return QCoreApplication::applicationFilePath();
}

QJsonObject FileContextMenuClient::buildRequest(const QString &mode, const QString &folder,
                                                const QStringList &paths, bool background,
                                                const QString &itemId, int x, int y)
{
    QJsonObject req;
    req.insert(QStringLiteral("mode"), mode);
    req.insert(QStringLiteral("folder"), folder);
    QJsonArray arr;
    for (const QString &p : paths)
        arr.append(p);
    req.insert(QStringLiteral("paths"), arr);
    req.insert(QStringLiteral("background"), background);
    if (!itemId.isEmpty())
        req.insert(QStringLiteral("id"), itemId);
    if (x >= 0)
        req.insert(QStringLiteral("x"), x);
    if (y >= 0)
        req.insert(QStringLiteral("y"), y);
    return req;
}

QVariantList FileContextMenuClient::parseHostLines(const QByteArray &output, bool *ok,
                                                    bool *needFallback, QString *error)
{
    bool parsedOk = false;
    bool fallback = false;
    QString err;
    bool doneSeen = false;
    QJsonArray rawItems;

    const QList<QByteArray> lines = output.split('\n');
    for (const QByteArray &rawLine : lines) {
        const QByteArray line = rawLine.trimmed();
        if (line.isEmpty())
            continue;
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
        if (!doc.isObject())
            continue;
        const QJsonObject obj = doc.object();
        const QString type = obj.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("item")) {
            rawItems.append(obj);
        } else if (type == QStringLiteral("done")) {
            doneSeen = true;
            parsedOk = obj.value(QStringLiteral("ok")).toBool(false);
            fallback = obj.value(QStringLiteral("needFallback")).toBool(false);
            err = obj.value(QStringLiteral("error")).toString();
        }
    }
    if (!doneSeen) {
        parsedOk = false;
        fallback = true;
        if (err.isEmpty())
            err = QStringLiteral("helper produced no done line");
    }
    if (ok)
        *ok = parsedOk;
    if (needFallback)
        *needFallback = fallback || !parsedOk;
    if (error)
        *error = err;

    if (!parsedOk)
        return {};
    return normalizeTopLevel(rawItems);
}

QVariantList FileContextMenuClient::enumerateItems(const QString &folder,
                                                    const QStringList &paths, bool background,
                                                    bool *ok, bool *needFallback, QString *error,
                                                    int timeoutMs, const QString &hostProgram)
{
    auto fail = [&](const QString &message) -> QVariantList {
        if (ok)
            *ok = false;
        if (needFallback)
            *needFallback = true;
        if (error)
            *error = message;
        return {};
    };

    const QString program = hostProgram.isEmpty() ? defaultHostProgram() : hostProgram;
    if (program.isEmpty())
        return fail(QStringLiteral("host program unavailable"));

    QProcess proc;
    proc.setProgram(program);
    proc.setArguments({QStringLiteral("--context-menu-host")});
    proc.start();
    if (!proc.waitForStarted(800))
        return fail(QStringLiteral("helper start failed: ") + proc.errorString());

    const QJsonObject req = buildRequest(QStringLiteral("enumerate"), folder, paths, background);
    proc.write(QJsonDocument(req).toJson(QJsonDocument::Compact));
    proc.closeWriteChannel();
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(500);
        return fail(QStringLiteral("helper timeout"));
    }
    if (proc.exitStatus() != QProcess::NormalExit)
        return fail(QStringLiteral("helper crashed"));

    bool parsedOk = false;
    bool fallback = false;
    QString err;
    QVariantList items = parseHostLines(proc.readAllStandardOutput(), &parsedOk, &fallback, &err);
    if (!parsedOk) {
        const QString stderrText = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
        if (!stderrText.isEmpty() && err.isEmpty())
            err = stderrText.left(200);
        if (err.isEmpty())
            err = QStringLiteral("helper exit code %1").arg(proc.exitCode());
        return fail(err);
    }
    if (ok)
        *ok = true;
    if (needFallback)
        *needFallback = fallback;
    if (error)
        *error = QString();
    return items;
}

void FileContextMenuClient::enumerateAsync(int requestId, const QString &folder,
                                            const QStringList &paths, bool background,
                                            int timeoutMs)
{
    if (m_enumProcess) {
        m_enumProcess->kill();
        m_enumProcess->waitForFinished(200);
        m_enumProcess->deleteLater();
        m_enumProcess = nullptr;
    }
    const QString program = defaultHostProgram();
    if (program.isEmpty()) {
        emit enumerated(requestId, {}, false, true, QStringLiteral("host program unavailable"));
        return;
    }
    auto *proc = new QProcess(this);
    m_enumProcess = proc;
    auto finishedGuard = std::make_shared<bool>(false);
    auto complete = [this, proc, requestId, finishedGuard, background](const QString &forcedError) {
        if (*finishedGuard)
            return;
        *finishedGuard = true;
        if (m_enumProcess == proc)
            m_enumProcess = nullptr;
        bool ok = false;
        bool fallback = true;
        QString error = forcedError;
        QVariantList items;
        if (error.isEmpty()) {
            if (proc->exitStatus() != QProcess::NormalExit) {
                error = QStringLiteral("helper crashed");
            } else if (proc->error() == QProcess::FailedToStart) {
                error = QStringLiteral("helper start failed: ") + proc->errorString();
            } else {
                items = parseHostLines(proc->readAllStandardOutput(), &ok, &fallback, &error);
                if (!ok) {
                    const QString stderrText =
                        QString::fromLocal8Bit(proc->readAllStandardError()).trimmed();
                    if (!stderrText.isEmpty() && error.isEmpty())
                        error = stderrText.left(200);
                    if (error.isEmpty())
                        error = QStringLiteral("helper exit code %1").arg(proc->exitCode());
                } else {
                    items = filterDuplicateShellItems(items, background);
                }
            }
        }
        proc->deleteLater();
        emit enumerated(requestId, items, ok, fallback || !ok, error);
    };
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [complete](int, QProcess::ExitStatus) { complete(QString()); });
    connect(proc, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            complete(QString());
    });
    proc->setProgram(program);
    proc->setArguments({QStringLiteral("--context-menu-host")});
    proc->start();
    proc->write(QJsonDocument(buildRequest(QStringLiteral("enumerate"), folder, paths, background))
                    .toJson(QJsonDocument::Compact));
    proc->closeWriteChannel();
    if (timeoutMs > 0) {
        QTimer::singleShot(timeoutMs, this, [this, proc, complete]() {
            if (m_enumProcess != proc)
                return;
            proc->kill();
            complete(QStringLiteral("helper timeout"));
        });
    }
}

void FileContextMenuClient::runAsync(const QJsonObject &request, int timeoutMs)
{
    if (m_process) {
        m_process->kill();
        m_process->waitForFinished(300);
        m_process->deleteLater();
        m_process = nullptr;
    }
    const QString program = defaultHostProgram();
    if (program.isEmpty()) {
        emit finished();
        return;
    }
    auto *proc = new QProcess(this);
    m_process = proc;
    proc->setProgram(program);
    proc->setArguments({QStringLiteral("--context-menu-host")});

    auto release = [this, proc]() {
        if (m_process != proc)
            return;
        m_process = nullptr;
        proc->deleteLater();
        emit finished();
    };
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [release](int, QProcess::ExitStatus) { release(); });
    connect(proc, &QProcess::errorOccurred, this, [release](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            release();
    });

    proc->start();
    proc->write(QJsonDocument(request).toJson(QJsonDocument::Compact));
    proc->closeWriteChannel();
    if (timeoutMs > 0) {
        QTimer::singleShot(timeoutMs, this, [this, proc]() {
            if (m_process == proc)
                proc->kill();
        });
    }
}

void FileContextMenuClient::invokeCommand(const QString &folder, const QStringList &paths,
                                            bool background, const QString &itemId)
{
    runAsync(buildRequest(QStringLiteral("invoke"), folder, paths, background, itemId), 30000);
}

void FileContextMenuClient::popupNative(const QString &folder, const QStringList &paths,
                                          bool background, int x, int y)
{
    runAsync(buildRequest(QStringLiteral("popup"), folder, paths, background, QString(), x, y),
             0);
}
