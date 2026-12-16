#include "core/NotificationSound.h"

#include <windows.h>
#include <mmsystem.h>

#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QString>

namespace {

QString regDefaultString(HKEY root, const wchar_t *subKey)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return {};
    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(key, nullptr, nullptr, &type, nullptr, &size);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0) {
        RegCloseKey(key);
        return {};
    }
    const DWORD chars = size / sizeof(wchar_t);
    std::wstring buffer(chars + 1, L'\0');
    rc = RegQueryValueExW(key, nullptr, nullptr, &type,
                          reinterpret_cast<LPBYTE>(buffer.data()), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS)
        return {};
    QString path = QString::fromWCharArray(buffer.c_str()).trimmed();
    if (path.isEmpty())
        return {};
    if (type == REG_EXPAND_SZ) {
        const std::wstring raw = path.toStdWString();
        wchar_t expanded[1024];
        const DWORD n = ExpandEnvironmentStringsW(raw.c_str(), expanded, 1024);
        if (n > 0 && n <= 1024)
            path = QString::fromWCharArray(expanded);
    }
    return path;
}

} // namespace

QString NotificationSound::systemNotificationSoundPath()
{
    QString path = regDefaultString(
        HKEY_CURRENT_USER,
        L"AppEvents\\Schemes\\Apps\\.Default\\Notification.Default\\.Current");
    if (path.isEmpty()) {
        path = regDefaultString(
            HKEY_CURRENT_USER,
            L"AppEvents\\Schemes\\Apps\\.Default\\Notification.Default\\.Default");
    }
    if (path.isEmpty()) {
        wchar_t windir[MAX_PATH] = {};
        const UINT n = GetWindowsDirectoryW(windir, MAX_PATH);
        if (n > 0 && n < MAX_PATH)
            path = QString::fromWCharArray(windir) + QStringLiteral("\\Media\\Windows Notify System Generic.wav");
    }
    return path;
}

bool NotificationSound::play()
{
    static QByteArray wavData;
    static QString cachedPath;
    static QElapsedTimer throttle;
    static bool started = false;

    // Coalesce bursts: a new notification within 900 ms reuses the current sound.
    if (started && throttle.elapsed() < 900)
        return true;

    const QString path = systemNotificationSoundPath();
    if (path != cachedPath || wavData.isEmpty()) {
        cachedPath = path;
        wavData.clear();
        if (!path.isEmpty()) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly))
                wavData = file.readAll();
        }
    }

    if (!wavData.isEmpty()) {
        const BOOL ok = PlaySoundW(reinterpret_cast<LPCWSTR>(wavData.constData()), nullptr,
                                   SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
        if (ok) {
            throttle.restart();
            started = true;
            return true;
        }
    }

    MessageBeep(MB_ICONASTERISK);
    throttle.restart();
    started = true;
    return false;
}
