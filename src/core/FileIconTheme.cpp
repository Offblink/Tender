#include "core/FileIconTheme.h"

#include <QSet>

namespace {

bool inSet(const QSet<QString> &set, const QString &value)
{
    return !value.isEmpty() && set.contains(value);
}

} // namespace

QString FileIconTheme::kindFor(const QString &name, bool isDir, const QString &ext, bool isLnk)
{
    Q_UNUSED(name);
    if (isDir)
        return QStringLiteral("folder");
    QString e = ext.trimmed().toLower();
    if (e.startsWith(QLatin1Char('.')))
        e.remove(0, 1);
    if (isLnk || e == QStringLiteral("lnk"))
        return QStringLiteral("lnk");
    return kindForExtension(e);
}

QString FileIconTheme::kindForExtension(const QString &ext)
{
    static const QSet<QString> docs = {
        QStringLiteral("doc"), QStringLiteral("docx"), QStringLiteral("rtf"), QStringLiteral("odt"),
        QStringLiteral("wps"), QStringLiteral("epub")
    };
    static const QSet<QString> texts = {
        QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("markdown"), QStringLiteral("log"),
        QStringLiteral("ini"), QStringLiteral("cfg"), QStringLiteral("conf"), QStringLiteral("csv"),
        QStringLiteral("tsv"), QStringLiteral("json"), QStringLiteral("yaml"), QStringLiteral("yml"),
        QStringLiteral("toml"), QStringLiteral("xml"), QStringLiteral("nfo"), QStringLiteral("srt")
    };
    static const QSet<QString> images = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("gif"),
        QStringLiteral("bmp"), QStringLiteral("webp"), QStringLiteral("svg"), QStringLiteral("ico"),
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("heic"), QStringLiteral("psd"),
        QStringLiteral("raw"), QStringLiteral("avif")
    };
    static const QSet<QString> videos = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("mov"),
        QStringLiteral("wmv"), QStringLiteral("flv"), QStringLiteral("webm"), QStringLiteral("m4v"),
        QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("ts"), QStringLiteral("3gp"),
        QStringLiteral("rmvb")
    };
    static const QSet<QString> audios = {
        QStringLiteral("mp3"), QStringLiteral("wav"), QStringLiteral("flac"), QStringLiteral("aac"),
        QStringLiteral("ogg"), QStringLiteral("m4a"), QStringLiteral("wma"), QStringLiteral("opus"),
        QStringLiteral("aiff"), QStringLiteral("mid"), QStringLiteral("midi")
    };
    static const QSet<QString> archives = {
        QStringLiteral("zip"), QStringLiteral("rar"), QStringLiteral("7z"), QStringLiteral("tar"),
        QStringLiteral("gz"), QStringLiteral("bz2"), QStringLiteral("xz"), QStringLiteral("iso"),
        QStringLiteral("cab"), QStringLiteral("zst"), QStringLiteral("lz4"), QStringLiteral("tgz")
    };
    static const QSet<QString> codes = {
        QStringLiteral("c"), QStringLiteral("cc"), QStringLiteral("cpp"), QStringLiteral("cxx"),
        QStringLiteral("h"), QStringLiteral("hh"), QStringLiteral("hpp"), QStringLiteral("cs"),
        QStringLiteral("java"), QStringLiteral("kt"), QStringLiteral("py"), QStringLiteral("js"),
        QStringLiteral("jsx"), QStringLiteral("ts"), QStringLiteral("tsx"), QStringLiteral("go"),
        QStringLiteral("rs"), QStringLiteral("rb"), QStringLiteral("php"), QStringLiteral("swift"),
        QStringLiteral("html"), QStringLiteral("htm"), QStringLiteral("css"), QStringLiteral("scss"),
        QStringLiteral("less"), QStringLiteral("sql"), QStringLiteral("sh"), QStringLiteral("bash"),
        QStringLiteral("bat"), QStringLiteral("cmd"), QStringLiteral("ps1"), QStringLiteral("vbs"),
        QStringLiteral("lua"), QStringLiteral("r"), QStringLiteral("vue"), QStringLiteral("qml"),
        QStringLiteral("cmake"), QStringLiteral("gradle")
    };
    static const QSet<QString> executables = {
        QStringLiteral("exe"), QStringLiteral("com"), QStringLiteral("msi"), QStringLiteral("msix"),
        QStringLiteral("appx"), QStringLiteral("scr")
    };

    if (inSet(docs, ext))
        return QStringLiteral("doc");
    if (inSet(texts, ext))
        return QStringLiteral("text");
    if (inSet(images, ext))
        return QStringLiteral("image");
    if (inSet(videos, ext))
        return QStringLiteral("video");
    if (inSet(audios, ext))
        return QStringLiteral("audio");
    if (inSet(archives, ext))
        return QStringLiteral("archive");
    if (inSet(codes, ext))
        return QStringLiteral("code");
    if (ext == QStringLiteral("pdf"))
        return QStringLiteral("pdf");
    if (inSet(executables, ext))
        return QStringLiteral("exe");
    if (ext == QStringLiteral("lnk"))
        return QStringLiteral("lnk");
    return QStringLiteral("file");
}
