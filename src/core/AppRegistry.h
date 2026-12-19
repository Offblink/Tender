#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QVariantList>

class QThread;
class IconStore;

/// Enumerates Start Menu shortcuts and UWP apps; launches them.
/// Scanning touches the shell (slow), so startup uses reloadAsync().
class AppRegistry : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)

public:
    explicit AppRegistry(IconStore *icons, QObject *parent = nullptr);
    ~AppRegistry() override;

    QVariantList apps() const { return m_apps; }
    Q_INVOKABLE void reload();
    void reloadAsync();
    Q_INVOKABLE QVariantList search(const QString &query) const;
    Q_INVOKABLE bool launch(const QString &appId);
    bool canOpenLocation(const QString &appId) const;
    Q_INVOKABLE bool openLocation(const QString &appId);
    Q_INVOKABLE QVariantMap lockTarget(const QString &appId) const;
    Q_INVOKABLE QString appIdForPath(const QString &path) const;

signals:
    void appsChanged();
    void launchFailed(const QString &message);

private:
    struct Entry {
        QString appId;
        QString name;
        QString group;
        QString iconKey;
        QString kind;         // "lnk" | "uwp"
        QString launchTarget; // .lnk path or AUMID
        QString exeTarget;    // resolved .exe target of a .lnk (for app lock)
        QString aumid;
    };

    struct ScanResult {
        QVariantList apps;
        QHash<QString, Entry> byId;
        QList<QPair<QString, QImage>> icons;
    };

    static ScanResult scan();
    void applyScan(ScanResult result);
    bool launchUwp(const QString &aumid, quint32 *pidOut = nullptr);

    IconStore *m_icons = nullptr;
    QVariantList m_apps;
    QHash<QString, Entry> m_byId;
    QThread *m_worker = nullptr;
};
