#include "core/RunService.h"
#include "core/WindowRaise.h"

#include "core/RunMatcher.h"
#include "core/Settings.h"
#include "core/TerminalCommand.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <vector>

namespace {

constexpr wchar_t kRunMruKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\RunMRU";
constexpr wchar_t kAppPaths[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths";

QString expandEnvString(const QString &value)
{
    if (!value.contains(QLatin1Char('%')))
        return value;
    const std::wstring input = value.toStdWString();
    wchar_t buffer[4096];
    const DWORD n = ExpandEnvironmentStringsW(input.c_str(), buffer, 4096);
    if (n == 0 || n > 4096)
        return value;
    return QString::fromWCharArray(buffer);
}

QString regStringValue(HKEY root, const std::wstring &subKey, const wchar_t *valueName)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return {};
    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &size);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0) {
        RegCloseKey(key);
        return {};
    }
    const DWORD chars = size / sizeof(wchar_t);
    std::wstring buffer(chars + 1, L'\0');
    rc = RegQueryValueExW(key, valueName, nullptr, &type,
                          reinterpret_cast<LPBYTE>(buffer.data()), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS)
        return {};
    QString value = QString::fromWCharArray(buffer.c_str());
    if (type == REG_EXPAND_SZ)
        value = expandEnvString(value);
    return value;
}

QStringList regSubKeys(HKEY root, const wchar_t *subKey)
{
    QStringList out;
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ | KEY_ENUMERATE_SUB_KEYS, &key) != ERROR_SUCCESS)
        return out;
    DWORD index = 0;
    wchar_t name[512];
    for (;;) {
        DWORD nameLen = 512;
        const LONG rc = RegEnumKeyExW(key, index++, name, &nameLen, nullptr, nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            continue;
        out.append(QString::fromWCharArray(name, static_cast<int>(nameLen)));
    }
    RegCloseKey(key);
    return out;
}

void splitFirstToken(const QString &input, QString *first, QString *rest)
{
    const QString t = input.trimmed();
    first->clear();
    rest->clear();
    if (t.isEmpty())
        return;
    if (t.startsWith(QLatin1Char('"'))) {
        const int end = t.indexOf(QLatin1Char('"'), 1);
        if (end > 0) {
            *first = t.mid(1, end - 1);
            *rest = t.mid(end + 1).trimmed();
            return;
        }
        *first = t.mid(1);
        return;
    }
    int i = 0;
    while (i < t.size() && !t.at(i).isSpace())
        ++i;
    *first = t.left(i);
    *rest = t.mid(i).trimmed();
}

QString cleanQuotedPath(const QString &value)
{
    QString s = value.trimmed();
    if (s.startsWith(QLatin1Char('"'))) {
        const int end = s.indexOf(QLatin1Char('"'), 1);
        if (end > 0)
            s = s.mid(1, end - 1);
    }
    return s.trimmed();
}

bool looksLikeUri(const QString &value)
{
    if (value.startsWith(QStringLiteral("\\\\")))
        return true;
    // Scheme with at least two characters so "C:" is treated as a drive path.
    static const QRegularExpression re(QStringLiteral("^[A-Za-z][A-Za-z0-9+.\\-]+:"));
    return re.match(value).hasMatch();
}

QVariantMap makeExeCandidate(const QString &name, const QString &path)
{
    QVariantMap map;
    map.insert(QStringLiteral("name"), name);
    map.insert(QStringLiteral("displayName"), name);
    map.insert(QStringLiteral("matchKey"), name);
    map.insert(QStringLiteral("detail"), QDir::toNativeSeparators(path));
    map.insert(QStringLiteral("kind"), QStringLiteral("exe"));
    map.insert(QStringLiteral("execute"), QDir::toNativeSeparators(path));
    return map;
}

QVariantMap makeHistoryCandidate(const QString &command)
{
    QString first, rest;
    splitFirstToken(command, &first, &rest);
    QVariantMap map;
    map.insert(QStringLiteral("name"), command);
    map.insert(QStringLiteral("displayName"), command);
    map.insert(QStringLiteral("matchKey"), first);
    map.insert(QStringLiteral("detail"), QStringLiteral("历史"));
    map.insert(QStringLiteral("kind"), QStringLiteral("history"));
    map.insert(QStringLiteral("execute"), command);
    return map;
}

} // namespace

RunService::RunService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
}

void RunService::ensureCandidates()
{
    if (m_collected)
        return;
    m_collected = true;
    loadExeCandidates();
    loadHistoryCandidates();
}

