cmake_minimum_required(VERSION 3.21)
project(Tender VERSION 0.2.7 LANGUAGES CXX)
enable_language(RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Qml Quick Sql Network)
qt_standard_project_setup(REQUIRES 6.5)

set(TENDER_OPENCV_ROOT "C:/Users/37549/Tools/opencv-4.10.0/opencv/build" CACHE PATH
    "OpenCV 4.10 prebuilt build directory (include/, x64/vc16/lib/opencv_world4100.lib)")
if(NOT EXISTS "${TENDER_OPENCV_ROOT}/include/opencv2/core.hpp")
    message(FATAL_ERROR "OpenCV not found at TENDER_OPENCV_ROOT=${TENDER_OPENCV_ROOT}")
endif()

set(TENDER_SHERPA_ROOT "C:/Users/37549/Tools/sherpa-onnx-2.0.4" CACHE PATH
    "sherpa-onnx prebuilt directory (include/, lib/sherpa-onnx-c-api.lib, lib/*.dll)")
if(NOT EXISTS "${TENDER_SHERPA_ROOT}/include/sherpa-onnx/c-api/c-api.h")
    message(FATAL_ERROR "sherpa-onnx not found at TENDER_SHERPA_ROOT=${TENDER_SHERPA_ROOT}")
endif()

