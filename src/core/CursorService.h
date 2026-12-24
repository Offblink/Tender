#pragma once

#include "core/Win32Util.h"

#include <QJsonObject>
#include <QObject>
#include <QPoint>
#include <QTimer>
#include <QVector>

class Settings;

/// One replaceable system cursor state. id is an OCR_* value accepted by
/// SetSystemCursor; hotspot is expressed on the 32x32 design grid.
struct CursorStateSpec {
    QString name;
    DWORD id = 0;
    QString file;
    bool animated = false;
    QPoint hotspot;
    bool official = true;
};

class CursorService : public QObject
{
    Q_OBJECT
public:
    explicit CursorService(Settings *settings, QObject *parent = nullptr);
    ~CursorService() override;

    static QVector<CursorStateSpec> stateSpecs();
    static const CursorStateSpec *specForName(const QString &name);
    /// "" when the handle is an application-defined (non-system) cursor.
    static QString stateNameForHandle(quintptr hcursor);
    static QString cursorAssetsDir();
    static QString markerPath();
    /// Unconditional restore via SPI_SETSCURSORS (use for --restore-cursors).
    static bool restoreSystemCursorsStatic();
    static bool probeToFile(const QString &path);
    static QJsonObject probeObject();

    void start(bool allowApply, bool forceApplyTest);
    void shutdown();
    bool applied() const { return m_applied; }

    Q_INVOKABLE void restoreSystemCursors(bool disableSetting = true);
    void applyFromSettings();
    /// Called from ShellController's native event filter for WM_SETTINGCHANGE.
    void onSystemSettingChange();

signals:
    void stateChanged();

private slots:
    void onSettingsChanged();
    void onReapplyTimeout();

private:
    bool acquireOwnership();
    void releaseOwnership();
    bool applyNow(bool force);
    void restoreNative();
    void writeMarker(int count);
    void removeMarker();
    bool markerExists() const;
    bool shouldApply() const;
    void scheduleReapply();

    Settings *m_settings = nullptr;
    bool m_allowApply = false;
    bool m_forceApplyTest = false;
    bool m_applied = false;
    bool m_ownsMutex = false;
    void *m_mutex = nullptr;
    bool m_suppressSettingChange = false;
    bool m_shuttingDown = false;
    QTimer m_reapplyTimer;
};
