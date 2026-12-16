#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

class IconStore;

/// Minimal process snapshot provider for the built-in task manager page.
/// Enumerates processes with parent PIDs, samples CPU% once per second while
/// active, and ends a process together with its descendants.
class TaskManagerService : public QObject
{
    Q_OBJECT

public:
    explicit TaskManagerService(IconStore *icons, QObject *parent = nullptr);

    QVariantList tasks() const { return m_tasks; }
    int systemCpuPercent() const { return m_systemCpuPercent; }
    int memoryUsedMb() const { return m_memoryUsedMb; }
    int memoryTotalMb() const { return m_memoryTotalMb; }
    QString error() const { return m_error; }

    void setActive(bool active);
    void refresh();
    bool endTask(int pid);

signals:
    void tasksChanged();
    void errorChanged();

private:
    struct ProcSample {
        quint64 kernel = 0;
        quint64 user = 0;
    };

    void setError(const QString &message);
    QString iconKeyForExe(const QString &exe);

    IconStore *m_icons = nullptr;
    QVariantList m_tasks;
    QHash<quint32, ProcSample> m_prevProcTimes;
    quint64 m_prevSystemIdle = 0;
    quint64 m_prevSystemKernel = 0;
    quint64 m_prevSystemUser = 0;
    bool m_havePrevSystem = false;
    QHash<QString, QString> m_iconKeys;
    QTimer m_timer;
    bool m_active = false;
    int m_systemCpuPercent = 0;
    int m_memoryUsedMb = 0;
    int m_memoryTotalMb = 0;
    QString m_error;
};
