#include "core/TerminalCommand.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace {

QString expandEnv(const QString &value)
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

QString cleanToken(QString token)
{
    token = token.trimmed();
    if (token.size() >= 2 && token.startsWith(QLatin1Char('"'))
        && token.endsWith(QLatin1Char('"')))
        token = token.mid(1, token.size() - 2);
    return token;
}

QStringList pathexts()
{
    QStringList exts = qEnvironmentVariable("PATHEXT", QStringLiteral(".COM;.EXE;.BAT;.CMD"))
                           .split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (QString &ext : exts) {
        ext = ext.trimmed().toLower();
        if (!ext.startsWith(QLatin1Char('.')))
            ext.prepend(QLatin1Char('.'));
    }
    if (exts.isEmpty())
        exts = {QStringLiteral(".exe"), QStringLiteral(".cmd"), QStringLiteral(".bat")};
    return exts;
}

bool isFile(const QString &path)
{
    if (path.isEmpty())
        return false;
    const QFileInfo fi(path);
    return fi.exists() && fi.isFile();
}

QString findInDir(const QString &dirPath, const QString &name)
{
    if (dirPath.isEmpty())
        return {};
    QDir dir(cleanToken(expandEnv(dirPath)));
    if (!dir.exists())
        return {};
    const QFileInfo direct(dir.filePath(name));
    if (direct.exists() && direct.isFile())
        return QDir::toNativeSeparators(direct.absoluteFilePath());
    if (QFileInfo(name).suffix().isEmpty()) {
        for (const QString &ext : pathexts()) {
            const QFileInfo fi(dir.filePath(name + ext));
            if (fi.exists() && fi.isFile())
                return QDir::toNativeSeparators(fi.absoluteFilePath());
        }
    }
    return {};
}

QString stemOf(const QString &token)
{
    QString base = cleanToken(token);
    const int slash = qMax(base.lastIndexOf(QLatin1Char('\\')), base.lastIndexOf(QLatin1Char('/')));
    if (slash >= 0)
        base = base.mid(slash + 1);
    base = base.toLower();
    for (const QString &ext : {QStringLiteral(".exe"), QStringLiteral(".cmd"),
                               QStringLiteral(".bat"), QStringLiteral(".com")}) {
        if (base.endsWith(ext)) {
            base.chop(ext.size());
            break;
        }
    }
    return base;
}

bool isKnownShellStem(const QString &stem)
{
    return stem == QStringLiteral("cmd") || stem == QStringLiteral("powershell")
        || stem == QStringLiteral("pwsh") || stem == QStringLiteral("wsl")
        || stem == QStringLiteral("omp") || stem == QStringLiteral("wt");
}

} // namespace

QString TerminalCommand::quoteArg(const QString &arg)
{
    // Windows command-line quoting (CommandLineToArgvW compatible).
    if (!arg.isEmpty() && !arg.contains(QLatin1Char(' ')) && !arg.contains(QLatin1Char('\t'))
        && !arg.contains(QLatin1Char('"')))
        return arg;
    QString out = QStringLiteral("\"");
    int backslashes = 0;
    for (QChar ch : arg) {
        if (ch == QLatin1Char('\\')) {
            ++backslashes;
        } else if (ch == QLatin1Char('"')) {
            out += QString(backslashes * 2 + 1, QLatin1Char('\\'));
            out += ch;
            backslashes = 0;
        } else {
            if (backslashes > 0) {
                out += QString(backslashes, QLatin1Char('\\'));
                backslashes = 0;
            }
            out += ch;
        }
    }
    if (backslashes > 0)
        out += QString(backslashes * 2, QLatin1Char('\\'));
    out += QLatin1Char('"');
    return out;
}

QStringList TerminalCommand::splitArgs(const QString &line)
{
    QStringList out;
    QString cur;
    bool inQuote = false;
    bool started = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (ch == QLatin1Char('"')) {
            inQuote = !inQuote;
            started = true;
            continue;
        }
        if (!inQuote && ch.isSpace()) {
            if (started) {
                out.append(cur);
                cur.clear();
                started = false;
            }
            continue;
        }
        cur += ch;
        started = true;
    }
    if (started)
        out.append(cur);
    return out;
}

