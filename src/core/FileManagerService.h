#pragma once

#include "core/FileListModel.h"

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <QVariantList>

#include <atomic>

class IconStore;
class Settings;

/// Backend for the Tender file window: navigation, async directory listing,
/// breadcrumb/sidebar data, sorting, selection, recycle-bin view, context-menu
/// item model and the read-mostly M0/M1 actions.
class FileManagerService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(bool recycleView READ recycleView NOTIFY pathChanged)
    Q_PROPERTY(QVariantList breadcrumb READ breadcrumb NOTIFY pathChanged)
    Q_PROPERTY(QVariantList locations READ locations NOTIFY locationsChanged)
    Q_PROPERTY(QVariantList sidebarModel READ sidebarModel NOTIFY locationsChanged)
    Q_PROPERTY(QVariantList quickAccess READ quickAccess NOTIFY locationsChanged)
    Q_PROPERTY(QVariantList frequent READ frequent NOTIFY locationsChanged)
    Q_PROPERTY(QObject *model READ model CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool canBack READ canBack NOTIFY historyChanged)
    Q_PROPERTY(bool canForward READ canForward NOTIFY historyChanged)
    Q_PROPERTY(bool canUp READ canUp NOTIFY pathChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString sortKey READ sortKey NOTIFY sortChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending NOTIFY sortChanged)

public:
    enum class HistoryMode {
        NewEntry,
        Back,
        Forward,
        Refresh,
        Initial,
    };

    explicit FileManagerService(IconStore *icons, Settings *settings = nullptr,
                                QObject *parent = nullptr);
    ~FileManagerService() override;

    /// Expand %ENV%, trim quotes, resolve relative paths, normalize separators.
    /// Returns an empty string when the input is empty or cannot be resolved.
    static QString normalizeInputPath(const QString &input);
    static bool isShellPath(const QString &path);
    static bool isRecyclePath(const QString &path);

    /// Synchronous probe used by `--file-probe` (no GUI).
    static bool probeToFile(const QString &dir, const QString &file);

    /// Internal: invoked on the main thread from a worker after a scan.
    void applyScanResult(int requestId, const QString &path, QVector<FileEntry> entries,
                         QHash<QString, QImage> icons, const QString &error,
                         const QString &selectName);

    QString path() const { return m_path; }
    bool recycleView() const { return isRecyclePath(m_path); }
    QVariantList breadcrumb() const;
    QVariantList locations() const { return m_locations; }
    QVariantList sidebarModel() const { return m_sidebar; }
    QVariantList quickAccess() const { return m_quickAccess; }
    QVariantList frequent() const { return m_frequent; }
    QObject *model() { return &m_model; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    bool canBack() const { return !m_back.isEmpty(); }
    bool canForward() const { return !m_forward.isEmpty(); }
    bool canUp() const;
    int selectedCount() const { return m_model.selectedCount(); }
    QString statusText() const;
    QString sortKey() const { return m_sortKey; }
    bool sortDescending() const { return m_sortDescending; }

    Q_INVOKABLE bool navigate(const QString &input);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void activateRow(int row);
    Q_INVOKABLE void openSelected();
    Q_INVOKABLE void selectRow(int row, bool ctrl, bool shift);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void openInExplorer(const QString &target);
    Q_INVOKABLE void setSort(const QString &key);

    Q_INVOKABLE QVariantList contextMenuItems(const QString &path, bool backdrop);
    Q_INVOKABLE void invokeContextMenu(const QString &action, const QString &path);
    Q_INVOKABLE bool isQuickAccessPinned(const QString &path) const;
    Q_INVOKABLE void toggleQuickAccessPin(const QString &path);
    Q_INVOKABLE void copyPath(const QString &path);
    Q_INVOKABLE QString firstSelectedPath() const;
    Q_INVOKABLE QString rowPath(int row) const;

signals:
    void pathChanged();
    void loadingChanged();
    void errorChanged();
    void historyChanged();
    void selectionChanged();
    void statusChanged();
    void sortChanged();
    void locationsChanged();
    void unlockRequested(const QString &path, const QString &hint);
    void pinRequested(const QString &path, const QString &target);

private:
    void loadDirectory(const QString &target, HistoryMode mode, const QString &selectName = {});
    void setError(const QString &error);
    void setLoading(bool loading);
    void buildLocations();
    void rebuildQuickAccess();
    void rebuildFrequent();
    void rebuildSidebar();
    void recordVisit(const QString &path);
    void sortEntries(QVector<FileEntry> &entries) const;
    void createNewFolder();
    void openTerminalAt(const QString &path);
    void compressToZip(const QString &path);
    void runAsAdmin(const QString &path);
    void showProperties(const QString &path);

    IconStore *m_icons = nullptr;
    Settings *m_settings = nullptr;
    FileListModel m_model;
    QVariantList m_locations;
    QVariantList m_quickAccess;
    QVariantList m_frequent;
    QVariantList m_sidebar;
    QString m_path;
    QString m_error;
    bool m_loading = false;
    QStringList m_back;
    QStringList m_forward;
    QThreadPool m_pool;
    std::atomic<int> m_requestId{0};
    QSet<QString> m_knownIconKeys;
    int m_lastSelectedRow = -1;
    QString m_sortKey = QStringLiteral("name");
    bool m_sortDescending = false;
    bool m_countVisit = false;
};