set(APP_SOURCES
    src/core/Settings.h
    src/core/Settings.cpp
    src/core/ConnectivityGlyph.h
    src/core/AttentionTracker.h
    src/core/SystemStatus.h
    src/core/SystemStatus.cpp
    src/core/WeatherProtocol.h
    src/core/WeatherProtocol.cpp
    src/core/WeatherService.h
    src/core/WeatherService.cpp
    src/core/SearchService.h
    src/core/SearchService.cpp
    src/core/Pinyin.h
    src/core/Pinyin.cpp
    src/core/PinyinData.inc
    src/core/EverythingSearch.h
    src/core/EverythingSearch.cpp
    src/core/FileListModel.h
    src/core/FileListModel.cpp
    src/core/FileIconTheme.h
    src/core/FileIconTheme.cpp
    src/core/FileManagerService.h
    src/core/FileManagerService.cpp
    src/core/ContextMenuHost.h
    src/core/ContextMenuHost.cpp
    src/core/FileContextMenuClient.h
    src/core/FileContextMenuClient.cpp
    src/core/FilePickerService.h
    src/core/FilePickerService.cpp
    src/core/PickerIpcService.h
    src/core/PickerIpcService.cpp
    src/core/FileTransferService.h
    src/core/FileTransferService.cpp
    src/core/FeelProbe.h
    src/core/FeelProbe.cpp
    src/core/FeelService.h
    src/core/FeelService.cpp
    src/core/FeelStore.h
    src/core/FeelStore.cpp
    src/core/FeelMediaEngine.h
    src/core/FeelMediaEngine.cpp
    src/core/FeelLog.h
    src/core/FeelLog.cpp
    src/core/FeelThumbProvider.h
    src/core/FeelThumbProvider.cpp
    src/shell/FeelVideoItem.h
    src/shell/FeelVideoItem.cpp
    src/shell/FeelPreviewItem.h
    src/shell/FeelPreviewItem.cpp
    src/core/FolderAssociation.h
    src/core/FolderAssociation.cpp
    src/core/ModelDownloader.h
    src/core/ModelDownloader.cpp
    src/core/MediaAssociation.h
    src/core/MediaAssociation.cpp
    third_party/UserChoiceLatestHash/HashTables.cpp
    third_party/UserChoiceLatestHash/HashCodec.cpp
    src/core/FileShellWatcher.h
    src/core/FileShellWatcher.cpp
    src/core/ShellChangeWatcher.h
    src/core/ShellChangeWatcher.cpp
    src/core/FileDialogWatcher.h
    src/core/FileDialogWatcher.cpp
    src/core/DesktopShellHost.h
    src/core/DesktopShellHost.cpp
    src/core/DesktopIconService.h
    src/core/DesktopIconService.cpp
    src/core/WindowRaise.h
    src/core/WindowRaise.cpp
    src/core/TrayProbe.h
    src/core/TrayProbe.cpp
    src/core/NotificationService.h
    src/core/NotificationService.cpp
    src/core/SoundService.h
    src/core/SoundService.cpp
    src/core/BatteryAlertService.h
    src/core/BatteryAlertService.cpp
    src/core/RunMatcher.h
    src/core/RunMatcher.cpp
    src/core/RunService.h
    src/core/RunService.cpp
    src/core/TaskManagerService.h
    src/core/TaskManagerService.cpp
    src/core/StateService.h
    src/core/StateService.cpp
    src/core/RoutineService.h
    src/core/RoutineService.cpp
    src/core/LockService.h
    src/core/LockServiceInternal.h
    src/core/LockService.cpp
    src/core/LockServiceOverlay.cpp
    src/core/LockServiceAuth.cpp
    src/core/LockServiceBiometric.cpp
    src/core/LockServiceIdle.cpp
    src/core/FaceTemplates.h
    src/core/FaceTemplates.cpp
    src/core/FaceEngine.h
    src/core/FaceEngine.cpp
    src/core/FaceService.h
    src/core/FaceService.cpp
    src/core/FingerprintService.h
    src/core/FingerprintService.cpp
    src/core/LockBackgroundProvider.h
    src/core/LockBackgroundProvider.cpp
    src/core/ProfileAvatarProvider.h
    src/core/ProfileAvatarProvider.cpp
    src/core/IdleLockPolicy.h
    src/core/WallpaperService.h
    src/core/WallpaperService.cpp
    src/core/UnlockService.h
    src/core/UnlockService.cpp
    src/core/UsageService.h
    src/core/UsageService.cpp
    src/core/ClipboardService.h
    src/core/ClipboardService.cpp
    src/core/CaptureModel.h
    src/core/CaptureModel.cpp
    src/core/CaptureWindowList.h
    src/core/CaptureWindowList.cpp
    src/core/ScreenSnapshot.h
    src/core/ScreenSnapshot.cpp
    src/core/ScrollCapture.h
    src/core/ScrollCapture.cpp
    src/core/OcrService.h
    src/core/OcrService.cpp
    src/core/CaptureLog.h
    src/core/CaptureLog.cpp
    src/core/RecordingRecovery.h
    src/core/RecordingRecovery.cpp
    src/core/ScreenRecorder.h
    src/core/ScreenRecorder.cpp
    src/core/CaptureService.h
    src/core/CaptureService.cpp
    src/core/CursorService.h
    src/core/CursorService.cpp
    src/core/MagnifierService.h
    src/core/MagnifierService.cpp
    src/shell/MagnifierItem.h
    src/shell/MagnifierItem.cpp
    src/core/VoicePunctuation.h
    src/core/VoicePunctuation.cpp
    src/core/VoiceService.h
    src/core/VoiceService.cpp
    src/core/HotspotController.h
    src/core/HotspotController.cpp
    src/core/NearbyCrypto.h
    src/core/NearbyCrypto.cpp
    src/core/NearbyProtocol.h
    src/core/NearbyProtocol.cpp
    src/core/NearbyStore.h
    src/core/NearbyStore.cpp
    src/core/NearbyDiscovery.h
    src/core/NearbyDiscovery.cpp
    src/core/NearbyTransport.h
    src/core/NearbyTransport.cpp
    src/core/NearbySecureChannel.h
    src/core/NearbySecureChannel.cpp
    src/core/NearbyTransferService.h
    src/core/NearbyTransferService.cpp
    src/core/AwayProtocol.h
    src/core/AwayProtocol.cpp
    src/core/AwayStore.h
    src/core/AwayStore.cpp
    src/core/AwayBackup.h
    src/core/AwayBackup.cpp
    src/core/AwayDiscovery.h
    src/core/AwayDiscovery.cpp
    src/core/AwaySession.h
    src/core/AwaySession.cpp
    src/core/AwayTools.h
    src/core/AwayTools.cpp
    src/core/AwayAgent.h
    src/core/AwayAgent.cpp
    src/core/AwayService.h
    src/core/AwayService.cpp
    src/core/IntendProtocol.h
    src/core/IntendProtocol.cpp
    src/core/IntendRange.h
    src/core/IntendRange.cpp
    src/core/IntendStore.h
    src/core/IntendStore.cpp
    src/core/IntendUploads.h
    src/core/IntendUploads.cpp
    src/core/IntendNet.h
    src/core/IntendNet.cpp
    src/core/QrCodec.h
    src/core/QrCodec.cpp
    src/core/IntendHttpServer.h
    src/core/IntendHttpServer.cpp
    src/core/UpdateService.h
    src/core/UpdateService.cpp
    src/core/MarkdownRenderer.h
    src/core/MarkdownRenderer.cpp
    src/core/WindowFilter.h
    src/core/WindowFilter.cpp
    src/core/AppRegistry.h
    src/core/AppRegistry.cpp
    src/core/WindowTracker.h
    src/core/WindowTracker.cpp
    src/core/Win32Util.h
    src/core/Win32Util.cpp
    src/core/WindowsAutoLock.h
    src/core/WindowsAutoLock.cpp
    src/core/IconProvider.h
    src/core/IconProvider.cpp
    src/shell/HotkeyState.h
    src/shell/HotkeyState.cpp
    src/shell/HotkeyHook.h
    src/shell/HotkeyHook.cpp
    src/shell/NativeTaskbar.h
    src/shell/NativeTaskbar.cpp
    src/shell/AppBar.h
    src/shell/AppBar.cpp
    src/shell/ShellController.h
    src/shell/ShellControllerSupport.h
    src/shell/ShellControllerSupport.cpp
    src/shell/ShellController.cpp
    src/shell/ShellControllerCapture.cpp
    src/shell/ShellControllerOverlays.cpp
    src/shell/ShellControllerPages.cpp
    src/shell/ShellControllerFiles.cpp
    src/shell/ShellControllerState.cpp
    src/shell/ShellControllerTaskbar.cpp
    src/shell/ShellControllerSystem.cpp
    src/shell/ShellControllerClipboard.cpp
)

