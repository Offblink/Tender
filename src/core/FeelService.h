#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class Settings;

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

public:
    explicit FeelService(Settings *settings, QObject *parent = nullptr);
    ~FeelService() override;

    // ---- pure helpers (unit-tested) ----
    static QString mediaKind(const QString &path);
    static bool isMediaPath(const QString &path);
    static QString normalizePath(const QString &input);
    static bool naturalLess(const QString &a, const QString &b);
    static QVariantList scanMediaDirectory(const QString &dir, const QString &sortMode = QStringLiteral("name"));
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

    Q_INVOKABLE void openPath(const QString &path);
    Q_INVOKABLE bool deleteFile(const QString &path);
    Q_INVOKABLE bool deleteCurrent();
    Q_INVOKABLE void openFile(const QString &path);
    Q_INVOKABLE void openDirectory(const QString &path);
    Q_INVOKABLE void browseFolder(const QString &path);
    Q_INVOKABLE void requestOpenFile();
    Q_INVOKABLE void requestOpenFolder();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void openIndex(int index);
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
    void startScan(const QString &dir, const QString &selectPath, bool openFirst, bool keepCurrent);
    void applyScanResult(int generation, const QString &dir, const QString &selectPath,
                         bool openFirst, bool keepCurrent, const QVariantList &list);
    QString currentPathFromPlaylist() const;

    Settings *m_settings = nullptr;
    std::shared_ptr<std::atomic<bool>> m_alive;
    int m_requestId = 0;
    QString m_filePath;
    QString m_mediaKind;
    QString m_folderPath;
    QString m_error;
    QString m_lastError;
    bool m_loading = false;
    QVariantList m_playlist;
    int m_currentIndex = -1;
    int m_rotation = 0;
    qreal m_zoom = 1.0;
    QList<ActionDef> m_actions;
    QVariantList m_shortcuts;
    QHash<QString, QString> m_overrides;
};
