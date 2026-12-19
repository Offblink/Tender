#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

class QProcess;

/// Parent-side client for the isolated M2 Shell context-menu helper
/// (`Tender.exe --context-menu-host`).
///
/// Enumerate is synchronous with a short timeout (right-click latency budget);
/// invoke/popup are asynchronous and emit finished() so the caller can refresh
/// without blocking the UI thread. Helper crashes/timeouts never propagate:
/// they yield ok=false + needFallback=true so the menu can offer the native
/// "更多选项（系统菜单）" fallback.
class FileContextMenuClient : public QObject
{
    Q_OBJECT

public:
    explicit FileContextMenuClient(QObject *parent = nullptr);
    ~FileContextMenuClient() override;

    static QJsonObject buildRequest(const QString &mode, const QString &folder,
                                    const QStringList &paths, bool background,
                                    const QString &itemId = QString(),
                                    int x = -1, int y = -1);

    static QVariantList parseHostLines(const QByteArray &output, bool *ok,
                                       bool *needFallback, QString *error);

    /// Drop Shell verbs that Tender's own menu already provides (打开 / 打开方式 /
    /// 重命名 on items; 新建 / 刷新 / 在终端中打开 on the backdrop), keeping
    /// third-party verbs such as "使用 XX 打开" or "Open with XX".
    static bool isDuplicateShellItem(const QVariantMap &item, bool background);
    static QVariantList filterDuplicateShellItems(const QVariantList &items, bool background);

    QVariantList enumerateItems(const QString &folder, const QStringList &paths, bool background,
                                bool *ok = nullptr, bool *needFallback = nullptr,
                                QString *error = nullptr, int timeoutMs = 1500,
                                const QString &hostProgram = QString());

    void enumerateAsync(int requestId, const QString &folder, const QStringList &paths,
                        bool background, int timeoutMs = 3000);
    void invokeCommand(const QString &folder, const QStringList &paths, bool background,
                       const QString &itemId);
    void popupNative(const QString &folder, const QStringList &paths, bool background,
                     int x = -1, int y = -1);

    static QString defaultHostProgram();

signals:
    void enumerated(int requestId, const QVariantList &items, bool ok, bool needFallback,
                    const QString &error);
    void finished();

private:
    void runAsync(const QJsonObject &request, int timeoutMs);
    QProcess *m_process = nullptr;
    QProcess *m_enumProcess = nullptr;
};
