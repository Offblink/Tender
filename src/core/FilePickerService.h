#pragma once

#include "core/FileListModel.h"

#include <QObject>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class Settings;
class IconStore;
class QTimer;

/// Tender's own file/folder picker backend (replaces every QFileDialog).
/// Shares directory enumeration, icon overrides, sorting and path rules with
/// FileManagerService so both windows behave identically. Results are
/// delivered asynchronously through picked()/cancelled(); never blocks the UI.
class FilePickerService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(QString view READ view NOTIFY viewChanged)
    Q_PROPERTY(bool historyFirst READ historyFirst NOTIFY viewChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
    Q_PROPERTY(QString filter READ filter NOTIFY filterChanged)
    Q_PROPERTY(QVariantList filterPresets READ filterPresets NOTIFY modeChanged)
    Q_PROPERTY(QString filterHint READ filterHint NOTIFY modeChanged)
    Q_PROPERTY(QString title READ title NOTIFY modeChanged)
    Q_PROPERTY(bool multi READ multi NOTIFY modeChanged)
    Q_PROPERTY(QString primaryText READ primaryText NOTIFY selectionChanged)
    Q_PROPERTY(QString fileName READ fileName WRITE setFileName NOTIFY fileNameChanged)
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(bool recycleView READ recycleView NOTIFY pathChanged)
    Q_PROPERTY(QVariantList breadcrumb READ breadcrumb NOTIFY pathChanged)
    Q_PROPERTY(QVariantList quickAccess READ quickAccess NOTIFY locationsChanged)
    Q_PROPERTY(QVariantList frequent READ frequent NOTIFY locationsChanged)
    Q_PROPERTY(QVariantList locations READ locations NOTIFY locationsChanged)
    Q_PROPERTY(QObject *model READ model CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool canBack READ canBack NOTIFY historyChanged)
    Q_PROPERTY(bool canForward READ canForward NOTIFY historyChanged)
    Q_PROPERTY(bool canUp READ canUp NOTIFY pathChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedPath READ selectedPath NOTIFY selectionChanged)
    Q_PROPERTY(bool confirmEnabled READ confirmEnabled NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY previewChanged)
    Q_PROPERTY(bool previewVisible READ previewVisible WRITE setPreviewVisible
               NOTIFY previewVisibleChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString selectedSizeText READ selectedSizeText NOTIFY statusChanged)
    Q_PROPERTY(QString sortKey READ sortKey NOTIFY sortChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending NOTIFY sortChanged)

public:
    explicit FilePickerService(Settings *settings = nullptr, QObject *parent = nullptr,
                               IconStore *icons = nullptr);
    ~FilePickerService() override;

    static QStringList validModes();
    static QString titleForMode(const QString &mode);
    static QString primaryTextForMode(const QString &mode);
    static QStringList extensionsForMode(const QString &mode);
    static QStringList parseFilter(const QString &filter);
    static bool matchesExtensions(const QString &name, bool isDir, const QStringList &extensions);
    static bool matchesExtension(const QString &extension, bool isDir,
                                 const QStringList &extensions);
    static bool isAllowedByMode(const QString &mode, const QString &filter,
                                const QString &name, bool isDir);
    static bool canSelect(const QString &mode, const QString &filter,
                          const QString &name, bool isDir);
    /// Returns an empty string when `name` is a valid save-file name, otherwise
    /// a short user-facing reason (illegal chars, reserved device name, or an
    /// extension other than png/jpg/jpeg). A missing extension is allowed and
    /// completed with ".png" by saveFilePath().
    static QString validateSaveFileName(const QString &name);
    /// Same format checks, but restricts the extension to `allowedExtensions`;
    /// an empty list allows any extension.
    static QString validateSaveFileName(const QString &name,
                                        const QStringList &allowedExtensions);
    static QString completeSaveFileName(const QString &name);
    static QString completeSaveFileName(const QString &name,
                                        const QStringList &allowedExtensions,
                                        const QString &defaultExtension);
    static QVariantMap buildPreview(const QString &mode, const QString &path);
    static bool probeToFile(const QString &mode, const QString &filter, const QString &dir,
                            const QString &outFile);

    bool active() const { return m_active; }
    QString view() const { return m_view; }
    bool historyFirst() const { return m_historyFirst; }
    QVariantList history() const { return m_history; }
    void setHistoryFirst(bool enabled);
    QString mode() const { return m_mode; }
    QString filter() const { return m_filter; }
    QVariantList filterPresets() const;
    QString filterHint() const;
    QString title() const
    {
        if (m_historyFirst)
            return QStringLiteral("打开方式");
        return m_titleOverride.isEmpty() ? titleForMode(m_mode) : m_titleOverride;
    }
    bool multi() const { return m_multi; }
    QString primaryText() const
    {
        if (m_multi) {
            const int n = selectedPathsOrdered().size();
            if (n > 1)
                return QStringLiteral("打开 %1 项").arg(n);
        }
        return primaryTextForMode(m_mode);
    }
    QString fileName() const { return m_fileName; }
    Q_INVOKABLE void setFileName(const QString &name);
    QString saveFilePath() const;
    QString path() const { return m_path; }
    bool recycleView() const;
    QVariantList breadcrumb() const;
    QVariantList quickAccess() const { return m_quickAccess; }
    QVariantList frequent() const { return m_frequent; }
    QVariantList locations() const { return m_locations; }
    QObject *model() { return &m_model; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    bool canBack() const { return !m_back.isEmpty(); }
    bool canForward() const { return !m_forward.isEmpty(); }
    bool canUp() const;
    int selectedCount() const { return m_model.selectedCount(); }
    QString selectedPath() const;
    QStringList selectedPathsOrdered() const;
    bool confirmEnabled() const;
    QVariantMap preview() const { return m_preview; }
    bool previewVisible() const { return m_previewVisible; }
    Q_INVOKABLE void setPreviewVisible(bool visible);
    QString statusText() const;
    QString selectedSizeText() const { return m_selectedSizeText; }
    QString sortKey() const { return m_sortKey; }
    bool sortDescending() const { return m_sortDescending; }

    Q_INVOKABLE void open(const QString &mode, const QString &filter = QString(),
                          const QString &startDir = QString(),
                          const QString &suggestedName = QString(),
                          const QString &title = QString(),
                          const QString &defaultExtension = QString(),
                          bool multi = false);
    Q_INVOKABLE void setFilter(const QString &filter);
    Q_INVOKABLE void showBrowser();
    Q_INVOKABLE void showHistory();
    Q_INVOKABLE void activateHistory(int index);
    Q_INVOKABLE void removeHistory(int index);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void accept();
    Q_INVOKABLE bool navigate(const QString &input);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void selectRow(int row, bool ctrl = false, bool shift = false);
    Q_INVOKABLE void activateRow(int row);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void setSortKey(const QString &key);
    Q_INVOKABLE void setSortDescending(bool descending);
    Q_INVOKABLE QString rowPath(int row) const;
    Q_INVOKABLE QString rowName(int row) const;
    Q_INVOKABLE bool rowSelectable(int row) const;
    Q_INVOKABLE void setSort(const QString &key);

    // Explorer-like operations shared with the file window.
    Q_INVOKABLE void setWatching(bool enabled);
    Q_INVOKABLE bool isValidNewName(const QString &name) const;
    Q_INVOKABLE bool requestRename(const QString &path, const QString &newName);
    Q_INVOKABLE void createNewFolder();
    Q_INVOKABLE QStringList selectedPaths() const;
    Q_INVOKABLE int selectedRow() const;
    Q_INVOKABLE void setSelectedPaths(const QStringList &paths);
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void cutSelection();
    Q_INVOKABLE void clearCut();
    Q_INVOKABLE void paste();
    Q_INVOKABLE void deleteSelection(bool permanent);
    Q_INVOKABLE bool confirmDelete() const;
    Q_INVOKABLE void dropPaths(const QVariantList &paths, const QString &targetPath,
                               const QString &action);
    Q_INVOKABLE QVariantList contextMenuItems(const QString &path, bool backdrop);
    Q_INVOKABLE void invokeContextMenu(const QString &action, const QString &path);
    Q_INVOKABLE void copyPath(const QString &path);
    Q_INVOKABLE void openInExplorer(const QString &target);
    Q_INVOKABLE QString localPathFromUrl(const QString &url) const;

    void finishTransfer(const QStringList &selectNames, bool clearCut, bool wasDelete);
    void applySelectionSize(int requestId, qint64 bytes, bool truncated);
    void applyScanResult(int requestId, const QString &path, QVector<FileEntry> entries,
                         const QString &error, const QStringList &selectNames);

signals:
    void picked(const QString &path);
    void pickedMany(const QStringList &paths);
    void cancelled();
    void activeChanged();
    void viewChanged();
    void modeChanged();
    void filterChanged();
    void fileNameChanged();
    void pathChanged();
    void locationsChanged();
    void loadingChanged();
    void errorChanged();
    void historyChanged();
    void selectionChanged();
    void previewChanged();
    void previewVisibleChanged();
    void sortChanged();
    void statusChanged();
    void transferRequested(const QString &kind, const QStringList &sources,
                           const QString &destDir, bool permanent,
                           const QStringList &selectNames, bool clearClipboardAfter);
    void renameRequested(const QString &path, const QString &newName);
    void newFolderRequested(const QString &dir, const QString &name);
    void explorerLaunched(const QString &dir);

private:
    enum class HistoryMode { NewEntry, Back, Forward, Refresh, Initial };
    void loadDirectory(const QString &target, HistoryMode mode,
                       const QStringList &selectNames = {});
    void buildLocations();
    bool entryAllowed(const FileEntry &entry) const;
    bool entrySelectable(const FileEntry &entry) const;
    void applyFilterAndSort(QVector<FileEntry> &entries) const;
    void updatePreview();
    QString confirmPath() const;
    QString resolveInitialDir(const QString &startDir) const;
    void rebuildHistory();
    void recordHistory(const QString &path);
    void setError(const QString &error);
    void setLoading(bool loading);
    QString saveValidationError(const QString &name) const;
    QString completeSaveFileNameForOpen() const;
    void stopWatch();
    void updateWatch(const QString &path);
    void pollWatch();
    void updateSelectionSize();
    const FileEntry *entryForPath(const QString &path) const;
    int rowForPath(const QString &path) const;

    Settings *m_settings = nullptr;
    IconStore *m_icons = nullptr;
    FileListModel m_model;
    QVariantList m_locations;
    QVariantList m_quickAccess;
    QVariantList m_frequent;
    QString m_mode = QStringLiteral("openFile");
    QString m_filter;
    QString m_titleOverride;
    QStringList m_saveExtensions;
    QString m_defaultExtension = QStringLiteral("png");
    bool m_saveAnyExtension = false;
    QString m_fileName;
    QString m_path;
    QString m_error;
    QString m_selectedPath;
    QVariantMap m_preview;
    bool m_previewVisible = false;
    bool m_active = false;
    bool m_multi = false;
    int m_anchorRow = -1;
    bool m_loading = false;
    bool m_historyFirst = false;
    QString m_view = QStringLiteral("browse");
    QString m_startDirHint;
    QVariantList m_history;
    QStringList m_back;
    QStringList m_forward;
    QString m_sortKey = QStringLiteral("name");
    bool m_sortDescending = false;
    QString m_selectedSizeText;
    QSet<QString> m_cutPaths;
    QThreadPool m_pool;
    QThreadPool m_sizePool;
    std::shared_ptr<std::atomic<bool>> m_sizeCancel;
    int m_sizeRequestId = 0;
    QTimer *m_pollTimer = nullptr;
    QTimer *m_watchTimer = nullptr;
    bool m_watchEnabled = true;
    bool m_watchValid = false;
    quint64 m_watchCreation = 0;
    qint64 m_watchLastWrite = 0;
    std::atomic<int> m_requestId{0};
};
