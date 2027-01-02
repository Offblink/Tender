#pragma once

#include <QObject>
#include <QPoint>
#include <QSettings>
#include <QString>
#include <QStringList>

class Settings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(QString hotkeyStart READ hotkeyStart WRITE setHotkeyStart NOTIFY hotkeyStartChanged)
    Q_PROPERTY(QString hotkeyCharms READ hotkeyCharms WRITE setHotkeyCharms NOTIFY hotkeyCharmsChanged)
    Q_PROPERTY(QString hotkeySettings READ hotkeySettings WRITE setHotkeySettings NOTIFY hotkeySettingsChanged)
    Q_PROPERTY(QString hotkeyNotifications READ hotkeyNotifications WRITE setHotkeyNotifications NOTIFY hotkeyNotificationsChanged)
    Q_PROPERTY(QString hotkeyExplorer READ hotkeyExplorer WRITE setHotkeyExplorer NOTIFY hotkeyExplorerChanged)
    Q_PROPERTY(QString hotkeyClipboard READ hotkeyClipboard WRITE setHotkeyClipboard NOTIFY hotkeyClipboardChanged)
    Q_PROPERTY(bool mediaKeysEnabled READ mediaKeysEnabled WRITE setMediaKeysEnabled NOTIFY mediaKeysEnabledChanged)
    Q_PROPERTY(QString taskbarMode READ taskbarMode WRITE setTaskbarMode NOTIFY taskbarModeChanged)
    Q_PROPERTY(bool autostart READ autostart WRITE setAutostart NOTIFY autostartChanged)
    Q_PROPERTY(bool closeOnLaunch READ closeOnLaunch WRITE setCloseOnLaunch NOTIFY closeOnLaunchChanged)
    Q_PROPERTY(bool switcherAltTab READ switcherAltTab WRITE setSwitcherAltTab NOTIFY switcherAltTabChanged)
    Q_PROPERTY(bool switcherWinTab READ switcherWinTab WRITE setSwitcherWinTab NOTIFY switcherWinTabChanged)
    Q_PROPERTY(bool switcherThumbnails READ switcherThumbnails WRITE setSwitcherThumbnails NOTIFY switcherThumbnailsChanged)
    Q_PROPERTY(QStringList pinnedAppIds READ pinnedAppIds WRITE setPinnedAppIds NOTIFY pinnedAppsChanged)
    Q_PROPERTY(QStringList startPinnedAppIds READ startPinnedAppIds WRITE setStartPinnedAppIds NOTIFY startPinnedAppsChanged)
    Q_PROPERTY(QStringList startCardOrder READ startCardOrder WRITE setStartCardOrder NOTIFY startCardOrderChanged)
    Q_PROPERTY(QStringList trayOrder READ trayOrder WRITE setTrayOrder NOTIFY trayOrderChanged)
    Q_PROPERTY(QStringList startCardLayout READ startCardLayout WRITE setStartCardLayout NOTIFY startCardLayoutChanged)
    Q_PROPERTY(QStringList startAppOrder READ startAppOrder WRITE setStartAppOrder NOTIFY startAppOrderChanged)
    Q_PROPERTY(QString weatherCity READ weatherCity WRITE setWeatherCity NOTIFY weatherCityChanged)
    Q_PROPERTY(bool notifyTakeover READ notifyTakeover WRITE setNotifyTakeover NOTIFY notifyTakeoverChanged)
    Q_PROPERTY(bool soundEnabled READ soundEnabled WRITE setSoundEnabled NOTIFY soundEnabledChanged)
    Q_PROPERTY(bool batteryTakeover READ batteryTakeover WRITE setBatteryTakeover NOTIFY batteryTakeoverChanged)
    Q_PROPERTY(int batteryLowThreshold READ batteryLowThreshold WRITE setBatteryLowThreshold NOTIFY batteryLowThresholdChanged)
    Q_PROPERTY(bool usageEnabled READ usageEnabled WRITE setUsageEnabled NOTIFY usageEnabledChanged)
    Q_PROPERTY(bool replaceWindowsAutoLock READ replaceWindowsAutoLock WRITE setReplaceWindowsAutoLock
               NOTIFY replaceWindowsAutoLockChanged)
    Q_PROPERTY(bool standbyEnabled READ standbyEnabled WRITE setStandbyEnabled
               NOTIFY standbyEnabledChanged)

