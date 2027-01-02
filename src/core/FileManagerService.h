#pragma once

#include "core/FileListModel.h"

#include <QHash>
#include <QImage>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <QVariantList>
#include <QVector>

#include <atomic>
#include <memory>

class IconStore;
class Settings;
class FileContextMenuClient;
class QTimer;

/// Backend for the Tender file window: navigation, async directory listing,
/// breadcrumb/sidebar data, sorting, selection, recycle-bin view, context-menu
/// item model, clipboard/IFileOperation actions and quick-access ordering.
/// Never extracts Shell/Windows icons: every entry carries a self-drawn
/// glyph kind from FileIconTheme.
class FileManagerService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(QString windowTitle READ windowTitle NOTIFY pathChanged)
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
    Q_PROPERTY(QString selectedFullName READ selectedFullName NOTIFY selectionChanged)
    Q_PROPERTY(QString viewPathText READ viewPathText NOTIFY pathChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(QString sortKey READ sortKey NOTIFY sortChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending NOTIFY sortChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY previewChanged)
    Q_PROPERTY(bool previewVisible READ previewVisible WRITE setPreviewVisible
               NOTIFY previewVisibleChanged)

public:
    enum class HistoryMode {
        NewEntry,
        Back,
        Forward,
        Refresh,
        Initial,
    };

    explicit FileManagerService(IconStore *icons = nullptr, Settings *settings = nullptr,
                                QObject *parent = nullptr);
    ~FileManagerService() override;

    /// Expand %ENV%, trim quotes, resolve relative paths, normalize separators.
    /// Returns an empty string when the input is empty or cannot be resolved.
    static QString normalizeInputPath(const QString &input);
    static bool isShellPath(const QString &path);
    static bool isRecyclePath(const QString &path);
    /// Windows 11 File Explorer "Home" page shell item (::{F874310E-...}).
    static bool isExplorerHomePath(const QString &path);

    /// Pure DROPFILES (CF_HDROP) blob helpers (unit-testable, no clipboard).
    static QByteArray encodeDropFiles(const QStringList &paths);
    static QStringList decodeDropFiles(const QByteArray &data);

    /// System clipboard read/write: CF_HDROP + "Preferred DropEffect".
    static bool writeClipboardPaths(const QStringList &paths, bool cut);
    static bool readClipboardPaths(QStringList *paths, bool *cut);
    static void clearClipboardPaths();

    /// Synchronous probe used by `--file-probe` (no GUI).
    static bool probeToFile(const QString &dir, const QString &file);

    /// Shared directory enumeration / icon override / sort helpers reused by
    /// the Tender file picker so both share a single rule set.
    static QVector<FileEntry> scanDirectoryEntries(const QString &path, bool showHidden,
                                                    QString *error = nullptr);
    static void applyCustomIconsToEntries(const Settings *settings,
                                          QVector<FileEntry> &entries);
    /// Show each file with the icon of its associated application (the
    /// "打开它的应用" icon), cached per extension/type in IconStore.
    static void applyShellFileIcons(IconStore *icons, QVector<FileEntry> &entries);
    static void sortEntriesBy(QVector<FileEntry> &entries, const QString &key, bool desc);
    /// Shell icon for one file/type (shared by the file window and desktop layer).
    static QImage shellFileTypeIcon(const QString &path, const QString &extension,
                                    bool useFileAttributes);

    /// §23.4 video first-frame thumbnails via IShellItemImageFactory (Shell
    /// thumbnail handler, no ffmpeg/Media Foundation code needed).
    static bool isVideoExtension(const QString &ext);
    static bool isImageExtension(const QString &ext);
    /// Preview metadata/text for the Explorer preview sidebar. Images expose
    /// dimensions/format/frames via QImageReader (no full decode), text files
    /// a bounded UTF-8 snippet, folders and other files their metadata.
    static QVariantMap buildFilePreview(const QString &path);
    static bool supportsDynWallpaper(const QString &ext);
    static QString videoThumbnailKey(const QString &path, qint64 modified, qint64 size);
    static QImage shellThumbnail(const QString &path, int size = 256);
    /// Create a .lnk shortcut to sourcePath inside destDir (duplicate-name safe).
    static QString createShellShortcut(const QString &sourcePath, const QString &destDir);

    /// §23.3 Ctrl+Z planning (pure, unit-testable). Each op is a map with
    /// kind/sources/destDir/newName/permanent.
    static QVariantList buildUndoPlan(const QVariantMap &entry);

    /// Bounded directory size scan (never blocks navigation; capped by time
    /// and entry count, reparse points skipped). `truncated` reports a budget
    /// cut. Drive roots are handled separately via GetDiskFreeSpaceExW.
    static bool isDriveRootPath(const QString &path);
    static qint64 boundedDirectorySize(const QString &path, qint64 budgetMs = 450,
                                       int maxEntries = 20000, bool *truncated = nullptr);

    /// "打开方式…" argument quoting + execution with a chosen executable.
    static QString openWithArguments(const QStringList &files);
    bool openWithExecutable(const QString &exePath, const QStringList &files);

    /// Path prefix helpers (case-insensitive, separator-aware).
    static bool pathIsUnder(const QString &path, const QString &prefix);
    static QString rewritePathPrefix(const QString &path, const QString &oldPrefix,
                                     const QString &newPrefix);
    /// Short-lived directory metadata probe (GetFileAttributesExW: no open
    /// handle is retained). creationTime is the directory identity used to
    /// tell a rename apart from a same-name delete+recreate.
    static bool directoryStamp(const QString &path, quint64 *creation, qint64 *lastWrite);

    /// WinRAR integration shared by FileWindow and Desktop context menus
    /// (WinRAR 7 packaged shell extension is not visible to classic
    /// IContextMenu enumeration, so Tender offers its own verbs).
    static QString winRarExecutable();
    static QString defaultArchiveName(const QStringList &sources, const QString &extension);
    static bool winRarCompress(const QStringList &sources, const QString &extension,
                               QString *error = nullptr);

    /// Internal: invoked on the main thread from a worker after a scan.
    void applyScanResult(int requestId, const QString &path, QVector<FileEntry> entries,
                         const QString &error, const QStringList &selectNames);
    void applySelectionSize(int requestId, qint64 bytes, bool truncated = false);
    /// Called by ShellController when a transfer task finishes.
    void finishTransfer(const QStringList &selectNames, bool clearCut, bool wasDelete);

    /// Path following: rewrite the current folder (and back/forward history)
    /// when a folder or ancestor was moved/renamed. Returns true when this
    /// service was affected. emitSignal=true is used by the self-resolved
    /// polling path so ShellController can sync stored locations.
    bool applyMovedPath(const QString &oldPrefix, const QString &newPrefix,
                        bool emitSignal = false);
    /// Relocate when the current folder (or an ancestor) was deleted or
    /// replaced by a different directory identity.
    bool applyRemovedPath(const QString &removedPrefix, const QString &fallback);
    QString defaultFallbackPath(const QString &avoidPrefix = QString()) const;

    QString path() const { return m_path; }
    QString windowTitle() const;
    void reloadLocations();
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
    QString selectedFullName() const;
    QString viewPathText() const;
    bool canUndo() const { return !m_undoStack.isEmpty(); }
    QString sortKey() const { return m_sortKey; }
    bool sortDescending() const { return m_sortDescending; }
    /// Current-folder name filter ("" = show all). Cleared on directory change.
    QString searchQuery() const;
    QVariantMap preview() const { return m_preview; }
    bool previewVisible() const { return m_previewVisible; }
    Q_INVOKABLE void setPreviewVisible(bool visible);

    Q_INVOKABLE bool navigate(const QString &input);
    Q_INVOKABLE bool navigateSelect(const QString &input, const QString &select);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void activateRow(int row);
    Q_INVOKABLE void openSelected();
    Q_INVOKABLE void selectRow(int row, bool ctrl, bool shift);
    Q_INVOKABLE void deselectRow(int row);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void setSelectedPaths(const QStringList &paths);
    Q_INVOKABLE void removeFrequent(const QString &path);
    Q_INVOKABLE bool undoLastAction();
    void recordUndoFromTask(const QString &kind, const QStringList &sources,
                            const QString &destDir, const QString &newName, bool permanent,
                            const QStringList &producedNames, const QStringList &producedPaths);
    Q_INVOKABLE void openInExplorer(const QString &target);
    Q_INVOKABLE void setSort(const QString &key);
    Q_INVOKABLE void setSortKey(const QString &key);
    Q_INVOKABLE void setSortDescending(bool descending);
    Q_INVOKABLE void setSearchQuery(const QString &query);
    Q_INVOKABLE void moveQuickAccess(int from, int to);

    Q_INVOKABLE QVariantList contextMenuItems(const QString &path, bool backdrop);
    Q_INVOKABLE void invokeContextMenu(const QString &action, const QString &path);
    Q_INVOKABLE int requestShellContextItems(const QString &path, bool backdrop);
    Q_INVOKABLE void invokeShellContext(const QString &itemId, const QString &path, bool backdrop);
    Q_INVOKABLE bool isPathSelected(const QString &path) const;
    Q_INVOKABLE bool isQuickAccessPinned(const QString &path) const;
    Q_INVOKABLE void toggleQuickAccessPin(const QString &path);
    Q_INVOKABLE QString customIconFor(const QString &path) const;
    Q_INVOKABLE void setCustomIcon(const QString &path, const QString &kind);
    Q_INVOKABLE void chooseCustomIcon(const QString &path);
    Q_INVOKABLE bool isAdminRun(const QString &path) const;
    Q_INVOKABLE void toggleAdminRun(const QString &path);
    Q_INVOKABLE bool runAsAdminOnce(const QString &path);
    Q_INVOKABLE void toggleHidden(const QString &path);
    Q_INVOKABLE void copyPath(const QString &path);
    Q_INVOKABLE QString firstSelectedPath() const;
    Q_INVOKABLE QString rowPath(int row) const;
    Q_INVOKABLE QStringList selectedPaths() const;

    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void cutSelection();
    Q_INVOKABLE void paste();
    Q_INVOKABLE void deleteSelection(bool permanent);
    Q_INVOKABLE void clearCut();
    Q_INVOKABLE bool confirmDelete() const;

    // F5: inline rename / new folder / recycle restore / drag-drop.
    Q_INVOKABLE bool isValidNewName(const QString &name) const;
    Q_INVOKABLE bool requestRename(const QString &path, const QString &newName);
    Q_INVOKABLE void restoreSelection();
    Q_INVOKABLE void dropPaths(const QVariantList &paths, const QString &targetPath,
                               const QString &action);
    Q_INVOKABLE QString localPathFromUrl(const QString &url) const;
    Q_INVOKABLE QString fileUrlForPath(const QString &path) const;
    Q_INVOKABLE void setWatching(bool enabled);

signals:
    void pathChanged();
    void loadingChanged();
    void errorChanged();
    void historyChanged();
    void selectionChanged();
    void statusChanged();
    void sortChanged();
    void searchQueryChanged();
    void previewChanged();
    void previewVisibleChanged();
    void locationsChanged();
    void pinRequested(const QString &path, const QString &target);
    void lockAppRequested(const QString &path);
    void revealRequested(int row);
    void transferRequested(const QString &kind, const QStringList &sources,
                           const QString &destDir, bool permanent,
                           const QStringList &selectNames, bool clearClipboardAfter);
    void renameRequested(const QString &path, const QString &newName);
    void newFolderRequested(const QString &dir, const QString &name);
    void restoreRequested(const QStringList &sources);
    void explorerLaunched(const QString &dir);
    void shellContextItemsReady(int requestId, const QVariantList &items);
    void undoChanged();
    void undoActionRequested(const QString &kind, const QStringList &sources,
                             const QString &destDir, const QString &newName, bool permanent);
    void pickerRequested(const QString &mode, const QString &filter, const QString &startDir,
                         const QString &requester, const QString &context);
    void directoryMoved(const QString &oldPrefix, const QString &newPrefix);

private:
    void loadDirectory(const QString &target, HistoryMode mode,
                       const QStringList &selectNames = {});
    void setError(const QString &error);
    void setLoading(bool loading);
    void updatePreview();
    void buildLocations();
    void rebuildQuickAccess();
    void rebuildFrequent();
    void rebuildSidebar();
    void recordVisit(const QString &path);
    void sortEntries(QVector<FileEntry> &entries) const;
    void createNewFolder();
    void updateWatch(const QString &path);
    void pollWatch();
    void buildWatchIdentity(const QString &path);
    bool tryResolveMovedPath(QString *newPath) const;
    void updateSelectionSize();
    void runAsAdmin(const QString &path);
    void openItem(const QString &path, const QString &name);
    void applyCustomIcons(QVector<FileEntry> &entries);
    void applyVideoThumbnails(QVector<FileEntry> &entries);
    void finishVideoThumbnail(const QString &key, const QImage &image, const QString &path,
                              qint64 modified, qint64 size);
    void applyTotalSizeResult(int requestId, qint64 bytes, bool truncated = false);
    void resolveShellMenuContext(const QString &path, bool backdrop, QString *folder,
                                 QStringList *paths) const;

    Settings *m_settings = nullptr;
    IconStore *m_icons = nullptr;
    FileContextMenuClient *m_contextMenu = nullptr;
    int m_shellMenuRequestId = 0;
    FileListModel m_model;
    QVariantList m_locations;
    QVariantList m_quickAccess;
    QVariantList m_frequent;
    QVariantList m_sidebar;
    QString m_path;
    QString m_error;
    QTimer *m_errorTimer = nullptr;
    bool m_loading = false;
    QStringList m_back;
    QStringList m_forward;
    QThreadPool m_pool;       // directory scans only: never starved by size/thumbnails
    QThreadPool m_sizePool;   // bounded size scans (cancellable)
    QThreadPool m_thumbPool;  // video thumbnails (cancellable by generation)
    std::atomic<int> m_requestId{0};
    QSet<QString> m_cutPaths;
    int m_lastSelectedRow = -1;
    QString m_sortKey = QStringLiteral("name");
    bool m_sortDescending = false;
    QVariantMap m_preview;
    bool m_previewVisible = false;
    bool m_countVisit = false;
    QTimer *m_watchTimer = nullptr; // debounce auto-refresh
    QTimer *m_pollTimer = nullptr;  // short-lived metadata polling (no open handle)
    bool m_watchEnabled = true;
    bool m_watchValid = false;
    quint64 m_watchCreation = 0;
    qint64 m_watchLastWrite = 0;
    QVector<QPair<QString, quint64>> m_ancestorIdentity; // root first: path, creationTime
    std::atomic<int> m_sizeRequestId{0};
    QString m_selectedSizeText;
    std::shared_ptr<std::atomic<bool>> m_sizeCancel;
    std::atomic<int> m_totalSizeRequestId{0};
    QString m_totalSizeText;
    std::shared_ptr<std::atomic<bool>> m_totalSizeCancel;
    std::atomic<int> m_thumbGeneration{0};
    QSet<QString> m_queuedVideoThumbs;
    QSet<QString> m_failedVideoThumbs;
    QVector<QVariantMap> m_undoStack;
};