void RunService::loadExeCandidates()
{
    QHash<QString, QVariantMap> byKey;

    const QStringList pathDirs = qEnvironmentVariable("PATH").split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (QString dirPath : pathDirs) {
        dirPath = cleanQuotedPath(expandEnvString(dirPath));
        if (dirPath.isEmpty())
            continue;
        const QDir dir(dirPath);
        if (!dir.exists())
            continue;
        const QFileInfoList entries = dir.entryInfoList(
            QStringList{QStringLiteral("*.exe"), QStringLiteral("*.com"),
                        QStringLiteral("*.bat"), QStringLiteral("*.cmd")},
            QDir::Files, QDir::Name);
        for (const QFileInfo &info : entries) {
            const QString name = info.completeBaseName();
            const QString key = name.toLower();
            if (name.isEmpty() || byKey.contains(key))
                continue;
            byKey.insert(key, makeExeCandidate(name, info.absoluteFilePath()));
        }
    }

    const std::wstring appPaths = kAppPaths;
    const std::vector<std::pair<HKEY, std::wstring>> roots = {
        {HKEY_LOCAL_MACHINE, appPaths},
        {HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\App Paths"},
        {HKEY_CURRENT_USER, appPaths}
    };
    for (const auto &root : roots) {
        for (const QString &subKey : regSubKeys(root.first, root.second.c_str())) {
            const QString base = QFileInfo(subKey).completeBaseName();
            const QString key = base.toLower();
            if (base.isEmpty() || byKey.contains(key))
                continue;
            const QString value = regStringValue(root.first, root.second + L"\\" + subKey.toStdWString(), nullptr);
            QString path = cleanQuotedPath(expandEnvString(value));
            if (path.isEmpty() || !QFileInfo(path).isFile())
                path = subKey;
            byKey.insert(key, makeExeCandidate(base, path));
        }
    }

    m_exeCandidates.clear();
    m_exeCandidates.reserve(byKey.size());
    for (const QVariantMap &map : byKey)
        m_exeCandidates.append(map);
    std::sort(m_exeCandidates.begin(), m_exeCandidates.end(),
              [](const QVariant &a, const QVariant &b) {
                  return a.toMap().value(QStringLiteral("name")).toString().toLower()
                      < b.toMap().value(QStringLiteral("name")).toString().toLower();
              });
}

void RunService::loadHistoryCandidates()
{
    m_historyCandidates.clear();
    QSet<QString> seen;
    const auto add = [this, &seen](const QString &command) {
        const QString trimmed = command.trimmed();
        if (trimmed.isEmpty())
            return;
        const QString key = trimmed.toLower();
        if (seen.contains(key))
            return;
        seen.insert(key);
        m_historyCandidates.append(makeHistoryCandidate(trimmed));
    };

    if (m_settings) {
        for (const QString &line : m_settings->runHistory())
            add(line);
    }

    const QString order = regStringValue(HKEY_CURRENT_USER, kRunMruKey, L"MRUList");
    const auto addFromMru = [this, &add, &seen](const QChar letter) {
        const wchar_t name[2] = {static_cast<wchar_t>(letter.unicode()), L'\0'};
        QString command = regStringValue(HKEY_CURRENT_USER, kRunMruKey, name);
        if (command.endsWith(QStringLiteral("\\1")))
            command.chop(2);
        command = command.trimmed();
        if (!command.isEmpty() && !seen.contains(command.toLower()))
            add(command);
    };
    for (const QChar ch : order)
        addFromMru(ch);

    if (m_historyCandidates.size() > 20)
        m_historyCandidates = m_historyCandidates.mid(0, 20);
}

void RunService::prepare()
{
    ensureCandidates();
    loadHistoryCandidates();
    QString initial;
    if (m_settings)
        initial = m_settings->runLast();
    if (initial.isEmpty() && !m_historyCandidates.isEmpty()) {
        initial = m_historyCandidates.first().toMap()
                      .value(QStringLiteral("execute")).toString();
    }
    m_historyIndex = -1;
    m_historyDraft.clear();
    applyQuery(initial);
}

void RunService::rememberLastInput()
{
    if (!m_settings)
        return;
    const QString trimmed = m_query.trimmed();
    if (!trimmed.isEmpty())
        m_settings->setRunLast(trimmed);
}

void RunService::setQuery(const QString &query)
{
    m_historyIndex = -1;
    m_historyDraft.clear();
    applyQuery(query);
}

void RunService::applyQuery(const QString &query)
{
    m_query = query;
    if (!m_error.isEmpty())
        setError(QString());
    refreshCandidates();
    emit queryChanged();
    emit candidatesChanged();
}

void RunService::browseHistory(int delta)
{
    ensureCandidates();
    if (m_historyCandidates.isEmpty())
        return;
    const int count = m_historyCandidates.size();
    if (delta < 0) {
        if (m_historyIndex == -1) {
            m_historyDraft = m_query;
            m_historyIndex = 0;
        } else if (m_historyIndex < count - 1) {
            ++m_historyIndex;
        } else {
            return;
        }
    } else if (delta > 0) {
        if (m_historyIndex == -1)
            return;
        if (m_historyIndex > 0) {
            --m_historyIndex;
        } else {
            m_historyIndex = -1;
            applyQuery(m_historyDraft);
            return;
        }
    } else {
        return;
    }
    const QString command = m_historyCandidates.at(m_historyIndex).toMap()
                                .value(QStringLiteral("execute")).toString();
    applyQuery(command);
}

void RunService::refreshCandidates()
{
    ensureCandidates();
    m_hintMode.clear();
    m_hintText.clear();
    const QString trimmed = m_query.trimmed();
    if (trimmed.isEmpty()) {
        m_candidates.clear();
        return;
    }

    QString first, rest;
    splitFirstToken(trimmed, &first, &rest);
    const QString feed = rest.isEmpty() ? trimmed : first;

    QVariantList matched = RunMatcher::match(m_exeCandidates, feed, 8);
    for (QVariant &value : matched) {
        QVariantMap map = value.toMap();
        const QString name = map.value(QStringLiteral("name")).toString();
        if (!rest.isEmpty()) {
            map.insert(QStringLiteral("displayName"), name + QLatin1Char(' ') + rest);
            map.insert(QStringLiteral("execute"),
                       map.value(QStringLiteral("execute")).toString() + QLatin1Char(' ') + rest);
        } else {
            map.insert(QStringLiteral("displayName"), name);
        }
        value = map;
    }
    m_candidates = matched;

    // 历史浏览时不显示候选提示。
    if (m_historyIndex >= 0 || m_candidates.isEmpty())
        return;
    const QVariantMap top = m_candidates.first().toMap();
    const QString name = top.value(QStringLiteral("name")).toString();
    const QString display = top.value(QStringLiteral("displayName")).toString();
    const QString typedNorm = RunMatcher::normalizeName(first);
    const QString nameNorm = RunMatcher::normalizeName(name);
    if (rest.isEmpty() && name.startsWith(first, Qt::CaseInsensitive) && name.size() > first.size()) {
        m_hintMode = QStringLiteral("suffix");
        m_hintText = name.mid(first.size());
    } else if (display.compare(trimmed, Qt::CaseInsensitive) != 0
               && (nameNorm != typedNorm || !rest.isEmpty())) {
        m_hintMode = QStringLiteral("arrow");
        m_hintText = display;
    }
}

bool RunService::executeSelected()
{
    if (m_candidates.isEmpty())
        return false;
    const QVariantMap map = m_candidates.first().toMap();
    const QString line = map.value(QStringLiteral("execute")).toString();
    if (line.trimmed().isEmpty())
        return false;
    if (!executeLine(line, false))
        return false;
    const QString display = map.value(QStringLiteral("displayName")).toString();
    addHistoryEntry(display.isEmpty() ? line : display);
    if (m_settings)
        m_settings->setRunLast(display.isEmpty() ? line : display);
    m_historyIndex = -1;
    m_historyDraft.clear();
    emit executed();
    return true;
}

bool RunService::executeRaw(bool asAdmin)
{
    const QString line = m_query.trimmed();
    if (line.isEmpty()) {
        setError(QStringLiteral("请输入要运行的命令"));
        return false;
    }
    if (!executeLine(line, asAdmin))
        return false;
    addHistoryEntry(line);
    if (m_settings)
        m_settings->setRunLast(line);
    m_historyIndex = -1;
    m_historyDraft.clear();
    emit executed();
    return true;
}

void RunService::addHistoryEntry(const QString &line)
{
    if (!m_settings)
        return;
    QStringList history = m_settings->runHistory();
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty())
        return;
    for (int i = history.size() - 1; i >= 0; --i) {
        if (history.at(i).trimmed().compare(trimmed, Qt::CaseInsensitive) == 0)
            history.removeAt(i);
    }
    history.prepend(trimmed);
    if (history.size() > 20)
        history = history.mid(0, 20);
    m_settings->setRunHistory(history);
    loadHistoryCandidates();
}