set(QML_FILES
    qml/Metro.qml
    qml/Expressive.qml
    qml/TenderTheme.qml
    qml/ThemeBridge.qml
    qml/StartScreen.qml
    qml/Charms.qml
    qml/Switcher.qml
    qml/SnapAssistWindow.qml
    qml/Taskbar.qml
    qml/Flyout.qml
    qml/TrayMenu.qml
    qml/NotificationToast.qml
    qml/NotificationCenter.qml
    qml/RunWindow.qml
    qml/ClipboardPanel.qml
    qml/UnlockWindow.qml
    qml/AvatarCropWindow.qml
    qml/StandbyWindow.qml
    qml/CaptureOverlay.qml
    qml/CaptureFrameOverlay.qml
    qml/VoiceHud.qml
    qml/MagnifierOverlay.qml
    qml/FileWindow.qml
    qml/FeelWindow.qml
    qml/DesktopLayer.qml
    qml/FilePickerWindow.qml
    qml/TransferWindow.qml
    qml/DragOverlay.qml
    qml/SnapPreview.qml
    qml/PageWindow.qml
    qml/Gallery.qml
    qml/components/Button.qml
    qml/components/Toggle.qml
    qml/components/SearchBox.qml
    qml/components/ListRow.qml
    qml/components/Dialog.qml
    qml/components/ProgressRing5.qml
    qml/components/ProgressBar.qml
    qml/components/Badge.qml
    qml/components/PageHeader.qml
    qml/components/AppBar.qml
    qml/components/Tile.qml
    qml/components/ScrollBar.qml
    qml/components/ReorderTileGrid.qml
    qml/components/CalendarMonth.qml
    qml/components/InputField.qml
    qml/components/FileBreadcrumb.qml
    qml/components/FileGlyph.qml
    qml/components/FeelIcon.qml
    qml/components/FileCard.qml
    qml/components/DesktopIconCard.qml
    qml/components/FileMenu.qml
    qml/components/FileSubMenu.qml
    qml/components/TransferConflictDialog.qml
    qml/components/TransferErrorDialog.qml
    qml/components/TenderGlyph.qml
    qml/components/FacePreview.qml
    qml/components/WindowSnapDrag.qml
    qml/components/CardHoverTint.qml
    qml/components/StartClockCard.qml
    qml/components/StartRoutineCard.qml
    qml/components/StartWeatherCard.qml
    qml/components/StartStateCard.qml
    qml/components/StartLockCard.qml
    qml/components/StartUsageCard.qml
    qml/components/StartAwayCard.qml
    qml/components/StartHelpCard.qml
    qml/components/FileTitleBar.qml
    qml/components/FileSidebar.qml
    qml/components/FileStatusBar.qml
    qml/components/FileHoverTip.qml
    qml/components/FileSideRow.qml
    qml/components/FilePreviewPane.qml
    qml/components/PreviewToggleButton.qml
    qml/components/PreviewSidebar.qml
    qml/LockOverlay.qml
    qml/LockScreenWindow.qml
    qml/pages/SettingsPage.qml
    qml/pages/SettingsProfilePage.qml
    qml/pages/SettingsAppearancePage.qml
    qml/pages/SettingsNotifyPage.qml
    qml/pages/SettingsHotkeyPage.qml
    qml/pages/SettingsCapturePage.qml
    qml/pages/SettingsDesktopPage.qml
    qml/pages/SettingsFilesPage.qml
    qml/pages/SettingsExtensionsPage.qml
    qml/pages/SettingsAwayPage.qml
    qml/pages/SettingsIntendPage.qml
    qml/pages/SettingsAboutPage.qml
    qml/pages/LockPage.qml
    qml/pages/DynSettingsPage.qml
    qml/pages/UsagePage.qml
    qml/pages/TaskManagerPage.qml
    qml/pages/StateStatsPage.qml
    qml/pages/HelpPage.qml
    qml/pages/AwayPage.qml
    qml/pages/FeelPage.qml
    qml/components/TenderText.qml
    qml/components/StateLayer.qml
    qml/components/SettingRow.qml
    qml/components/SettingSection.qml
    qml/components/SettingsLinkRow.qml
    qml/components/PathRow.qml
    qml/components/Slider.qml
    qml/components/ScrubSlider.qml
    qml/components/Chip.qml
    qml/components/SegmentedControl.qml
    qml/components/Checkbox.qml
    qml/components/RadioButton.qml
    qml/components/Divider.qml
    qml/components/Skeleton.qml
    qml/components/KeyCap.qml
    qml/components/KeyRow.qml
    qml/components/Bullet.qml
    qml/components/InfoCard.qml
    qml/components/EmptyState.qml
    qml/components/Breadcrumb.qml
    qml/components/PillButton.qml
    qml/components/IconButton.qml
    qml/components/TimeWheel.qml
    qml/components/ResizeHandle.qml
    qml/components/GlassPanel.qml
    qml/components/KeyValueRow.qml
    qml/components/ToastCard.qml
    qml/components/WindowResizeFrame.qml
    qml/components/WindowMotion.qml
    qml/components/RevealMotion.qml
    qml/components/PopupSurface.qml
    qml/components/NavButton.qml
    qml/components/MenuItem.qml
    qml/components/Select.qml
    qml/components/Tooltip.qml
    qml/components/ConfirmDialog.qml
    qml/components/Icon.qml
    qml/components/KeyedListSync.qml
    qml/components/HoverReveal.qml
)

