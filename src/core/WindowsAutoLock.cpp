#include "core/WindowsAutoLock.h"

#include <windows.h>
#include <powrprof.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QUuid>

namespace {

// CONSOLELOCK: SUB_NONE {fea3413e-7e05-4911-9a71-700331f1c294}
//              0e796bdb-100d-47d6-a2d5-f7d2daa51f51
const GUID kSubNone = {0xfea3413e, 0x7e05, 0x4911,
                       {0x9a, 0x71, 0x70, 0x03, 0x31, 0xf1, 0xc2, 0x94}};
const GUID kConsoleLock = {0x0e796bdb, 0x100d, 0x47d6,
                           {0xa2, 0xd5, 0xf7, 0xd2, 0xda, 0xa5, 0x1f, 0x51}};

} // namespace

namespace WindowsAutoLock {

bool parsePair(const QString &raw, int *ac, int *dc)
{
    if (!ac || !dc)
        return false;
    const QStringList parts = raw.trimmed().split(QLatin1Char(','));
    if (parts.isEmpty() || parts.size() > 2)
        return false;
    bool okA = false;
    const int a = parts.at(0).trimmed().toInt(&okA);
    if (!okA || a < 0 || a > 1)
        return false;
    int d = a;
    if (parts.size() == 2) {
        bool okD = false;
        d = parts.at(1).trimmed().toInt(&okD);
        if (!okD || d < 0 || d > 1)
            return false;
    }
    *ac = a;
    *dc = d;
    return true;
}

State read()
{
    State st;
    GUID *scheme = nullptr;
    DWORD err = PowerGetActiveScheme(nullptr, &scheme);
    if (err != ERROR_SUCCESS || !scheme) {
        st.error = err;
        if (scheme)
            LocalFree(scheme);
        return st;
    }
    DWORD acValue = 0;
    DWORD dcValue = 0;
    err = PowerReadACValueIndex(nullptr, scheme, &kSubNone, &kConsoleLock, &acValue);
    if (err == ERROR_SUCCESS)
        err = PowerReadDCValueIndex(nullptr, scheme, &kSubNone, &kConsoleLock, &dcValue);
    LocalFree(scheme);
    if (err != ERROR_SUCCESS) {
        st.error = err;
        return st;
    }
    st.ok = true;
    st.ac = int(acValue);
    st.dc = int(dcValue);
    return st;
}

quint32 writeDirectPair(int ac, int dc)
{
    GUID *scheme = nullptr;
    DWORD err = PowerGetActiveScheme(nullptr, &scheme);
    if (err != ERROR_SUCCESS || !scheme) {
        if (scheme)
            LocalFree(scheme);
        return err != 0 ? quint32(err) : quint32(ERROR_GEN_FAILURE);
    }
    err = PowerWriteACValueIndex(nullptr, scheme, &kSubNone, &kConsoleLock, DWORD(ac));
    if (err == ERROR_SUCCESS)
        err = PowerWriteDCValueIndex(nullptr, scheme, &kSubNone, &kConsoleLock, DWORD(dc));
    if (err == ERROR_SUCCESS)
        err = PowerSetActiveScheme(nullptr, scheme);
    LocalFree(scheme);
    return quint32(err);
}

Result applyElevated(int ac, int dc, QString *error)
{
    const QString log = QDir(QDir::tempPath()).filePath(
        QStringLiteral("tender-autolock-%1.json")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString params = QStringLiteral("--windows-autolock %1,%2 --windows-autolock-log \"%3\"")
                               .arg(ac)
                               .arg(dc)
                               .arg(log);
    const std::wstring exeW = exe.toStdWString();
    const std::wstring paramsW = params.toStdWString();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    sei.lpVerb = L"runas";
    sei.lpFile = exeW.c_str();
    sei.lpParameters = paramsW.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) {
        const DWORD last = GetLastError();
        if (last == ERROR_CANCELLED)
            return Result::Cancelled;
        if (error)
            *error = QStringLiteral("无法启动管理员进程（错误 %1）").arg(last);
        return Result::Failed;
    }
    const DWORD wait = WaitForSingleObject(sei.hProcess, 20000);
    DWORD exitCode = 1;
    GetExitCodeProcess(sei.hProcess, &exitCode);
    CloseHandle(sei.hProcess);
    if (wait == WAIT_TIMEOUT) {
        if (error)
            *error = QStringLiteral("等待管理员进程超时");
        QFile::remove(log);
        return Result::Failed;
    }
    bool ok = false;
    QString logError;
    QFile f(log);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        ok = obj.value(QStringLiteral("ok")).toBool();
        logError = obj.value(QStringLiteral("error")).toString();
        f.close();
    }
    QFile::remove(log);
    if (exitCode == 0 && ok)
        return Result::Ok;
    if (error) {
        *error = !logError.isEmpty()
            ? logError
            : QStringLiteral("管理员进程未能修改 Windows 电源设置（退出码 %1）").arg(int(exitCode));
    }
    return Result::Failed;
}

int runCli(int ac, int dc, const QString &logPath)
{
    const quint32 err = writeDirectPair(ac, dc);
    const State st = read();
    const bool ok = err == 0 && st.ok && st.ac == ac && st.dc == dc;
    if (!logPath.isEmpty()) {
        QJsonObject obj;
        obj.insert(QStringLiteral("ok"), ok);
        obj.insert(QStringLiteral("valueAc"), ac);
        obj.insert(QStringLiteral("valueDc"), dc);
        obj.insert(QStringLiteral("ac"), st.ac);
        obj.insert(QStringLiteral("dc"), st.dc);
        obj.insert(QStringLiteral("win32Error"), qint64(err));
        obj.insert(QStringLiteral("error"),
                   ok ? QString()
                      : (err != 0 ? QStringLiteral("写入电源设置失败（错误 %1）").arg(err)
                                  : QStringLiteral("写入后读数不一致")));
        QFile f(logPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    }
    return ok ? 0 : 1;
}

} // namespace WindowsAutoLock