public:
    explicit Settings(QObject *parent = nullptr);

    static QString configDir();
    static QString configFile();

    QString accent() const;
    void setAccent(const QString &value);

    QString themeMode() const;
    void setThemeMode(const QString &value);

    bool reducedMotion() const;
    void setReducedMotion(bool value);

    QString hotkeyStart() const;
    void setHotkeyStart(const QString &value);

    QString hotkeyCharms() const;
    void setHotkeyCharms(const QString &value);
    QString hotkeySettings() const;
    void setHotkeySettings(const QString &value);
    QString hotkeyNotifications() const;
    void setHotkeyNotifications(const QString &value);
    QString hotkeyRun() const;
    void setHotkeyRun(const QString &value);
    QString hotkeyTaskMgr() const;
    void setHotkeyTaskMgr(const QString &value);
    QString hotkeyExplorer() const;
    void setHotkeyExplorer(const QString &value);
    QString hotkeyClipboard() const;
    void setHotkeyClipboard(const QString &value);
    QString fileManagerLastPath() const;
    void setFileManagerLastPath(const QString &value);
    QString fileManagerLastPickerDir() const;
    void setFileManagerLastPickerDir(const QString &value);
    QString fileManagerWindowGeometry() const;
    void setFileManagerWindowGeometry(const QString &value);
    QStringList fileManagerQuickAccess() const;
    void setFileManagerQuickAccess(const QStringList &paths);
    bool hasFileManagerQuickAccess() const;
    QStringList fileManagerFrequent() const;
    void setFileManagerFrequent(const QStringList &entries);
    QString fileManagerSortKey() const;
    void setFileManagerSortKey(const QString &key);
    bool fileManagerSortDescending() const;
    void setFileManagerSortDescending(bool value);
    bool fileManagerConfirmDelete() const;
    void setFileManagerConfirmDelete(bool value);
    bool fileManagerShowHidden() const;
    void setFileManagerShowHidden(bool value);
    bool fileManagerPreviewVisible() const;
    void setFileManagerPreviewVisible(bool value);
    bool fileManagerPickerPreviewVisible() const;
    void setFileManagerPickerPreviewVisible(bool value);
    bool folderHandler() const;
    void setFolderHandler(bool value);
    bool redirectWindows() const;
    void setRedirectWindows(bool value);
    bool takeoverFileDialogs() const;
    void setTakeoverFileDialogs(bool value);
    bool selfHeal() const;
    void setSelfHeal(bool value);
    QString assocStatus() const;
    void setAssocStatus(const QString &status);
    QString envLastBuild() const;
    void setEnvLastBuild(const QString &build);
    QStringList fileManagerCustomIcons() const;
    void setFileManagerCustomIcons(const QStringList &entries);
    QStringList fileManagerAdminRun() const;
    void setFileManagerAdminRun(const QStringList &paths);
    QStringList fileManagerOpenWithHistory() const;
    void setFileManagerOpenWithHistory(const QStringList &paths);
    bool desktopIconsEnabled() const;
    void setDesktopIconsEnabled(bool value);
    bool desktopIconsAutoArrange() const;
    void setDesktopIconsAutoArrange(bool value);
    bool desktopIconsShowRecycleBin() const;
    void setDesktopIconsShowRecycleBin(bool value);
    bool desktopIconsPagingEnabled() const;
    void setDesktopIconsPagingEnabled(bool value);
    QString desktopIconsStatus() const;
    void setDesktopIconsStatus(const QString &status);
    bool mediaKeysEnabled() const;
    void setMediaKeysEnabled(bool value);

    QString taskbarMode() const;
    void setTaskbarMode(const QString &value);

    bool autostart() const;
    void setAutostart(bool value);

    bool closeOnLaunch() const;
    void setCloseOnLaunch(bool value);

    bool switcherAltTab() const;
    void setSwitcherAltTab(bool value);

    bool switcherWinTab() const;
    void setSwitcherWinTab(bool value);

    bool switcherThumbnails() const;
    void setSwitcherThumbnails(bool value);

    QStringList pinnedAppIds() const;
    void setPinnedAppIds(const QStringList &ids);
    bool hasPinnedKey() const;
    QStringList startPinnedAppIds() const;
    void setStartPinnedAppIds(const QStringList &ids);
    QStringList startCardOrder() const;
    void setStartCardOrder(const QStringList &order);
    QStringList trayOrder() const;
    void setTrayOrder(const QStringList &order);
    QStringList startCardLayout() const;
    void setStartCardLayout(const QStringList &layout);
    QStringList startAppOrder() const;
    void setStartAppOrder(const QStringList &order);

    QString weatherCity() const;
    void setWeatherCity(const QString &value);
    QString weatherLast() const;
    void setWeatherLast(const QString &value);

    bool notifyTakeover() const;
    void setNotifyTakeover(bool value);
    bool soundEnabled() const;
    void setSoundEnabled(bool value);
    bool batteryTakeover() const;
    void setBatteryTakeover(bool value);
    int batteryLowThreshold() const;
    void setBatteryLowThreshold(int value);
    QStringList runHistory() const;
    void setRunHistory(const QStringList &history);
    QString runLast() const;
    void setRunLast(const QString &value);

    QString dynPath() const;
    void setDynPath(const QString &value);
    QString dynCrop() const;
    void setDynCrop(const QString &value);
    bool dynActive() const;
    void setDynActive(bool value);

    bool usageEnabled() const;
    void setUsageEnabled(bool value);

    bool replaceWindowsAutoLock() const;
    void setReplaceWindowsAutoLock(bool value);
    int windowsAutoLockPrevAc() const;
    int windowsAutoLockPrevDc() const;
    void setWindowsAutoLockPrev(int ac, int dc);
    bool windowsAutoLockDeclined() const;
    void setWindowsAutoLockDeclined(bool value);

    // Voice input (Win+H dictation)
    bool voiceWinH() const;
    void setVoiceWinH(bool value);
    bool voiceAutoPunctuation() const;
    void setVoiceAutoPunctuation(bool value);

    // Capture (PrtSc screenshot / recording / OCR)
    bool capturePrtsc() const;
    void setCapturePrtsc(bool value);
    QString captureLastMode() const;
    void setCaptureLastMode(const QString &value);
    QString captureLastSelect() const;
    void setCaptureLastSelect(const QString &value);
    QString captureScreenshotDir() const;
    void setCaptureScreenshotDir(const QString &value);
    QString captureRecordDir() const;
    void setCaptureRecordDir(const QString &value);
    int captureRecordFps() const;
    void setCaptureRecordFps(int value);
    bool captureRecordSystemAudio() const;
    void setCaptureRecordSystemAudio(bool value);
    bool captureRecordMic() const;
    void setCaptureRecordMic(bool value);
    QString captureOcrLanguage() const;
    void setCaptureOcrLanguage(const QString &value);
    QString captureColor(const QString &tool) const;
    void setCaptureColor(const QString &tool, const QString &hex);
    QPoint captureRecBarPos() const;
    void setCaptureRecBarPos(const QPoint &pos);
    QPoint captureTopBarPos() const;
    void setCaptureTopBarPos(const QPoint &pos);

    // Nearby transfer
    bool nearbyEnabled() const;
    void setNearbyEnabled(bool value);
    QString nearbyDeviceName() const;
    void setNearbyDeviceName(const QString &value);
    bool nearbyAutoAcceptTrusted() const;
    void setNearbyAutoAcceptTrusted(bool value);
    bool nearbyBleRendezvous() const;
    void setNearbyBleRendezvous(bool value);
    QString nearbyLastDir() const;
    void setNearbyLastDir(const QString &value);

    // InTend phone bridge (persisted in <configDir>/inten.json)
    bool intendEnabled() const;
    void setIntendEnabled(bool value);

    // Away file agent
    bool awayEnabled() const;
    void setAwayEnabled(bool value);
    QString awayApiUrl() const;
    void setAwayApiUrl(const QString &value);
    QString awayModel() const;
    void setAwayModel(const QString &value);
    bool awayBackupBeforeWrite() const;
    void setAwayBackupBeforeWrite(bool value);
    bool awayHotspotFallback() const;
    void setAwayHotspotFallback(bool value);
    QString awayReceiveDir() const;
    void setAwayReceiveDir(const QString &value);
    QString awayLastPeerId() const;
    void setAwayLastPeerId(const QString &value);

    // Updater
    bool updateAutoCheck() const;
    void setUpdateAutoCheck(bool value);

    // Media viewer (Feel)
    int feelSeekStepSec() const;
    void setFeelSeekStepSec(int value);
    int feelVolumeStepPct() const;
    void setFeelVolumeStepPct(int value);
    int feelVolume() const;
    void setFeelVolume(int value);
    QString feelPlayMode() const;
    void setFeelPlayMode(const QString &value);
    double feelSpeed() const;
    void setFeelSpeed(double value);
    QString feelSortMode() const;
    void setFeelSortMode(const QString &value);
    bool feelOcrEnabled() const;
    void setFeelOcrEnabled(bool value);
    bool feelDirectDelete() const;
    void setFeelDirectDelete(bool value);
    QStringList feelShortcuts() const;
    void setFeelShortcuts(const QStringList &entries);
    bool feelTakeover() const;
    void setFeelTakeover(bool value);
    QString feelTakeoverStatus() const;
    void setFeelTakeoverStatus(const QString &status);

    // Mouse layer (custom cursor icons)
    bool cursorCustom() const;
    void setCursorCustom(bool value);

    // Ctrl-hold magnifier
    bool magnifierEnabled() const;
    void setMagnifierEnabled(bool value);
    qreal magnifierZoom() const;
    void setMagnifierZoom(qreal value);
    int magnifierSize() const;
    void setMagnifierSize(int value);
    int magnifierOffset() const;
    void setMagnifierOffset(int value);

    // Tender standby (screen saver replacement)
    bool standbyEnabled() const;
    void setStandbyEnabled(bool value);
    int standbyTimeoutSec() const;