set_source_files_properties(qml/Metro.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/Expressive.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/TenderTheme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/components/KeyedListSync.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_executable(Tender WIN32 src/main.cpp assets/tender.rc resources/intend.qrc)
set_source_files_properties(assets/tender.rc PROPERTIES
    COMPILE_FLAGS "/I \"${CMAKE_CURRENT_SOURCE_DIR}/assets\"")
set_target_properties(Tender PROPERTIES OUTPUT_NAME "Tender")
target_include_directories(Tender PRIVATE src third_party/UserChoiceLatestHash)

qt_add_qml_module(Tender
    URI Tender
    VERSION 1.0
    QML_FILES ${QML_FILES}
    SOURCES ${APP_SOURCES}
)

qt_add_resources(Tender "sounds"
    PREFIX "/sounds"
    BASE "assets/sounds"
    FILES
        assets/sounds/reminder.wav
        assets/sounds/transfer.wav
        assets/sounds/capture.wav
        assets/sounds/capture-error.wav
        assets/sounds/battery-low.wav
        assets/sounds/away-message.wav
)

qt_add_resources(Tender "lockbackground"
    PREFIX "/assets"
    BASE "assets"
    FILES
        assets/lock_background.jpg
)

qt_add_resources(Tender "defaultwallpaper"
    PREFIX "/assets"
    BASE "assets"
    FILES
        assets/default_wallpaper.png
)

add_custom_command(TARGET Tender POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/cursors"
        "$<TARGET_FILE_DIR:Tender>/cursors")

set(_winsdk_inc "C:/Program Files (x86)/Windows Kits/10/Include")
if(NOT EXISTS "${_winsdk_inc}")
    set(_winsdk_inc "C:/Program Files/Windows Kits/10/Include")
endif()
if(CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION)
    set(_cppwinrt_inc "${_winsdk_inc}/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/cppwinrt")
    if(EXISTS "${_cppwinrt_inc}")
        target_include_directories(Tender PRIVATE "${_cppwinrt_inc}")
    endif()
endif()
target_compile_definitions(Tender PRIVATE _WIN32_WINNT=0x0A00)
target_include_directories(Tender PRIVATE src "${TENDER_OPENCV_ROOT}/include" "${TENDER_SHERPA_ROOT}/include")
target_link_libraries(Tender PRIVATE
    Qt6::Core Qt6::CorePrivate Qt6::Gui Qt6::Widgets Qt6::Qml Qt6::Quick Qt6::Sql Qt6::Network
    "${TENDER_OPENCV_ROOT}/x64/vc16/lib/opencv_world4100.lib"
    "${TENDER_SHERPA_ROOT}/lib/sherpa-onnx-c-api.lib"
    "${TENDER_SHERPA_ROOT}/lib/onnxruntime.lib"
    dwmapi shell32 ole32 oleaut32 uuid shlwapi user32 gdi32 advapi32 propsys
    runtimeobject windowsapp wlanapi iphlpapi bthprops ws2_32 uiautomationcore wbemuuid psapi
    bcrypt rstrtmgr ntdll gdiplus d3d11 dxgi dcomp crypt32 mfplat mf mfuuid
    mfreadwrite avrt mmdevapi winmm
    powrprof winbio
)
foreach(_sherpa_dll sherpa-onnx-c-api.dll onnxruntime.dll onnxruntime_providers_shared.dll)
    add_custom_command(TARGET Tender POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${TENDER_SHERPA_ROOT}/lib/${_sherpa_dll}"
            "$<TARGET_FILE_DIR:Tender>/${_sherpa_dll}")
endforeach()

# ---- tests ----
option(BUILD_TESTING "Build tests" ON)
if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    qt_add_executable(TenderTests
        tests/test_core.cpp
        resources/intend.qrc
        src/core/Settings.h src/core/Settings.cpp
        src/core/BatteryAlertService.h src/core/BatteryAlertService.cpp
        src/core/VoicePunctuation.h src/core/VoicePunctuation.cpp
        src/core/Win32Util.h src/core/Win32Util.cpp
        src/core/WindowsAutoLock.h src/core/WindowsAutoLock.cpp
        src/core/SearchService.h src/core/SearchService.cpp
        src/core/Pinyin.h src/core/Pinyin.cpp src/core/PinyinData.inc
        src/core/EverythingSearch.h src/core/EverythingSearch.cpp
        src/core/FileListModel.h src/core/FileListModel.cpp
        src/core/FileIconTheme.h src/core/FileIconTheme.cpp
        src/core/FileManagerService.h src/core/FileManagerService.cpp
        src/core/ContextMenuHost.h src/core/ContextMenuHost.cpp
        src/core/FileContextMenuClient.h src/core/FileContextMenuClient.cpp
        src/core/FilePickerService.h src/core/FilePickerService.cpp
        src/core/PickerIpcService.h src/core/PickerIpcService.cpp
        src/core/FileTransferService.h src/core/FileTransferService.cpp
        src/core/FeelService.h src/core/FeelService.cpp
        src/core/FeelStore.h src/core/FeelStore.cpp
        src/core/FeelMediaEngine.h src/core/FeelMediaEngine.cpp
        src/core/FeelLog.h src/core/FeelLog.cpp
        src/core/FeelThumbProvider.h src/core/FeelThumbProvider.cpp
        src/core/CursorService.h src/core/CursorService.cpp
        src/core/MagnifierService.h src/core/MagnifierService.cpp
        src/shell/MagnifierItem.h src/shell/MagnifierItem.cpp
        src/core/FolderAssociation.h src/core/FolderAssociation.cpp
        src/core/ModelDownloader.h src/core/ModelDownloader.cpp
        src/core/MediaAssociation.h src/core/MediaAssociation.cpp
        third_party/UserChoiceLatestHash/HashTables.cpp
        third_party/UserChoiceLatestHash/HashCodec.cpp
        src/core/FileShellWatcher.h src/core/FileShellWatcher.cpp
        src/core/ShellChangeWatcher.h src/core/ShellChangeWatcher.cpp
        src/core/FileDialogWatcher.h src/core/FileDialogWatcher.cpp
        src/core/DesktopShellHost.h src/core/DesktopShellHost.cpp
        src/core/DesktopIconService.h src/core/DesktopIconService.cpp
        src/core/WindowRaise.h src/core/WindowRaise.cpp
        src/core/TrayProbe.h src/core/TrayProbe.cpp
        src/core/WindowFilter.h src/core/WindowFilter.cpp
        src/core/WeatherProtocol.h src/core/WeatherProtocol.cpp
        src/core/StateService.h src/core/StateService.cpp
        src/core/RoutineService.h src/core/RoutineService.cpp
        src/core/LockService.h src/core/LockService.cpp src/core/LockServiceOverlay.cpp src/core/LockServiceAuth.cpp src/core/LockServiceBiometric.cpp src/core/LockServiceIdle.cpp
        src/core/FaceTemplates.h src/core/FaceTemplates.cpp
        src/core/FaceEngine.h src/core/FaceEngine.cpp
        src/core/FaceService.h src/core/FaceService.cpp
        src/core/FingerprintService.h src/core/FingerprintService.cpp
        src/core/LockBackgroundProvider.h src/core/LockBackgroundProvider.cpp
        src/core/ProfileAvatarProvider.h src/core/ProfileAvatarProvider.cpp
        src/core/IdleLockPolicy.h
        src/core/UnlockService.h src/core/UnlockService.cpp
        src/core/UsageService.h src/core/UsageService.cpp
        src/core/IconProvider.h src/core/IconProvider.cpp
        src/core/AppRegistry.h src/core/AppRegistry.cpp
        src/core/RunMatcher.h src/core/RunMatcher.cpp
        src/core/CaptureModel.h src/core/CaptureModel.cpp
        src/core/CaptureWindowList.h src/core/CaptureWindowList.cpp
        src/core/ScreenSnapshot.h src/core/ScreenSnapshot.cpp
        src/core/ScrollCapture.h src/core/ScrollCapture.cpp
        src/core/RecordingRecovery.h src/core/RecordingRecovery.cpp
        src/core/OcrService.h src/core/OcrService.cpp
        src/core/NearbyCrypto.h src/core/NearbyCrypto.cpp
        src/core/NearbyProtocol.h src/core/NearbyProtocol.cpp
        src/core/NearbyStore.h src/core/NearbyStore.cpp
        src/core/NearbyTransport.h src/core/NearbyTransport.cpp
        src/core/NearbySecureChannel.h src/core/NearbySecureChannel.cpp
        src/core/AwayProtocol.h src/core/AwayProtocol.cpp
        src/core/AwayStore.h src/core/AwayStore.cpp
        src/core/AwayBackup.h src/core/AwayBackup.cpp
        src/core/AwayDiscovery.h src/core/AwayDiscovery.cpp
        src/core/AwaySession.h src/core/AwaySession.cpp
        src/core/AwayTools.h src/core/AwayTools.cpp
        src/core/AwayAgent.h src/core/AwayAgent.cpp
        src/core/AwayService.h src/core/AwayService.cpp
        src/core/HotspotController.h src/core/HotspotController.cpp
        src/core/NearbyDiscovery.h src/core/NearbyDiscovery.cpp
        src/core/IntendProtocol.h src/core/IntendProtocol.cpp
        src/core/IntendRange.h src/core/IntendRange.cpp
        src/core/IntendStore.h src/core/IntendStore.cpp
        src/core/IntendUploads.h src/core/IntendUploads.cpp
        src/core/IntendNet.h src/core/IntendNet.cpp
        src/core/QrCodec.h src/core/QrCodec.cpp
        src/core/IntendHttpServer.h src/core/IntendHttpServer.cpp
        src/core/UpdateService.h src/core/UpdateService.cpp
        src/core/MarkdownRenderer.h src/core/MarkdownRenderer.cpp
        src/shell/HotkeyState.h src/shell/HotkeyState.cpp
    )
    target_include_directories(TenderTests PRIVATE src third_party/UserChoiceLatestHash "${TENDER_OPENCV_ROOT}/include")
    if(CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION)
        set(_cppwinrt_inc_tests "${_winsdk_inc}/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/cppwinrt")
        if(EXISTS "${_cppwinrt_inc_tests}")
            target_include_directories(TenderTests PRIVATE "${_cppwinrt_inc_tests}")
        endif()
    endif()
    target_compile_definitions(TenderTests PRIVATE _WIN32_WINNT=0x0A00 TENDER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(TenderTests PRIVATE Qt6::Core Qt6::CorePrivate Qt6::Gui Qt6::Widgets Qt6::Quick Qt6::Sql Qt6::Network Qt6::Test
        "${TENDER_OPENCV_ROOT}/x64/vc16/lib/opencv_world4100.lib"
        bcrypt rstrtmgr ntdll shell32 user32 gdi32 dwmapi ole32 advapi32 propsys uuid uiautomationcore
        windowsapp crypt32 mfplat mf mfuuid powrprof winbio wlanapi iphlpapi bthprops runtimeobject ws2_32)
    add_test(NAME core COMMAND TenderTests)
    set_tests_properties(core PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:C:/Qt/6.8.3/msvc2022_64/bin;PATH=path_list_prepend:${TENDER_OPENCV_ROOT}/x64/vc16/bin")
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME tokens
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_tokens.py)
    endif()
endif()
