#pragma once

#include <QString>

/// Pure mapping from a file entry to a Tender self-drawn glyph kind.
/// Never touches the Shell or any Windows icon APIs.
class FileIconTheme
{
public:
    /// Glyph kind for one entry: folder / recycle / drive / tender /
    /// file / doc / text / image / video / audio / archive / code / pdf / exe / lnk.
    static QString kindFor(const QString &name, bool isDir, const QString &ext = QString(),
                           bool isLnk = false);
    static QString kindForExtension(const QString &ext);
};
