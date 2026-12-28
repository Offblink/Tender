#include "core/RecordingRecovery.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstring>

namespace {

QString nativePath(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

QString uniqueFinalPath(const QString &desired)
{
    if (!QFileInfo::exists(desired))
        return desired;
    const QFileInfo fi(desired);
    const QString dir = fi.absolutePath();
    const QString base = fi.completeBaseName();
    const QString suffix = fi.suffix();
    for (int i = 2; i < 1000; ++i) {
        const QString candidate = QDir(dir).filePath(
            QStringLiteral("%1_%2.%3").arg(base).arg(i).arg(suffix));
        if (!QFileInfo::exists(candidate))
            return candidate;
    }
    return desired;
}

quint32 readBe32(const char *p)
{
    return (static_cast<quint32>(static_cast<unsigned char>(p[0])) << 24)
        | (static_cast<quint32>(static_cast<unsigned char>(p[1])) << 16)
        | (static_cast<quint32>(static_cast<unsigned char>(p[2])) << 8)
        | static_cast<quint32>(static_cast<unsigned char>(p[3]));
}

quint64 readBe64(const char *p)
{
    return (static_cast<quint64>(readBe32(p)) << 32) | readBe32(p + 4);
}

} // namespace

namespace RecordingRecovery {

bool hasMoovInitSegment(const QString &path)
{
    HANDLE handle = CreateFileW(
        reinterpret_cast<LPCWSTR>(nativePath(path).utf16()),
        GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return false;
    char buf[65536];
    DWORD bytesRead = 0;
    const BOOL ok = ReadFile(handle, buf, sizeof(buf), &bytesRead, nullptr);
    CloseHandle(handle);
    if (!ok || bytesRead < 8)
        return false;

    quint64 offset = 0;
    const quint64 available = bytesRead;
    bool sawFtyp = false;
    while (offset + 8 <= available) {
        quint64 boxSize = readBe32(buf + offset);
        const char *type = buf + offset + 4;
        if (boxSize == 1) {
            // 64-bit extended size follows the type field.
            if (offset + 16 > available)
                break;
            boxSize = readBe64(buf + offset + 8);
            if (boxSize < 16)
                break;
        } else if (boxSize == 0) {
            // Box extends to end of file; moov cannot follow inside our buffer.
            break;
        } else if (boxSize < 8) {
            break;
        }
        if (std::memcmp(type, "ftyp", 4) == 0)
            sawFtyp = true;
        if (std::memcmp(type, "moov", 4) == 0)
            return sawFtyp;
        if (boxSize > available - offset)
            break; // next box lies beyond the sampled header window
        offset += boxSize;
    }
    return false;
}

Result recoverInDirectory(const QString &dir)
{
    Result result;
    if (dir.trimmed().isEmpty())
        return result;
    QDir directory(dir);
    if (!directory.exists())
        return result;

    const QFileInfoList entries = directory.entryInfoList(
        QStringList{QStringLiteral("*.part.mp4")}, QDir::Files, QDir::Name);
    for (const QFileInfo &fi : entries) {
        const QString partPath = fi.absoluteFilePath();
        // Open with write access and share-read only: a live recorder holds the
        // file for writing, so this fails while it is still being recorded.
        HANDLE probe = CreateFileW(
            reinterpret_cast<LPCWSTR>(nativePath(partPath).utf16()),
            GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (probe == INVALID_HANDLE_VALUE) {
            result.skipped.append(partPath);
            continue;
        }
        CloseHandle(probe);

        if (!hasMoovInitSegment(partPath)) {
            result.unrecoverable.append(partPath);
            continue;
        }

        // `<name>.mp4.part.mp4` -> `<name>.mp4`
        QString finalPath = partPath;
        finalPath.chop(QStringLiteral(".part.mp4").size());
        finalPath = uniqueFinalPath(finalPath);
        if (QFile::rename(partPath, finalPath))
            result.recovered.append(finalPath);
        else
            result.skipped.append(partPath);
    }
    return result;
}

} // namespace RecordingRecovery