bool TerminalCommand::takeFirstToken(const QString &line, QString *first, QString *rest)
{
    const QString t = line.trimmed();
    first->clear();
    rest->clear();
    if (t.isEmpty())
        return false;
    if (t.startsWith(QLatin1Char('"'))) {
        const int end = t.indexOf(QLatin1Char('"'), 1);
        if (end > 0) {
            *first = t.mid(1, end - 1);
            *rest = t.mid(end + 1).trimmed();
            return true;
        }
        *first = t.mid(1);
        return true;
    }
    int i = 0;
    while (i < t.size() && !t.at(i).isSpace())
        ++i;
    *first = t.left(i);
    *rest = t.mid(i).trimmed();
    return true;
}

QString TerminalCommand::resolveExecutable(const QString &name)
{
    const QString token = cleanToken(name);
    if (token.isEmpty())
        return {};
    if (token.contains(QLatin1Char('/')) || token.contains(QLatin1Char('\\'))) {
        if (isFile(token))
            return QDir::toNativeSeparators(QFileInfo(token).absoluteFilePath());
        if (QFileInfo(token).suffix().isEmpty()) {
            for (const QString &ext : pathexts()) {
                if (isFile(token + ext))
                    return QDir::toNativeSeparators(QFileInfo(token + ext).absoluteFilePath());
            }
        }
        return {};
    }

    const QStringList pathDirs = qEnvironmentVariable("PATH")
                                     .split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &dir : pathDirs) {
        const QString hit = findInDir(dir, token);
        if (!hit.isEmpty())
            return hit;
    }

    // Common install locations not always present in the inherited PATH.
    QStringList extraDirs;
    const QString appData = qEnvironmentVariable("APPDATA");
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    const QString userProfile = qEnvironmentVariable("USERPROFILE");
    const QString programFiles = qEnvironmentVariable("ProgramFiles");
    if (!appData.isEmpty())
        extraDirs << appData + QStringLiteral("/npm");
    if (!localAppData.isEmpty())
        extraDirs << localAppData + QStringLiteral("/Microsoft/WindowsApps");
    if (!userProfile.isEmpty())
        extraDirs << userProfile + QStringLiteral("/.bun/bin")
                  << userProfile + QStringLiteral("/scoop/shims");
    if (!programFiles.isEmpty())
        extraDirs << programFiles + QStringLiteral("/PowerShell/7")
                  << programFiles + QStringLiteral("/nodejs");
    extraDirs << QStringLiteral("C:/Windows/System32") << QStringLiteral("C:/Windows");
    for (const QString &dir : extraDirs) {
        const QString hit = findInDir(dir, token);
        if (!hit.isEmpty())
            return hit;
    }

    const QString found = QStandardPaths::findExecutable(token);
    if (!found.isEmpty())
        return QDir::toNativeSeparators(found);
    return {};
}

QString TerminalCommand::resolveCmdExe()
{
    QString cmd = resolveExecutable(QStringLiteral("cmd.exe"));
    if (cmd.isEmpty()) {
        const QString fallback = QStringLiteral("C:/Windows/System32/cmd.exe");
        if (isFile(fallback))
            cmd = QDir::toNativeSeparators(fallback);
    }
    return cmd;
}

TerminalCommandPlan TerminalCommand::shellPlan(const QString &shell, const QString &directory)
{
    const QString s = shell.trimmed().toLower();
    TerminalCommandPlan plan;
    plan.terminal = true;
    plan.shell = s.isEmpty() ? QStringLiteral("cmd") : s;
    plan.workingDirectory = directory;
    QString exe;
    if (plan.shell == QStringLiteral("cmd")) {
        exe = resolveCmdExe();
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 cmd.exe");
            return plan;
        }
        plan.commandLine = quoteArg(exe) + QStringLiteral(" /K");
        plan.displayName = QStringLiteral("cmd");
    } else if (plan.shell == QStringLiteral("powershell")) {
        exe = resolveExecutable(QStringLiteral("powershell.exe"));
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 Windows PowerShell（powershell.exe）");
            return plan;
        }
        plan.commandLine = quoteArg(exe) + QStringLiteral(" -NoLogo");
        plan.displayName = QStringLiteral("powershell");
    } else if (plan.shell == QStringLiteral("pwsh")) {
        exe = resolveExecutable(QStringLiteral("pwsh.exe"));
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 PowerShell 7（pwsh.exe）");
            return plan;
        }
        plan.commandLine = quoteArg(exe) + QStringLiteral(" -NoLogo");
        plan.displayName = QStringLiteral("pwsh");
    } else if (plan.shell == QStringLiteral("wsl")) {
        exe = resolveExecutable(QStringLiteral("wsl.exe"));
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 WSL（wsl.exe）");
            return plan;
        }
        plan.commandLine = quoteArg(exe);
        plan.displayName = QStringLiteral("wsl");
    } else if (plan.shell == QStringLiteral("omp")) {
        exe = resolveExecutable(QStringLiteral("omp"));
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 omp");
            return plan;
        }
        if (exe.endsWith(QStringLiteral(".cmd"), Qt::CaseInsensitive)
            || exe.endsWith(QStringLiteral(".bat"), Qt::CaseInsensitive)) {
            const QString cmd = resolveCmdExe();
            plan.commandLine = quoteArg(cmd) + QStringLiteral(" /d /s /c \"")
                + quoteArg(exe) + QLatin1Char('"');
        } else {
            plan.commandLine = quoteArg(exe);
        }
        plan.displayName = QStringLiteral("omp");
    } else {
        // Unknown custom shell name: treat as executable name.
        exe = resolveExecutable(plan.shell);
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到终端程序“%1”").arg(plan.shell);
            return plan;
        }
        plan.commandLine = quoteArg(exe);
        plan.displayName = plan.shell;
    }
    return plan;
}