signals:
    void voiceChanged();
    void captureChanged();
    void nearbyChanged();
    void awayChanged();
    void intendChanged();
    void accentChanged();
    void themeModeChanged();
    void reducedMotionChanged();
    void hotkeyStartChanged();
    void hotkeyCharmsChanged();
    void hotkeySettingsChanged();
    void hotkeyNotificationsChanged();
    void hotkeyRunChanged();
    void hotkeyTaskMgrChanged();
    void hotkeyExplorerChanged();
    void hotkeyClipboardChanged();
    void mediaKeysEnabledChanged();
    void taskbarModeChanged();
    void autostartChanged();
    void closeOnLaunchChanged();
    void switcherAltTabChanged();
    void switcherWinTabChanged();
    void switcherThumbnailsChanged();
    void pinnedAppsChanged();
    void startPinnedAppsChanged();
    void startCardOrderChanged();
    void trayOrderChanged();
    void startCardLayoutChanged();
    void startAppOrderChanged();
    void weatherCityChanged();
    void notifyTakeoverChanged();
    void soundEnabledChanged();
    void batteryTakeoverChanged();
    void batteryLowThresholdChanged();
    void usageEnabledChanged();
    void replaceWindowsAutoLockChanged();
    void standbyEnabledChanged();
    void cursorChanged();
    void magnifierChanged();
    void feelTakeoverChanged();
    void folderHandlerChanged();
    void redirectWindowsChanged();
    void takeoverFileDialogsChanged();
    void selfHealChanged();
    void assocStatusChanged();
    void desktopIconsEnabledChanged();
    void desktopIconsAutoArrangeChanged();
    void desktopIconsShowRecycleBinChanged();
    void desktopIconsPagingEnabledChanged();
    void desktopIconsStatusChanged();

private:
    void writeAutostartRegistry(bool enabled);
    void migrateLegacyFeelConfig();

    QSettings m_settings;
};
