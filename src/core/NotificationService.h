#pragma once

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QWaitCondition>

#include <atomic>
#include <thread>

class Settings;
class IconStore;

/// 系统通知接管：WinRT UserNotificationListener 轮询 + ToastEnabled 抑制原生横幅。
class NotificationService : public QObject
{
    Q_OBJECT
public:
    explicit NotificationService(Settings *settings, IconStore *icons, QObject *parent = nullptr);
    ~NotificationService() override;

    bool active() const { return m_active; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QVariantList notifications() const { return m_notifications; }
    QVariantList history() const { return m_history; }

    void removeHistoryEntry(const QString &key);
    void clearHistory();

    void setEnabled(bool enabled);
    void shutdown();
    void dismiss(uint id, bool activate);
    void hide(uint id);
    void injectTestNotification();
    void injectBatteryNotification(int percent, int threshold);

    static void suppressNativeBanners(Settings *settings);
    static void restoreNativeBanners(Settings *settings);
    static bool openAppByAumid(const QString &aumid);
    static bool probeToFile(const QString &file);

signals:
    void stateChanged();
    void notificationsChanged();
    void historyChanged();

private:
    void loadHistory();
    void saveHistory();
    void prependHistoryEntry(const QVariantMap &raw);
    void startWorker();
    void stopWorker();
    void workerMain();
    void handlePoll(const QVariantList &items);
    void onWorkerAccessible();
    void onWorkerError(const QString &message);
    void pruneAndEmit();

    Settings *m_settings = nullptr;
    IconStore *m_icons = nullptr;

    std::thread m_thread;
    std::atomic_bool m_stop{false};
    QMutex m_queueMutex;
    QWaitCondition m_queueWake;
    QList<uint> m_pendingRemovals;

    bool m_active = false;
    bool m_busy = false;
    bool m_shutdown = false;
    QString m_error;

    bool m_baselined = false;
    QVariantList m_notifications;
    QVariantList m_history;
    QSet<uint> m_seenIds;
    QHash<uint, QString> m_appIds;
    QSet<QString> m_registeredIcons;
    QTimer m_bannerTimer;
};
