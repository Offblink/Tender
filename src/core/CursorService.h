#pragma once

#include "core/Win32Util.h"

#include <QJsonObject>
#include <QObject>
#include <QPoint>
#include <QTimer>
#include <QVector>

#include <atomic>
#include <memory>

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

/// Pure gesture detector: recognizes a rapid left/right mouse shake inside a
/// rolling time window. Fed by raw input (or the 16ms GetCursorPos fallback).
class CursorShakeDetector
{
public:
    struct Config {
        qint64 windowMs = 600;
        int minReversals = 3;
        int minSegmentPx = 40;
        int minTravelPx = 240;
        double horizontalRatio = 1.5;
        qint64 cooldownMs = 1000;
    };

    explicit CursorShakeDetector(Config config = Config());
    void setConfig(const Config &config) { m_config = config; }
    Config config() const { return m_config; }

    /// Feed one relative mouse movement. Returns true on a fresh trigger.
    bool onMove(qint64 nowMs, int dx, int dy, bool buttonsDown);
    void reset();
    int reversalCount() const { return m_reversals.size(); }

private:
    struct Travel {
        qint64 t = 0;
        int adx = 0;
        int ady = 0;
    };
    void resetMotion();

    Config m_config;
    QVector<Travel> m_travel;
    QVector<qint64> m_reversals;
    int m_x = 0;
    int m_y = 0;
    int m_dir = 0; // -1 / +1
    int m_extreme = 0;
    qint64 m_lastMs = -1;
    qint64 m_lastTriggerMs = -1000000;
};

class CursorService : public QObject
{
    Q_OBJECT
public:
    static constexpr qreal kLocateDurationMs = 900.0;
    static constexpr qreal kLocateReducedDurationMs = 600.0;
    static constexpr qreal kLocateAmplitudePx = 14.0;

    explicit CursorService(Settings *settings, QObject *parent = nullptr);
    ~CursorService() override;

    static QVector<CursorStateSpec> stateSpecs();
    static const CursorStateSpec *specForName(const QString &name);
    /// "" when the handle is an application-defined (non-system) cursor.
    static QString stateNameForHandle(quintptr hcursor);
    /// Damped 3-cycle horizontal wiggle around the fixed hotspot.
    static qreal locateOffsetPx(qreal tMs, qreal durationMs = kLocateDurationMs,
                                qreal amplitudePx = kLocateAmplitudePx);
    static QString cursorAssetsDir();
    static QString markerPath();
    /// Unconditional restore via SPI_SETSCURSORS (use for --restore-cursors).
    static bool restoreSystemCursorsStatic();
    static bool probeToFile(const QString &path);
    static QJsonObject probeObject();

    void start(bool allowApply, bool forceApplyTest, bool allowInput = true);
    void shutdown();
    bool applied() const { return m_applied; }
    bool rawInputOk() const { return m_rawInputOk; }
    bool usingPollFallback() const { return m_usingPoll; }

    Q_INVOKABLE void triggerLocate();
    Q_INVOKABLE void restoreSystemCursors(bool disableSetting = true);
    void applyFromSettings();
    /// Called from ShellController's native event filter for WM_SETTINGCHANGE.
    void onSystemSettingChange();

signals:
    void locateRequested();
    void stateChanged();

private slots:
    void onSettingsChanged();
    void onReapplyTimeout();
    void onPollTick();

private:
    struct RawInput;
    void startInput();
    void stopInput();
    void onShakeDetected();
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
    bool m_allowInput = true;
    bool m_applied = false;
    bool m_ownsMutex = false;
    void *m_mutex = nullptr;
    bool m_suppressSettingChange = false;
    bool m_shuttingDown = false;
    QTimer m_reapplyTimer;
    QTimer m_pollTimer;
    CursorShakeDetector m_detector;
    std::unique_ptr<RawInput> m_rawInput;
    bool m_inputStarted = false;
    bool m_rawInputOk = false;
    bool m_usingPoll = false;
    QPoint m_lastPollPos;
    qint64 m_lastPollMs = 0;
};