TerminalCommandPlan TerminalCommand::resolveKnown(const QString &stem, const QString &firstToken,
                                                  const QString &rest, const QString &input,
                                                  const QString &homeDir)
{
    Q_UNUSED(homeDir);
    TerminalCommandPlan plan;
    plan.terminal = true;
    plan.shell = stem;
    plan.displayName = stem;

    if (stem == QStringLiteral("cmd")) {
        QString exe;
        if (firstToken.contains(QLatin1Char('/')) || firstToken.contains(QLatin1Char('\\')))
            exe = resolveExecutable(firstToken);
        if (exe.isEmpty())
            exe = resolveCmdExe();
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 cmd.exe");
            return plan;
        }
        plan.commandLine = quoteArg(exe) + (rest.isEmpty() ? QStringLiteral(" /K") : QLatin1Char(' ') + rest);
        return plan;
    }
    if (stem == QStringLiteral("powershell")) {
        const QString exe = resolveExecutable(QStringLiteral("powershell.exe"));
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 Windows PowerShell（powershell.exe）");
            return plan;
        }
        plan.commandLine = quoteArg(exe) + (rest.isEmpty() ? QStringLiteral(" -NoLogo") : QLatin1Char(' ') + rest);
        return plan;
    }
    if (stem == QStringLiteral("pwsh")) {
        const QString exe = resolveExecutable(QStringLiteral("pwsh.exe"));
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 PowerShell 7（pwsh.exe）");
            return plan;
        }
        plan.commandLine = quoteArg(exe) + (rest.isEmpty() ? QStringLiteral(" -NoLogo") : QLatin1Char(' ') + rest);
        return plan;
    }
    if (stem == QStringLiteral("wsl")) {
        QString exe;
        if (firstToken.contains(QLatin1Char('/')) || firstToken.contains(QLatin1Char('\\')))
            exe = resolveExecutable(firstToken);
        if (exe.isEmpty())
            exe = resolveExecutable(QStringLiteral("wsl.exe"));
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("找不到 WSL（wsl.exe）");
            return plan;
        }
        plan.commandLine = quoteArg(exe) + (rest.isEmpty() ? QString() : QLatin1Char(' ') + rest);
        return plan;
    }
    if (stem == QStringLiteral("omp")) {
        QString exe;
        if (firstToken.contains(QLatin1Char('/')) || firstToken.contains(QLatin1Char('\\')))
            exe = resolveExecutable(firstToken);
        if (exe.isEmpty())
            exe = resolveExecutable(QStringLiteral("omp"));
        if (exe.isEmpty()) {
            plan.error = QStringLiteral("Windows 找不到“omp”。请确认已安装并在 PATH 中。");
            return plan;
        }
        if (exe.endsWith(QStringLiteral(".cmd"), Qt::CaseInsensitive)
            || exe.endsWith(QStringLiteral(".bat"), Qt::CaseInsensitive)) {
            const QString cmd = resolveCmdExe();
            if (cmd.isEmpty()) {
                plan.error = QStringLiteral("找不到 cmd.exe，无法运行 omp");
                return plan;
            }
            plan.commandLine = quoteArg(cmd) + QStringLiteral(" /d /s /c \"")
                + quoteArg(exe) + (rest.isEmpty() ? QString() : QLatin1Char(' ') + rest)
                + QLatin1Char('"');
        } else {
            plan.commandLine = quoteArg(exe) + (rest.isEmpty() ? QString() : QLatin1Char(' ') + rest);
        }
        return plan;
    }
    if (stem == QStringLiteral("wt")) {
        // Map Windows Terminal invocations onto one Tender terminal.
        QStringList tokens = splitArgs(rest);
        QString workDir;
        QString profile;
        int i = 0;
        while (i < tokens.size()) {
            const QString t = tokens.at(i);
            const QString tl = t.toLower();
            if (tl == QStringLiteral("new-tab") || tl == QStringLiteral("nt")) {
                ++i;
                continue;
            }
            if ((tl == QStringLiteral("-d") || tl == QStringLiteral("--startingdirectory"))
                    && i + 1 < tokens.size()) {
                workDir = tokens.at(i + 1);
                i += 2;
                continue;
            }
            if (tl.startsWith(QStringLiteral("--startingdirectory="))) {
                workDir = t.mid(t.indexOf(QLatin1Char('=')) + 1);
                ++i;
                continue;
            }
            if ((tl == QStringLiteral("-p") || tl == QStringLiteral("--profile"))
                    && i + 1 < tokens.size()) {
                profile = tokens.at(i + 1);
                i += 2;
                continue;
            }
            if (tl == QStringLiteral("--")) {
                ++i;
                break;
            }
            if (t.startsWith(QLatin1Char('-')))
                break;
            break;
        }
        QStringList remaining = tokens.mid(i);
        TerminalCommandPlan inner;
        if (!remaining.isEmpty() && isKnownShellStem(stemOf(remaining.first()))) {
            const QString subLine = remaining.join(QLatin1Char(' '));
            QString subFirst, subRest;
            takeFirstToken(subLine, &subFirst, &subRest);
            inner = resolveKnown(stemOf(subFirst), subFirst, subRest, subLine, homeDir);
        } else if (profile.toLower().contains(QStringLiteral("powershell"))
                   || profile.toLower().contains(QStringLiteral("pwsh"))) {
            inner = shellPlan(profile.toLower().contains(QStringLiteral("pwsh"))
                                  ? QStringLiteral("pwsh") : QStringLiteral("powershell"));
        } else if (profile.toLower().contains(QStringLiteral("command prompt"))
                   || profile.toLower().contains(QStringLiteral("cmd"))) {
            inner = shellPlan(QStringLiteral("cmd"));
        } else if (!profile.isEmpty()) {
            // Most non-Windows profiles are WSL distros (e.g. Ubuntu).
            inner = shellPlan(QStringLiteral("wsl"));
            if (inner.error.isEmpty())
                inner.commandLine += QLatin1Char(' ') + quoteArg(QStringLiteral("-d")) + QLatin1Char(' ') + quoteArg(profile);
        } else {
            inner = shellPlan(QStringLiteral("cmd"));
        }
        if (inner.error.isEmpty() && !remaining.isEmpty() && !isKnownShellStem(stemOf(remaining.first()))
                && profile.isEmpty()) {
            // `wt <command...>`: run the command in the shell and keep the
            // window open showing its exit status.
            const QString cmd = resolveCmdExe();
            if (!cmd.isEmpty()) {
                inner = shellPlan(QStringLiteral("cmd"));
                inner.commandLine = quoteArg(cmd) + QStringLiteral(" /c ")
                    + remaining.join(QLatin1Char(' '));
            }
        }
        if (inner.error.isEmpty() && !workDir.isEmpty())
            inner.workingDirectory = QDir::toNativeSeparators(workDir);
        inner.terminal = true;
        inner.shell = QStringLiteral("wt");
        if (!inner.displayName.isEmpty() && inner.displayName != QStringLiteral("wt"))
            inner.displayName = inner.displayName + QStringLiteral(" (wt)");
        return inner;
    }

    Q_UNUSED(input);
    return plan;
}

TerminalCommandPlan TerminalCommand::resolve(const QString &input, const QString &homeDir)
{
    TerminalCommandPlan none;
    const QString trimmed = expandEnv(input).trimmed();
    if (trimmed.isEmpty())
        return none;
    QString first, rest;
    if (!takeFirstToken(trimmed, &first, &rest))
        return none;
    const QString stem = stemOf(first);
    if (!isKnownShellStem(stem))
        return none;
    return resolveKnown(stem, first, rest, trimmed, homeDir);
}
