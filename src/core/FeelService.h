#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class Settings;
class QTimer;

/// Native media viewer backend for the "Feel" page (SPEC-FEEL.md).
/// M1 scope: media classification, directory queue scanning, image viewing
/// state (zoom/rotation), and the shortcut action registry. Playback (M3),
/// store/OCR/library operations (M2/M4) are layered on top of this service.
class FeelService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString filePath READ filePath NOTIFY currentChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY currentChanged)
    Q_PROPERTY(QString mediaKind READ mediaKind NOTIFY currentChanged)
    Q_PROPERTY(QString folderPath READ folderPath NOTIFY folderChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QVariantList playlist READ playlist NOTIFY playlistChanged)
    Q_PROPERTY(QVariantList libraryItems READ libraryItems NOTIFY libraryChanged)
    Q_PROPERTY(int mediaCount READ mediaCount NOTIFY libraryChanged)
    Q_PROPERTY(QString filterKind READ filterKind WRITE setFilterKind NOTIFY filterChanged)
    Q_PROPERTY(QString filterExtension READ filterExtension WRITE setFilterExtension NOTIFY filterChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterChanged)
    Q_PROPERTY(QStringList extensionOptions READ extensionOptions NOTIFY libraryChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(QString currentLabel READ currentLabel NOTIFY currentChanged)
    Q_PROPERTY(QUrl imageUrl READ imageUrl NOTIFY currentChanged)
    Q_PROPERTY(int rotation READ rotation NOTIFY rotationChanged)
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY shortcutsChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(int seekStepSec READ seekStepSec WRITE setSeekStepSec NOTIFY settingsChanged)
    Q_PROPERTY(int volumeStepPct READ volumeStepPct WRITE setVolumeStepPct NOTIFY settingsChanged)
    Q_PROPERTY(QString playMode READ playMode WRITE setPlayMode NOTIFY settingsChanged)
    Q_PROPERTY(QString sortMode READ sortMode WRITE setSortMode NOTIFY settingsChanged)
    Q_PROPERTY(bool ocrEnabled READ ocrEnabled WRITE setOcrEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool directDelete READ directDelete WRITE setDirectDelete NOTIFY settingsChanged)
    Q_PROPERTY(QString initialSection READ initialSection WRITE setInitialSection)
    Q_PROPERTY(QStringList favoritePaths READ favoritePaths NOTIFY favoritesChanged)
    Q_PROPERTY(bool currentFavorite READ currentFavorite NOTIFY currentFavoriteChanged)
    Q_PROPERTY(QString libraryPath READ libraryPath NOTIFY libraryPathChanged)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY libraryChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(bool selectionMode READ selectionMode WRITE setSelectionMode NOTIFY selectionChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(QStringList selectedPaths READ selectedPaths NOTIFY selectionChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY positionChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY durationChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playbackStateChanged)
    Q_PROPERTY(int mediaVolume READ mediaVolume WRITE setMediaVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool mediaMuted READ mediaMuted WRITE setMediaMuted NOTIFY mutedChanged)
    Q_PROPERTY(double playbackRate READ playbackRate WRITE setPlaybackRate NOTIFY rateChanged)
    Q_PROPERTY(QVariantList bookmarks READ bookmarks NOTIFY bookmarksChanged)
    Q_PROPERTY(QVariantMap currentInfo READ currentInfo NOTIFY currentInfoChanged)
    Q_PROPERTY(QImage previewImage READ previewImage NOTIFY previewImageChanged)
    Q_PROPERTY(bool tempRateActive READ tempRateActive NOTIFY rateChanged)

public:
    explicit FeelService(Settings *settings, QObject *parent = nullptr);
    ~FeelService() override;

    // ---- pure helpers (unit-tested) ----
    static QString mediaKind(const QString &path);
    static bool isMediaPath(const QString &path);
    static QString normalizePath(const QString &input);
    static bool naturalLess(const QString &a, const QString &b);
    static QVariantList scanMediaDirectory(const QString &dir, const QString &sortMode = QStringLiteral("name"));
    static QVariantMap scanDirectory(const QString &dir, const QString &sortMode = QStringLiteral("name"));
    static QString formatDuration(qint64 ms);
    static QString imageFilter();
    static QString mediaFilter();
    static bool pathsEqual(const QString &a, const QString &b);
    static bool moveToRecycleBin(const QStringList &paths);

    QString filePath() const { return m_filePath; }
    QString fileName() const;
    QString mediaKind() const { return m_mediaKind; }
    QString folderPath() const { return m_folderPath; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    QVariantList playlist() const { return m_playlist; }
    QVariantList libraryItems() const { return m_libraryItems; }
    int mediaCount() const { return m_allMedia.size(); }
    QString filterKind() const { return m_filterKind; }
    void setFilterKind(const QString &value);
    QString filterExtension() const { return m_filterExtension; }
    void setFilterExtension(const QString &value);
    QString searchQuery() const { return m_searchQuery; }
    void setSearchQuery(const QString &value);
    QStringList extensionOptions() const { return m_extensionOptions; }
    int currentIndex() const { return m_currentIndex; }
    QString currentLabel() const;
    QUrl imageUrl() const;
    int rotation() const { return m_rotation; }
    qreal zoom() const { return m_zoom; }
    void setZoom(qreal value);
    QVariantList shortcuts() const { return m_shortcuts; }
    QString lastError() const { return m_lastError; }
    int seekStepSec() const;
    void setSeekStepSec(int value);
    int volumeStepPct() const;
    void setVolumeStepPct(int value);
    QString playMode() const;
    void setPlayMode(const QString &value);
    QString sortMode() const;
    void setSortMode(const QString &value);
    bool ocrEnabled() const;
    void setOcrEnabled(bool value);
    bool directDelete() const;
    void setDirectDelete(bool value);
    QString initialSection() const { return m_initialSection; }
    void setInitialSection(const QString &value) { m_initialSection = value.trimmed().toLower(); }
    QStringList favoritePaths() const;
    bool currentFavorite() const { return !m_filePath.isEmpty() && isPathFavorite(m_filePath); }
    QString libraryPath() const { return m_libraryPath; }
    int folderCount() const { return m_folders.size(); }
    bool canGoBack() const;
    bool canGoForward() const;
    bool selectionMode() const { return m_selectionMode; }
    Q_INVOKABLE void setSelectionMode(bool on);
    int selectedCount() const { return m_selectedPaths.size(); }
    QStringList selectedPaths() const { return m_selectedPaths; }
    qint64 positionMs() const;
    qint64 durationMs() const;
    bool playing() const;
    int mediaVolume() const;
    void setMediaVolume(int value);
    bool mediaMuted() const { return m_muted; }
    void setMediaMuted(bool value);
    double playbackRate() const;
    void setPlaybackRate(double value);
    QVariantList bookmarks() const { return m_bookmarks; }
    QVariantMap currentInfo() const;
    QImage frameImage() const;
    QImage previewImage() const { return m_previewImage; }
    bool tempRateActive() const { return m_tempRateActive; }
    /// image://feelthumb/<id> URL for a local path or file:// URL (256-entry LRU).
    Q_INVOKABLE QString thumbUrl(const QString &pathOrUrl) const;
    Q_INVOKABLE void requestPreview(qint64 ms);
    Q_INVOKABLE void cancelPreview();
    Q_INVOKABLE QString logFilePath() const;
    Q_INVOKABLE QString logDirectory() const;
    Q_INVOKABLE void openLogFile();
    Q_INVOKABLE void openLogDir();
    /// Map a shortcut sequence to the Windows virtual key used for hold detection.
    static int virtualKeyForSequence(const QString &sequence);

    Q_INVOKABLE void openPath(const QString &path);
    Q_INVOKABLE bool deleteFile(const QString &path);
    Q_INVOKABLE bool deleteCurrent();
    Q_INVOKABLE bool isFavorite(const QString &path) const;
    Q_INVOKABLE bool toggleFavorite(const QString &path);
    Q_INVOKABLE bool renameFile(const QString &path, const QString &newName);
    Q_INVOKABLE void toggleSelectionAt(int index);
    Q_INVOKABLE void toggleSelectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void beginMarquee(int anchorIndex);
    Q_INVOKABLE void updateMarquee(int currentIndex);
    Q_INVOKABLE void endMarquee();
    Q_INVOKABLE bool deleteSelected();
    Q_INVOKABLE void requestMoveTarget();
    Q_INVOKABLE bool moveSelectedTo(const QString &destDir);
    Q_INVOKABLE QString openSelected();
    Q_INVOKABLE void togglePlayback();
    /// Pause audio/video if currently playing (no-op otherwise).
    Q_INVOKABLE void pausePlayback();
    /// Window visibility tracking: hidden/minimized pauses playback and blocks
    /// auto-advance so audio never restarts in the background.
    Q_INVOKABLE void setWindowVisible(bool visible);
    Q_INVOKABLE void seekTo(qint64 ms);
    Q_INVOKABLE void cyclePlayMode();
    Q_INVOKABLE void cyclePlaybackRate(int direction);
    Q_INVOKABLE bool isRateSupported(double rate) const;
    Q_INVOKABLE void addBookmark(qint64 posMs, const QString &label);
    Q_INVOKABLE void removeBookmark(qint64 id);
    Q_INVOKABLE void jumpBookmark(qint64 posMs);
    Q_INVOKABLE void openFile(const QString &path);
    Q_INVOKABLE void openDirectory(const QString &path);
    Q_INVOKABLE void browseFolder(const QString &path);
    Q_INVOKABLE void navigateLibrary(const QString &path);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void recordSectionChange(const QString &section);
    Q_INVOKABLE void refreshCurrentInfo();
    Q_INVOKABLE void requestOpenFile();
    Q_INVOKABLE void requestOpenFolder();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void openIndex(int index);
    Q_INVOKABLE void openLibraryIndex(int index);
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void resetZoom();
    Q_INVOKABLE void rotateLeft();
    Q_INVOKABLE void rotateRight();
    Q_INVOKABLE void setRotation(int degrees);
    Q_INVOKABLE void invokeAction(const QString &id);
    Q_INVOKABLE QString sequenceFor(const QString &id) const;
    Q_INVOKABLE bool rebindAction(const QString &id, const QString &sequence);
    Q_INVOKABLE bool isImplemented(const QString &id) const;

signals:
    void currentChanged();
    void folderChanged();
    void loadingChanged();
    void errorChanged();
    void playlistChanged();
    void libraryChanged();
    void filterChanged();
    void favoritesChanged();
    void currentFavoriteChanged();
    void libraryPathChanged();
    void historyChanged();
    void sectionRequested(const QString &section);
    void selectionChanged();
    void positionChanged();
    void durationChanged();
    void playbackStateChanged();
    void volumeChanged();
    void mutedChanged();
    void rateChanged();
    void bookmarksChanged();
    void currentInfoChanged();
    void previewImageChanged();
    void frameImageChanged();
    void rotationChanged();
    void zoomChanged();
    void shortcutsChanged();
    void lastErrorChanged();
    void settingsChanged();
    void actionTriggered(const QString &id);
    void pickerRequested(const QString &mode, const QString &filter, const QString &startDir,
                         const QString &requester);

private:
    struct ActionDef {
        QString id;
        QString group;
        QString context;
        QString label;
        QString defaultSequence;
        bool implemented = false;
    };

    void buildActions();
    QString actionSequence(const ActionDef &def) const;
    void rebuildShortcuts();
    void loadShortcutOverrides();
    void persistShortcutOverrides();
    void setError(const QString &message);
    void setLoading(bool value);
    void setLastError(const QString &message);
    void setZoomInternal(qreal value);
    void setRotationInternal(int degrees);
    void setCurrentFile(const QString &path);
    void openFileInternal(const QString &raw, bool pushHistory, bool navigateLibrary);
    void pushPageHistory(const QString &section, const QString &path);
    void applyHistoryEntry(const QString &section, const QString &path);
    bool historyEntryAlive(const QString &section, const QString &path) const;
    void updateCurrentInfoBase();
    void updateCurrentInfoResolution(const QString &path, const QSize &size);
    void startScan(const QString &dir, const QString &selectPath, bool openFirst, bool keepCurrent,
                   bool navigateLibrary, bool pushHistory);
    void applyScanResult(int generation, const QString &dir, const QString &selectPath,
                         bool openFirst, bool keepCurrent, bool navigateLibrary, bool pushHistory,
                         const QVariantMap &result);
    void startVideoThumbnails(int generation, const QVariantList &media);
    void startOcr(int generation, const QVariantList &media, bool force);
    bool isPathFavorite(const QString &path) const;
    bool isPathSelected(const QString &path) const;
    void pruneSelection();
    void reloadFavorites();
    QString currentPathFromPlaylist() const;
    void rebuildLibrary();
    void clearPreview();
    void composePreviewFrame();
    void scheduleHold(const QString &actionId, bool forward);
    void cancelHold();
    void startTempRate(bool fast);
    void endTempRate();

    Settings *m_settings = nullptr;
    std::unique_ptr<class FeelStore> m_store;
    class FeelMediaEngine *m_engine = nullptr;
    class FeelMediaEngine *m_previewEngine = nullptr;
    QString m_previewPath;
    QImage m_previewImage;
    qint64 m_previewPosMs = 0;
    bool m_previewPending = false;
    bool m_previewReady = false;
    QTimer *m_holdTimer = nullptr;
    QTimer *m_holdPollTimer = nullptr;
    QString m_holdActionId;
    bool m_holdForward = false;
    int m_holdVk = 0;
    bool m_tempRateActive = false;
    bool m_tempRateFast = false;
    double m_tempRateSaved = 1.0;
    QVariantList m_bookmarks;
    bool m_muted = false;
    bool m_windowHidden = false;
    void onMediaEnded();
    void reloadBookmarks();
    std::shared_ptr<std::atomic<bool>> m_alive;
    QThreadPool m_ocrPool;
    std::atomic<int> m_ocrGeneration{0};
    bool m_forceOcrPending = false;
    int m_requestId = 0;
    QString m_imageFallbackPath;
    QString m_filePath;
    QString m_mediaKind;
    QString m_folderPath;
    QString m_error;
    QString m_lastError;
    bool m_loading = false;
    QVariantList m_playlist;
    QVariantList m_allMedia;
    QVariantList m_folders;
    QVariantList m_libraryItems;
    QString m_libraryPath;
    QString m_thumbDir;
    QVariantMap m_currentInfo;
    QString m_currentInfoPath;
    int m_infoRequestId = 0;
    struct HistoryEntry {
        QString section;
        QString path;
    };
    QList<HistoryEntry> m_history;
    int m_historyIndex = -1;
    bool m_selectionMode = false;
    QStringList m_selectedPaths;
    QStringList m_marqueeBase;
    int m_marqueeAnchor = -1;
    bool m_marqueeAdd = true;
    QStringList m_extensionOptions;
    QString m_filterKind = QStringLiteral("all");
    QString m_filterExtension;
    QString m_searchQuery;
    QString m_initialSection;
    QStringList m_favoritePaths;
    int m_currentIndex = -1;
    int m_rotation = 0;
    qreal m_zoom = 1.0;
    QList<ActionDef> m_actions;
    QVariantList m_shortcuts;
    QHash<QString, QString> m_overrides;
};
