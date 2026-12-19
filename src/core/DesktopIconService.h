#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QPoint>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <atomic>
#include <memory>

class Settings;
class IconStore;
class FileContextMenuClient;
class QFileSystemWatcher;
class QTimer;

/// Backend for Tender's desktop icon layer (D1–D4): enumerates the user and
/// public desktop folders, assigns persistent grid slots (desktop-icons.json),
/// holds selection, and serves context-menu / rename / delete / drop actions.
/// Icons: .lnk/.exe/.url Shell icons, image/video thumbnails (async, via
/// iconKeys), folder/drive/document FileGlyph; names are white in the UI.
class DesktopIconService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QVariantMap positions READ positions NOTIFY layoutChanged)
    Q_PROPERTY(QVariantMap iconKeys READ iconKeys NOTIFY iconsChanged)
    Q_PROPERTY(QVariantMap dirSizes READ dirSizes NOTIFY dirSizesChanged)
    Q_PROPERTY(QStringList selectedPaths READ selectedPaths NOTIFY selectionChanged)
    Q_PROPERTY(QStringList cutPaths READ cutPaths NOTIFY cutChanged)
    Q_PROPERTY(bool autoArrange READ autoArrange NOTIFY settingsChanged)
    Q_PROPERTY(bool showRecycleBin READ showRecycleBin NOTIFY settingsChanged)
    Q_PROPERTY(int columns READ columns NOTIFY layoutChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pageChanged)
    Q_PROPERTY(int currentPage READ currentPage NOTIFY pageChanged)
    Q_PROPERTY(bool pagingEnabled READ pagingEnabled NOTIFY pagingChanged)
    Q_PROPERTY(int rowsPerPage READ rowsPerPage NOTIFY layoutChanged)
    Q_PROPERTY(int cellWidth READ cellWidth CONSTANT)
    Q_PROPERTY(int cellHeight READ cellHeight CONSTANT)
    Q_PROPERTY(int padding READ padding CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    static constexpr int kCellW = 96;
    static constexpr int kCellH = 108;
    static constexpr int kPadding = 24;
    static int computeRows(int height) { return qMax(1, (height - 2 * kPadding) / kCellH); }

    explicit DesktopIconService(Settings *settings, IconStore *icons = nullptr,
                                QObject *parent = nullptr,
                                const QStringList &desktopDirsOverride = QStringList());
    ~DesktopIconService() override;

    // Pure helpers (unit-testable).
    static int computeColumns(int width);
    static QVariantList computeLayout(const QStringList &keys,
                                      const QVariantMap &savedPositionsLower,
                                      int columns, bool autoArrange);
    static QVariantList computeLayout(const QStringList &keys,
                                      const QVariantMap &savedPositionsLower,
                                      int columns, bool autoArrange, bool paging,
                                      int currentPage, int rowsPerPage,
                                      int *pageCountOut,
                                      int *currentPageOut);
    static QVariantMap loadPositions(const QString &file);
    static QVariantMap loadPages(const QString &file);
    static QVariantMap loadPagingState(const QString &file);
    static bool savePositions(const QString &file, const QVariantMap &positionsByPath, int columns,
                              int pageCount, int currentPage,
                              const QVariantMap &pagesByPath, bool keepPages);
    static bool savePositions(const QString &file, const QVariantMap &positionsByPath, int columns);
    static QString desktopIconsJsonPath();
    static bool probeToFile(const QString &file);
    /// Resolve a directory shortcut (.lnk/.url) to its target directory.
    /// Returns an empty string when the target is missing or not a directory.
    static QString resolvedDirShortcutTarget(const QString &lnkPath);

    void start();
    void stop();
    void refresh();
    void relayout();
    void onTaskCompleted(const QString &kind, const QStringList &sources,
                         const QString &destDir, const QString &newName, bool ok,
                         const QStringList &producedPaths);

    QVariantList items() const { return m_itemsList; }
    QVariantMap positions() const { return m_positions; }
    QVariantMap iconKeys() const { return m_iconKeys; }
    QVariantMap dirSizes() const { return m_dirSizes; }
    QStringList selectedPaths() const;
    QStringList cutPaths() const;
    bool autoArrange() const;
    bool showRecycleBin() const;
    int columns() const { return m_columns; }
    int pageCount() const { return m_pageCount; }
    int currentPage() const { return m_currentPage; }
    bool pagingEnabled() const;
    int rowsPerPage() const { return m_rowsPerPage; }
    int cellWidth() const { return kCellW; }
    int cellHeight() const { return kCellH; }
    int padding() const { return kPadding; }
    QString error() const { return m_error; }

    Q_INVOKABLE void setWatching(bool enabled);
    Q_INVOKABLE void activate(const QString &path);
    Q_INVOKABLE void selectPath(const QString &path, bool ctrl, bool shift);
    Q_INVOKABLE void deselectPath(const QString &path);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void setSelectedPaths(const QStringList &paths);
    Q_INVOKABLE bool isSelected(const QString &path) const;
    Q_INVOKABLE QString firstSelectedPath() const;
    Q_INVOKABLE bool isValidNewName(const QString &name) const;
    Q_INVOKABLE bool requestRename(const QString &path, const QString &newName);
    Q_INVOKABLE void deleteSelection(bool permanent);
    Q_INVOKABLE bool confirmDelete() const;
    Q_INVOKABLE void dropPaths(const QVariantList &paths, const QString &targetPath,
                               const QString &action);
    Q_INVOKABLE void commitLayout(const QVariantList &entries);
    Q_INVOKABLE void setCurrentPage(int page);
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE void prevPage();
    Q_INVOKABLE bool ensureAdjacentPage(int direction);
    Q_INVOKABLE bool isTempPage() const { return m_tempPage; }
    Q_INVOKABLE void cancelTemporaryPage(bool returnToSource);
    Q_INVOKABLE void requestDirSize(const QString &path);
    Q_INVOKABLE void setAutoArrange(bool value);
    Q_INVOKABLE void copyPath(const QString &path);
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void cutSelection();
    Q_INVOKABLE void paste();
    Q_INVOKABLE void openInExplorer(const QString &path);
    Q_INVOKABLE void runAsAdminOnce(const QString &path);
    Q_INVOKABLE bool isAdminRun(const QString &path) const;
    Q_INVOKABLE void toggleAdminRun(const QString &path);
    Q_INVOKABLE void toggleHidden(const QString &path);
    Q_INVOKABLE QString localPathFromUrl(const QString &url) const;
    Q_INVOKABLE QVariantList contextMenuItems(const QString &path, bool backdrop);
    Q_INVOKABLE void invokeContextMenu(const QString &action, const QString &path);
    Q_INVOKABLE int requestShellContextItems(const QString &path, bool backdrop);
    Q_INVOKABLE void invokeShellContext(const QString &itemId, const QString &path, bool backdrop);

signals:
    void itemsChanged();
    void layoutChanged();
    void pageChanged();
    void pagingChanged();
    void iconsChanged();
    void dirSizesChanged();
    void dirSizeReady(const QString &path, qint64 bytes, bool truncated);
    void selectionChanged();
    void cutChanged();
    void settingsChanged();
    void errorChanged();
    void openFolderRequested(const QString &path);
    void revealRequested(const QString &path, const QString &select);
    void unlockRequested(const QString &path, const QString &hint);
    void pinRequested(const QString &path, const QString &target);
    void lockAppRequested(const QString &path);
    void pickerRequested(const QString &mode, const QString &filter, const QString &startDir,
                         const QString &requester, const QString &context);
    void transferRequested(const QString &kind, const QStringList &sources,
                           const QString &destDir, bool permanent, bool clearClipboardAfter);
    void renameRequested(const QString &path, const QString &newName);
    void newFolderRequested(const QString &dir);
    void hideLayerRequested();
    void startRenameRequested(const QString &path);
    void shellContextItemsReady(int requestId, const QVariantList &items);

private:
    struct Item {
        QString key;
        QString name;
        QString fileName;
        QString dirPath;
        QString iconKind;
        QString extension;
        bool isDir = false;
        bool isDirShortcut = false;
        QString shortcutTargetDir;
        bool isLnk = false;
        bool isRecycle = false;
        bool isPublic = false;
        int col = 0;
        int row = 0;
        int page = 0;
        qint64 size = 0;
        qint64 modified = 0;
    };

    void setError(const QString &error);
    int currentColumns() const;
    const Item *findItem(const QString &path) const;
    int indexOfKey(const QString &path) const;
    void saveCurrentLayout();
    void migrateSavedPosition(const QString &oldKey, const QString &newKey);
    void updateWatch();
    void resolveShellMenuContext(const QString &path, bool backdrop, QString *folder,
                                 QStringList *paths) const;
    static QString iconKeyForItem(const Item &it);
    void scheduleIcons();
    void finishIconJob(const QString &path, const QString &requestedKey, const QString &finalKey,
                       const QImage &image);

    Settings *m_settings = nullptr;
    QStringList m_desktopDirsOverride;
    IconStore *m_icons = nullptr;
    FileContextMenuClient *m_contextMenu = nullptr;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_watchTimer = nullptr;
    QTimer *m_errorTimer = nullptr;
    QVector<Item> m_items;
    QVariantList m_itemsList;
    QVariantMap m_positions;
    QVariantMap m_savedPositions;
    QVariantMap m_iconKeys;
    QSet<QString> m_pendingIconKeys;
    QSet<QString> m_failedIconKeys;
    QThreadPool m_iconPool;
    QThreadPool m_dirSizePool;
    QVariantMap m_dirSizes;
    QHash<QString, qint64> m_dirSizeTimes;
    std::shared_ptr<std::atomic<bool>> m_dirSizeCancel;
    QString m_dirSizePath;
    bool m_dirSizePending = false;
    QSet<QString> m_selected;
    QSet<QString> m_cutPaths;
    QSet<QString> m_pendingKnownKeys;
    QStringList m_watchedDirs;
    QString m_desktopDir;
    QString m_publicDir;
    QString m_signature;
    QString m_error;
    int m_columns = 1;
    int m_rowsPerPage = 1;
    int m_pageCount = 1;
    int m_currentPage = 0;
    bool m_tempPage = false;
    bool m_tempPrepend = false;
    int m_tempSourcePage = 0;
    QVariantMap m_storedPages;
    int m_lastSelectedIndex = -1;
    int m_shellMenuRequestId = 0;
    bool m_active = false;
    bool m_watchEnabled = true;
    bool m_pendingNewFolder = false;
    bool m_persistLayout = true;
};