bool RunService::executeLine(const QString &line, bool asAdmin)
{
    const QString expanded = expandEnvString(line).trimmed();
    if (expanded.isEmpty()) {
        setError(QStringLiteral("请输入要运行的命令"));
        return false;
    }

    // Tender entry takeover: cmd / powershell / pwsh / wsl / omp / wt run
    // inside Tender's embedded ConPTY terminal, never an external console.
    if (!asAdmin && m_terminalLauncher) {
        const TerminalCommandPlan plan = TerminalCommand::resolve(expanded);
        if (plan.terminal) {
            if (!plan.error.isEmpty()) {
                setError(plan.error);
                return false;
            }
            QString launchError;
            if (!m_terminalLauncher(plan.commandLine, plan.workingDirectory,
                                    plan.displayName, &launchError)) {
                setError(launchError.isEmpty() ? QStringLiteral("无法打开 Tender 终端")
                                               : launchError);
                return false;
            }
            setError(QString());
            return true;
        }
    }

    QString file;
    QString params;
    if (looksLikeUri(expanded) || QFileInfo(expanded).exists()) {
        file = expanded;
    } else if (expanded.startsWith(QLatin1Char('"'))) {
        splitFirstToken(expanded, &file, &params);
    } else {
        bool found = false;
        for (int i = 0; i < expanded.size(); ++i) {
            if (!expanded.at(i).isSpace())
                continue;
            const QString prefix = expanded.left(i);
            if (QFileInfo(prefix).exists() && QFileInfo(prefix).isFile()) {
                file = prefix;
                params = expanded.mid(i).trimmed();
                found = true;
                break;
            }
        }
        if (!found) {
            QString first;
            splitFirstToken(expanded, &first, &params);
            if (params.isEmpty()) {
                file = expanded;
                params.clear();
            } else {
                file = first;
            }
        }
    }

    const QString nativeFile = QDir::toNativeSeparators(file);
    const QString home = QDir::toNativeSeparators(qEnvironmentVariable("USERPROFILE"));
    std::wstring wfile = nativeFile.toStdWString();
    std::wstring wparams = params.toStdWString();
    std::wstring wdir = home.toStdWString();
    std::wstring wverb = asAdmin ? L"runas" : L"open";

    DWORD launchErr = 0;
    const bool ok = winraise::launchAndRaise([&](DWORD *pid) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = wverb.c_str();
        sei.lpFile = wfile.c_str();
        sei.lpParameters = params.isEmpty() ? nullptr : wparams.c_str();
        sei.lpDirectory = wdir.empty() ? nullptr : wdir.c_str();
        sei.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&sei)) {
            launchErr = GetLastError();
            return false;
        }
        if (sei.hProcess) {
            if (pid)
                *pid = GetProcessId(sei.hProcess);
            CloseHandle(sei.hProcess);
        }
        return true;
    });
    if (!ok) {
        const DWORD err = launchErr;
        switch (err) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            setError(QStringLiteral("Windows 找不到“%1”。请检查拼写后重试。").arg(expanded));
            break;
        case ERROR_CANCELLED:
            setError(QStringLiteral("已取消管理员授权。"));
            break;
        case ERROR_ACCESS_DENIED:
            setError(QStringLiteral("拒绝访问。"));
            break;
        case ERROR_NO_ASSOCIATION:
            setError(QStringLiteral("没有可打开该文件或链接的应用。"));
            break;
        default:
            setError(QStringLiteral("无法运行（错误 %1）").arg(static_cast<qulonglong>(err)));
            break;
        }
        return false;
    }
    setError(QString());
    return true;
}

void RunService::setError(const QString &message)
{
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

bool RunService::probeToFile(const QString &file, const QString &query)
{
    Settings settings;
    RunService service(&settings);
    service.prepare();
    service.setQuery(query);

    QJsonObject root;
    root.insert(QStringLiteral("query"), query);
    root.insert(QStringLiteral("hintMode"), service.hintMode());
    root.insert(QStringLiteral("hintText"), service.hintText());
    QJsonArray arr;
    for (const QVariant &v : service.candidates()) {
        const QVariantMap map = v.toMap();
        QJsonObject obj;
        obj.insert(QStringLiteral("name"), map.value(QStringLiteral("name")).toString());
        obj.insert(QStringLiteral("displayName"), map.value(QStringLiteral("displayName")).toString());
        obj.insert(QStringLiteral("detail"), map.value(QStringLiteral("detail")).toString());
        obj.insert(QStringLiteral("kind"), map.value(QStringLiteral("kind")).toString());
        obj.insert(QStringLiteral("execute"), map.value(QStringLiteral("execute")).toString());
        arr.append(obj);
    }
    root.insert(QStringLiteral("candidates"), arr);
    QFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}
