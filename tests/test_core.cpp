#include <QtTest>
#include <QStandardPaths>

#include "core/AppRegistry.h"
#include "core/AttentionTracker.h"
#include "core/ConnectivityGlyph.h"
#include "core/EverythingSearch.h"
#include "core/FileListModel.h"
#include "core/FileContextMenuClient.h"
#include "core/FileIconTheme.h"
#include "core/FileManagerService.h"
#include "core/FilePickerService.h"
#include "core/PickerIpcService.h"
#include "core/FileTransferService.h"
#include "core/FeelLog.h"
#include "core/FeelService.h"
#include "core/FeelThumbProvider.h"
#include "core/MediaAssociation.h"
#include "core/ModelDownloader.h"
#include "core/FolderAssociation.h"
#include "core/FileShellWatcher.h"
#include "core/ShellChangeWatcher.h"
#include "core/FileDialogWatcher.h"
#include "core/DesktopIconService.h"
#include "core/DesktopShellHost.h"
#include "core/IconProvider.h"
#include "core/RunMatcher.h"
#include "core/SearchService.h"
#include "core/StateService.h"
#include "core/RoutineService.h"
#include "core/Settings.h"
#include "core/WindowsAutoLock.h"
#include "core/BatteryAlertService.h"
#include "core/TrayProbe.h"
#include "core/FingerprintService.h"
#include "core/IdleLockPolicy.h"
#include "core/LockService.h"
#include "core/ProfileAvatarProvider.h"
#include "core/NearbyCrypto.h"
#include "core/NearbyProtocol.h"
#include "core/NearbyStore.h"
#include "core/NearbyTransport.h"
#include "core/AwayProtocol.h"
#include "core/AwayStore.h"
#include "core/AwayBackup.h"
#include "core/AwayDiscovery.h"
#include "core/AwaySession.h"
#include "core/AwayTools.h"
#include "core/AwayAgent.h"
#include "core/AwayService.h"
#include "core/IntendProtocol.h"
#include "core/IntendRange.h"
#include "core/IntendStore.h"
#include "core/IntendUploads.h"
#include "core/IntendHttpServer.h"
#include "core/IntendNet.h"
#include "core/QrCodec.h"
#include "core/MarkdownRenderer.h"
#include "core/FaceTemplates.h"
#include "core/UnlockService.h"
#include "core/UpdateService.h"
#include "core/UsageService.h"
#include "core/VoicePunctuation.h"
#include "core/CaptureModel.h"
#include "core/CursorService.h"
#include "core/MagnifierService.h"
#include "core/CaptureWindowList.h"
#include "core/CaptureEscape.h"
#include "core/RecordingRecovery.h"
#include "core/OcrService.h"
#include "core/ScreenSnapshot.h"
#include "core/ScrollCapture.h"
#include "core/SelectionGeometry.h"
#include "core/WeatherProtocol.h"
#include "core/WindowFilter.h"
#include "core/Win32Util.h"
#include "shell/HotkeyState.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QSettings>
#include <QSignalSpy>
#include <QProcess>
#include <QEventLoop>

#include <QtCore/private/qzipwriter_p.h>
#include <QCryptographicHash>
#include <QTimer>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <cstring>
#include <QTemporaryDir>
#include <QHostAddress>
#include <QLocalSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QUrl>
#include <QVariantMap>
#include <QElapsedTimer>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace {

struct EnvGuard {
    QByteArray key;
    QByteArray old;
    bool had = false;
    explicit EnvGuard(const char *k)
        : key(k)
    {
        had = qEnvironmentVariableIsSet(k);
        if (had)
            old = qgetenv(k);
    }
    ~EnvGuard()
    {
        if (had)
            qputenv(key.constData(), old);
        else
            qunsetenv(key.constData());
    }
    void set(const QByteArray &value) { qputenv(key.constData(), value); }
};

QVariantMap makeApp(const QString &name, const QString &group)
{
    QVariantMap m;
    m.insert(QStringLiteral("appId"), QStringLiteral("id:") + name);
    m.insert(QStringLiteral("name"), name);
    m.insert(QStringLiteral("group"), group);
    m.insert(QStringLiteral("iconKey"), QStringLiteral("i1"));
    m.insert(QStringLiteral("kind"), QStringLiteral("lnk"));
    return m;
}

QVariantList namesOf(const QVariantList &apps)
{
    QVariantList out;
    for (const QVariant &v : apps)
        out.push_back(v.toMap().value(QStringLiteral("name")));
    return out;
}

bool writeTestFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(data) == data.size();
}

std::wstring testLongWinPath(const QString &path)
{
    const QString native = QDir::toNativeSeparators(path);
    if (native.startsWith(QStringLiteral("\\\\?\\")))
        return native.toStdWString();
    if (native.startsWith(QStringLiteral("\\\\")))
        return (QStringLiteral("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
    if (native.size() >= 2 && native.at(0).isLetter() && native.at(1) == QLatin1Char(':'))
        return (QStringLiteral("\\\\?\\") + native).toStdWString();
    return native.toStdWString();
}

void removeTestLongTree(const QString &path)
{
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    const std::wstring w = testLongWinPath(path);
    if (!GetFileAttributesExW(w.c_str(), GetFileExInfoStandard, &fad))
        return;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        WIN32_FIND_DATAW fd{};
        std::wstring pattern = w;
        if (!pattern.empty() && pattern.back() != L'\\')
            pattern.push_back(L'\\');
        pattern.push_back(L'*');
        HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                const QString name = QString::fromWCharArray(fd.cFileName);
                if (name == QStringLiteral(".") || name == QStringLiteral(".."))
                    continue;
                removeTestLongTree(QDir::toNativeSeparators(path) + QLatin1Char('\\') + name);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        RemoveDirectoryW(w.c_str());
    } else {
        DeleteFileW(w.c_str());
    }
}

bool sendToRecycleBin(const QString &path)
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool ok = false;
    IFileOperation *op = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL,
                                   IID_PPV_ARGS(&op)))
        && op) {
        op->SetOperationFlags(FOF_ALLOWUNDO | 0x00080000 /* FOFX_RECYCLEONDELETE */
                              | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT);
        IShellItem *item = nullptr;
        const std::wstring w = QDir::toNativeSeparators(path).toStdWString();
        if (SUCCEEDED(SHCreateItemFromParsingName(w.c_str(), nullptr, IID_PPV_ARGS(&item)))
            && item) {
            if (SUCCEEDED(op->DeleteItem(item, nullptr))
                && SUCCEEDED(op->PerformOperations())) {
                BOOL aborted = FALSE;
                op->GetAnyOperationsAborted(&aborted);
                ok = !aborted;
            }
            item->Release();
        }
        op->Release();
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    return ok;
}

QString findRecyclePathByName(const QString &name)
{
    QString err;
    const QVector<FileEntry> entries =
        FileManagerService::scanDirectoryEntries(QStringLiteral("shell:RecycleBinFolder"), true,
                                                 &err);
    for (const FileEntry &e : entries) {
        if (e.name == name)
            return e.path;
    }
    return {};
}

} // namespace

class TestCore : public QObject
{
    Q_OBJECT

private slots:
    void settingsDefaultsAndPersistence();
    void windowsAutoLockSettingsAndRead();
    void searchRanking();
    void searchPinyin();
    void searchCorrection();
    void everythingSearchPacketAndParse();
    void everythingSearchRanking();
    void windowFilter();
    void hotkeyWinTap();
    void hotkeyWinComboForwards();
    void hotkeyShowDesktop();
    void hotkeyWinCharms();
    void hotkeyWinSettings();
    void hotkeyWinN();
    void hotkeyWinCharmsRetriggersAfterRelease();
    void hotkeyWinRRetriggersAfterRelease();
    void hotkeyWinR();
    void hotkeyCtrlShiftEsc();
    void hotkeyWinT();
    void runMatcherFuzzy();
    void hotkeyWinTabEnabledAndDisabled();
    void hotkeyAltTab();
    void hotkeyAltComboForwards();
    void hotkeyWinAutoRepeatKeepsInjection();
    void hotkeyAltAutoRepeatKeepsInjection();
    void hotkeyResetReleasesSynthesizedKeys();
    void hotkeyWinUpBeforeKeyUpKeepsSwallow();
    void hotkeyDisabledPassThrough();
    void hotkeyMediaKeys();
    void hotkeyWinE();
    void hotkeyWinV();
    void hotkeyCtrlAlwaysPassThrough();
    void hotkeyResetClearsAllLatches();
    void hotkeyReconcileStuckModifiers();
    void hotkeyExtendedKeyClassification();
    void hotkeyWinArrowSnapForFileWindow();
    void fileListModelAndFormatting();
    void fileListModelSearchFilter();
    void fileIconThemeAndDropFiles();
    void fileManagerPathUtils();
    void winUtilShortcutTarget();
    void desktopDirShortcutDropTarget();
    void desktopRenameRefreshesItems();
    void appRegistryLockTargetPath();
    void fileManagerRecycleProbe();
    void fileManagerServiceSortingSidebarAndMenus();
    void fileManagerSearchFilter();
    void fileManagerHiddenIconAndAdminRun();
    void fileManagerOpenWithAndIconPicker();
    void filePickerFiltersAndProbe();
    void filePickerServiceSelectionAndAccept();
    void pickerOpenWithHistory();
    void filePickerApiGeneralization();
    void pickerAutoRefreshSelectionSizeAndOps();
    void pickerIpcProtocolAndService();
    void transferRulesConflictAndNames();
    void transferConflictProbe();
    void transferProbeScripted();
    void transferServiceQueueConflictAndUnlock();
    void fileManagerF5Actions();
    void fileManagerAutoRefresh();
    void fileManagerPathPrefixHelpers();
    void fileManagerPathFollowingAndNoHandleLock();
    void fileManagerUpRevealsChildAndWinRarNaming();
    void shellChangeWatcherNotificationParsing();
    void fileContextMenuClientParsingAndFallback();
    void folderAssociationApplyReconcileRestore();
    void fileShellWatcherHelpersAndSuppression();
    void fileDialogWatcherHelpers();
    void transferCopySameDirAndRestoreTask();
    void recycleBinRestorePermanentDeleteAndDrop();
    void fileContextMenuDuplicateFilter();
    void fileManagerStatusSidebarAndVideo();
    void fileManagerPreviewSidebar();
    void fileManagerUndoStackAndPlan();
    void fileManagerUndoRecycleDelete();
    void fileTransferUndoCompletion();
    void transferCancelFeedbackAndRollback();
    void desktopIconLayoutAndPersistence();
    void desktopPagingNewItemDoesNotStealSlot();
    void trayProbeHelpers();
    void weatherCityMapping();
    void weatherWlocProtocol();
    void stateServiceValidationOrderingAndMigration();
    void routineServiceRecurrenceCompletionAndSnooze();
    void iconStoreBoundsMemoryWithLru();
    void lockCryptoAndMatching();
    void lockServiceSetupRulesAndPersistence();
    void lockServiceProfileNameAndAvatar();
    void lockServiceAvatarCrop();
    void faceTemplatesAndLockPersistence();
    void lockFingerprintSettingsAndIdleDefaults();
    void lockIdleGuardAndResetSemantics();
    void idleLockDecisionPolicy();
    void lockIdleStandbyCoverSuppressesInput();
    void fingerprintAvailabilityStateMapping();
    void hotkeyLockedSwallowsSystemKeysKeepsPin();
    void hotkeyLockScreenShortcut();
    void unlockValidationAndSyncOps();
    void unlockScanFindsChildHandleHolder();
    void unlockScanFindsWorkingDirHolder();
    void updateVersionAndReleaseParsing();
    void updateApplyCopiesTreeAndVerifies();
    void updateApplyRollsBackOnFailure();
    void updateApplyStopsSlowOldProcess();
    void updateDownloadResumesAfterMidstreamDisconnect();
    void transferProgressTotals();
    void transferKeepFinishedRetainsResults();
    void transferLaneClassificationAndReordering();
    void transferDualLaneParallelAndOverlap();
    void transferLongPathCopy();
    void transferPromptSerializationAndCancelAll();
    void usageTrackerSegmentsAndMidnight();
    void usageTrackerPauseAndFlush();
    void usageServiceIdlePauseState();
    void usageStoreQueriesAndLegacyImport();
    void connectivityGlyph();
    void attentionTrackerShellMessages();
    void hotkeyCapturePrtsc();
    void settingsCaptureDefaultsAndPersistence();
    void hotkeyVoiceWinH();
    void voicePunctuationRules();
    void modelDownloaderDirectArchiveAndCatalog();
    void settingsVoiceDefaultsAndPersistence();
    void captureModelUndoEraseAndRender();
    void captureWindowFilterPredicate();
    void screenSnapshotMapping();
    void ocrJoinLines();
    void selectionGeometryMoveResize();
    void captureModelTextEditMoveAndBatch();
    void captureEscapeLayering();
    void recordingRecoveryOrphans();
    void scrollCaptureStitchAndBands();
    void nearbyCryptoPrimitives();
    void nearbyProtocolFramesAndNames();
    void nearbyStoreIdentityTrustAndPersistence();
    void nearbyTransportHandshakeAndLoopback();
    void nearbyTransportRejectConflictAndMultiFile();
    void awayProtocolEnvelopeAndAntiPingPong();
    void awayStorePersistenceKeyAndSummary();
    void awayBackupManifestAndCleanup();
    void awayDiscoveryProtocolAndUdpLoopback();
    void awaySessionLoopbackTransfer();
    void awaySessionUntrustedAndResume();
    void awaySessionExpectedPeerRateLimitAndReject();
    void awayChatLoopback();
    void awayChatStreamLoopback();
    void awayFileTransferMessages();
    void awayToolsPathAndReadWrite();
    void awayToolsMoveCopyRenameDelete();
    void awayToolsSearchAndErrors();
    void awayAgentToolLoopAndLimits();
    void awayAgentHttpClientAndErrors();
    void awayAgentStreamingSseAndSnapshots();
    void awayAgentSummaryAndRequester();
    void awayAgentBadAgentLoopback();
    void intendRangeParse();
    void intendQrCodec();
    void intendHttpBasics();
    void intendAuthTokenAndRevoke();
    void intendUploadWindows();
    void intendDownloadDirect();
    void intendTickets();
    void intendMessagesAndCourierParity();
    void intendEventsTape();
    void intendRequestsRelay();
    void intendSessionManage();
    void intendFsList();
    void intendLockBridge();
    void markdownRendererBasics();
    void hotkeyWinComboConsumedByWheel();
    void feelServiceMediaKindsAndSort();
    void feelServiceOpenQueueAndViewState();
    void feelShortcutsRegistryAndConflict();
    void feelShortcutSpecialKeys();
    void feelSettingsDefaultsAndPersistence();
    void feelMediaEngineSwitchProbe();
    void feelMediaPreviewProbe();
    void feelOcrProbe();
    void feelVirtualKeyMapping();
    void feelLogRotationAndPrune();
    void feelThumbProviderLru();
    void feelLegacyFeelConfigMigration();
    void feelRenameReleasesMediaHandle();
    void feelPauseWhenWindowHidden();
    void feelRotationFollowsContentAcrossMove();
    void mediaAssociationApplyRestore();
    void cursorStateMapping();
    void cursorSettingsAndProbe();
    void magnifierHotkeyPeek();
    void magnifierSettingsAndGeometry();
    void batteryAlertSettingsAndState();
};

namespace {

void appendU32(QByteArray &buffer, quint32 value)
{
    char raw[4];
    std::memcpy(raw, &value, sizeof(value));
    buffer.append(raw, sizeof(raw));
}

void appendU32At(QByteArray &buffer, int offset, quint32 value)
{
    std::memcpy(buffer.data() + offset, &value, sizeof(value));
}

void appendIpcString(QByteArray &buffer, const QString &text)
{
    appendU32(buffer, quint32(text.size()));
    buffer.append(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
    buffer.append('\0');
    buffer.append('\0');
}

quint32 readU32At(const QByteArray &buffer, int offset)
{
    quint32 value = 0;
    std::memcpy(&value, buffer.constData() + offset, sizeof(value));
    return value;
}

QByteArray makeList2Reply(const QVector<QPair<quint32, QPair<QString, QString>>> &items)
{
    QByteArray buffer;
    appendU32(buffer, quint32(items.size())); // totitems
    appendU32(buffer, quint32(items.size())); // numitems
    appendU32(buffer, 0);                     // offset
    appendU32(buffer, 3);                     // request_flags: name | path
    appendU32(buffer, 1);                     // sort_type: name ascending
    const int itemsOffset = buffer.size();
    for (int i = 0; i < items.size(); ++i)
        buffer.append(QByteArray(8, '\0'));
    for (int i = 0; i < items.size(); ++i) {
        const int itemOffset = itemsOffset + i * 8;
        appendU32At(buffer, itemOffset, items.at(i).first);
        appendU32At(buffer, itemOffset + 4, quint32(buffer.size()));
        appendIpcString(buffer, items.at(i).second.first);
        appendIpcString(buffer, items.at(i).second.second);
    }
    return buffer;
}

class FakeFolderRegistry : public FolderRegistry
{
public:
    struct Value {
        QString data;
        bool expand = false;
    };
    QHash<QString, QHash<QString, Value>> hkcu;
    QHash<QString, QHash<QString, Value>> hklm;
    bool failWrites = false;

    bool keyExists(const QString &subKey) const override { return hkcu.contains(subKey); }

    bool readString(const QString &subKey, const QString &name, QString *value,
                    bool *isExpand = nullptr) const override
    {
        const auto keyIt = hkcu.constFind(subKey);
        if (keyIt == hkcu.constEnd())
            return false;
        const auto valueIt = keyIt->constFind(name);
        if (valueIt == keyIt->constEnd())
            return false;
        if (value)
            *value = valueIt->data;
        if (isExpand)
            *isExpand = valueIt->expand;
        return true;
    }

    bool writeString(const QString &subKey, const QString &name, const QString &value,
                     bool expand = false) override
    {
        if (failWrites)
            return false;
        hkcu[subKey][name] = Value{value, expand};
        return true;
    }

    bool deleteValue(const QString &subKey, const QString &name) override
    {
        if (failWrites)
            return false;
        auto it = hkcu.find(subKey);
        if (it != hkcu.end())
            it->remove(name);
        return true;
    }

    bool deleteTree(const QString &subKey) override
    {
        if (failWrites)
            return false;
        const QString prefix = subKey + QLatin1Char('\\');
        for (auto it = hkcu.begin(); it != hkcu.end();) {
            if (it.key().compare(subKey, Qt::CaseInsensitive) == 0
                || it.key().startsWith(prefix, Qt::CaseInsensitive))
                it = hkcu.erase(it);
            else
                ++it;
        }
        return true;
    }

    bool readMergedString(const QString &subKey, const QString &name,
                          QString *value) const override
    {
        auto read = [&](const QHash<QString, QHash<QString, Value>> &tree) -> bool {
            const auto keyIt = tree.constFind(subKey);
            if (keyIt == tree.constEnd())
                return false;
            const auto valueIt = keyIt->constFind(name);
            if (valueIt == keyIt->constEnd())
                return false;
            if (value)
                *value = valueIt->data;
            return true;
        };
        return read(hkcu) || read(hklm);
    }
};

} // namespace

void TestCore::everythingSearchPacketAndParse()
{
    const QString query = QStringLiteral("测试 report");
    const QByteArray packet = EverythingSearch::buildQueryPacket(0x1234, 0x5678, query, 80);
    QCOMPARE(packet.size(), 28 + (query.size() + 1) * 2);
    QCOMPARE(readU32At(packet, 0), quint32(0x1234));
    QCOMPARE(readU32At(packet, 4), quint32(0x5678));
    QCOMPARE(readU32At(packet, 8), quint32(0));
    QCOMPARE(readU32At(packet, 12), quint32(0));
    QCOMPARE(readU32At(packet, 16), quint32(80));
    QCOMPARE(readU32At(packet, 20), quint32(3)); // name | path
    QCOMPARE(readU32At(packet, 24), quint32(1));  // name ascending
    const auto *text = reinterpret_cast<const char16_t *>(packet.constData() + 28);
    QCOMPARE(QString::fromUtf16(text, query.size()), query);
    QCOMPARE(packet.at(28 + query.size() * 2), '\0');
    QCOMPARE(packet.at(28 + query.size() * 2 + 1), '\0');

    const QByteArray reply = makeList2Reply({
        {1u, {QStringLiteral("项目"), QStringLiteral("C:\\Users\\37549\\Desktop")}},
        {0u, {QStringLiteral("报告.docx"), QStringLiteral("C:\\Users\\37549\\Desktop\\项目")}},
    });
    const QVector<FileSearchEntry> entries = EverythingSearch::parseList2(reply);
    QCOMPARE(entries.size(), 2);
    QVERIFY(entries.at(0).isDir);
    QCOMPARE(entries.at(0).name, QStringLiteral("项目"));
    QCOMPARE(entries.at(0).parent, QStringLiteral("C:\\Users\\37549\\Desktop"));
    QCOMPARE(entries.at(0).fullPath, QStringLiteral("C:\\Users\\37549\\Desktop\\项目"));
    QVERIFY(!entries.at(1).isDir);
    QCOMPARE(entries.at(1).name, QStringLiteral("报告.docx"));
    QCOMPARE(entries.at(1).fullPath, QStringLiteral("C:\\Users\\37549\\Desktop\\项目\\报告.docx"));

    QVERIFY(EverythingSearch::parseList2(QByteArray("short")).isEmpty());
    QVERIFY(EverythingSearch::parseList2(reply.left(reply.size() - 4)).size() <= 2);
    QVERIFY(EverythingSearch::parseList2(reply.left(24)).isEmpty());
}

void TestCore::everythingSearchRanking()
{
    auto entry = [](const QString &name, const QString &parent, bool isDir) {
        FileSearchEntry e;
        e.name = name;
        e.parent = parent;
        e.fullPath = parent + QLatin1Char('\\') + name;
        e.isDir = isDir;
        return e;
    };
    const QVector<FileSearchEntry> entries = {
        entry(QStringLiteral("myreport.txt"), QStringLiteral("C:\\a"), false),
        entry(QStringLiteral("report.txt"), QStringLiteral("C:\\a"), false),
        entry(QStringLiteral("report"), QStringLiteral("C:\\a"), true),
        entry(QStringLiteral("report-archive"), QStringLiteral("C:\\a"), true),
        entry(QStringLiteral("unrelated.txt"), QStringLiteral("C:\\a"), false),
    };
    const QVector<FileSearchEntry> ranked =
        EverythingSearch::rankResults(entries, QStringLiteral("report"), 0);
    QCOMPARE(ranked.size(), 5);
    QCOMPARE(ranked.at(0).name, QStringLiteral("report"));
    QVERIFY(ranked.at(0).isDir);
    QCOMPARE(ranked.at(1).name, QStringLiteral("report.txt"));
    QCOMPARE(ranked.at(2).name, QStringLiteral("report-archive"));
    QCOMPARE(ranked.at(3).name, QStringLiteral("myreport.txt"));
    QCOMPARE(ranked.at(4).name, QStringLiteral("unrelated.txt"));

    const QVector<FileSearchEntry> limited =
        EverythingSearch::rankResults(entries, QStringLiteral("report"), 2);
    QCOMPARE(limited.size(), 2);
    QCOMPARE(limited.at(0).name, QStringLiteral("report"));
}

void TestCore::settingsDefaultsAndPersistence()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());

    {
        Settings s;
        QCOMPARE(s.accent(), QStringLiteral("violet"));
        QCOMPARE(s.hotkeyStart(), QStringLiteral("win"));
        QCOMPARE(s.hotkeyCharms(), QStringLiteral("win+c"));
        QCOMPARE(s.hotkeySettings(), QStringLiteral("win+s"));
        QCOMPARE(s.hotkeyNotifications(), QStringLiteral("win+n"));
        QCOMPARE(s.hotkeyTaskMgr(), QStringLiteral("win+t"));
        QCOMPARE(s.hotkeyExplorer(), QStringLiteral("win+e"));
        QCOMPARE(s.fileManagerLastPath(), QString());
        QCOMPARE(s.fileManagerWindowGeometry(), QString());
        QCOMPARE(s.fileManagerQuickAccess(), QStringList());
        QVERIFY(!s.hasFileManagerQuickAccess());
        QCOMPARE(s.fileManagerFrequent(), QStringList());
        QCOMPARE(s.fileManagerSortKey(), QStringLiteral("modified"));
        QCOMPARE(s.fileManagerSortDescending(), true);
        QCOMPARE(s.fileManagerShowHidden(), false);
        QCOMPARE(s.fileManagerCustomIcons(), QStringList());
        QCOMPARE(s.fileManagerAdminRun(), QStringList());
        QCOMPARE(s.mediaKeysEnabled(), true);
        QCOMPARE(s.takeoverFileDialogs(), false);
        QCOMPARE(s.taskbarMode(), QStringLiteral("metro"));
        QCOMPARE(s.closeOnLaunch(), true);
        QCOMPARE(s.switcherAltTab(), true);
        QCOMPARE(s.switcherWinTab(), true);
        QCOMPARE(s.switcherThumbnails(), true);
        QCOMPARE(s.autostart(), true);
        QCOMPARE(s.usageEnabled(), true);
        QCOMPARE(s.startCardLayout(),
                 (QStringList{QStringLiteral("clock:0:0"), QStringLiteral("weather:264:0"),
                              QStringLiteral("usage:590:0"), QStringLiteral("lock:869:0"),
                              QStringLiteral("reminder:0:264"), QStringLiteral("state:264:264"),
                              QStringLiteral("away:516:264"), QStringLiteral("help:800:264")}));
        QCOMPARE(s.startAppOrder(), QStringList());
        QCOMPARE(s.nearbyDeviceName(), QStringLiteral("Blinvo"));
        const QStringList pinnedDefaults = s.pinnedAppIds();
        QCOMPARE(pinnedDefaults.size(), 2);
        QVERIFY(pinnedDefaults.at(0).endsWith(QStringLiteral("Breezer.lnk")));
        QVERIFY(pinnedDefaults.at(1).endsWith(QStringLiteral("Microsoft Edge.lnk")));
        const QStringList startPinnedDefaults = s.startPinnedAppIds();
        QCOMPARE(startPinnedDefaults.size(), 4);
        QVERIFY(startPinnedDefaults.at(0).endsWith(QStringLiteral("Word.lnk")));
        QVERIFY(startPinnedDefaults.at(3).endsWith(QStringLiteral("Hermes.lnk")));
        QCOMPARE(s.startCardOrder(), (QStringList{QStringLiteral("clock"),
                                                  QStringLiteral("weather"),
                                                  QStringLiteral("state"),
                                                  QStringLiteral("reminder"),
                                                  QStringLiteral("lock"),
                                                  QStringLiteral("usage"),
                                                  QStringLiteral("away"),
                                                  QStringLiteral("help")}));
        QCOMPARE(s.trayOrder(), (QStringList{QStringLiteral("volume"),
                                             QStringLiteral("brightness"),
                                             QStringLiteral("connectivity"),
                                             QStringLiteral("battery")}));

        s.setAccent(QStringLiteral("teal"));
        s.setReducedMotion(true);
        s.setTaskbarMode(QStringLiteral("native"));
        s.setTaskbarMode(QStringLiteral("bogus"));
        s.setHotkeyStart(QStringLiteral("off"));
        s.setHotkeySettings(QStringLiteral("off"));
        s.setHotkeyNotifications(QStringLiteral("off"));
        s.setHotkeyTaskMgr(QStringLiteral("off"));
        s.setHotkeyExplorer(QStringLiteral("off"));
        s.setFileManagerLastPath(QStringLiteral("C:\\Users"));
        s.setFileManagerWindowGeometry(QStringLiteral("10,20,1120,720"));
        s.setFileManagerQuickAccess({QStringLiteral("C:\\Users"), QStringLiteral("C:\\Windows")});
        s.setFileManagerFrequent({QStringLiteral("3\tC:\\Users")});
        s.setFileManagerSortKey(QStringLiteral("created"));
        s.setFileManagerSortDescending(true);
        s.setFileManagerShowHidden(true);
        s.setFileManagerCustomIcons({QStringLiteral("C:\\note.txt\timage")});
        s.setFileManagerAdminRun({QStringLiteral("C:\\tool.exe")});
        s.setSwitcherThumbnails(false);
        s.setPinnedAppIds({QStringLiteral("taskbar:1")});
        s.setStartPinnedAppIds({QStringLiteral("start:1"), QStringLiteral("start:2")});
        QCOMPARE(s.awayEnabled(), true);
        QCOMPARE(s.awayApiUrl(), QStringLiteral("https://api.deepseek.com/chat/completions"));
        QCOMPARE(s.awayModel(), QStringLiteral("deepseek-flash"));
        QCOMPARE(s.awayBackupBeforeWrite(), true);
        QCOMPARE(s.awayHotspotFallback(), true);
        QCOMPARE(s.awayReceiveDir(), QString());
        QCOMPARE(s.awayLastPeerId(), QString());

        s.setStartCardOrder({QStringLiteral("state"), QStringLiteral("weather")});
        s.setStartCardLayout({QStringLiteral("clock:0:0"), QStringLiteral("usage:100:200"),
                              QStringLiteral("away:30:40"),
                              QStringLiteral("bogus:1:2"), QStringLiteral("clock:5:5"),
                              QStringLiteral("weather:10")});
        QCOMPARE(s.startCardLayout(), (QStringList{QStringLiteral("clock:0:0"),
                                                   QStringLiteral("usage:100:200"),
                                                   QStringLiteral("away:30:40")}));
        s.setAwayEnabled(true);
        s.setAwayApiUrl(QStringLiteral("  http://127.0.0.1:8080/v1/chat/completions  "));
        s.setAwayModel(QStringLiteral("  demo-model  "));
        s.setAwayBackupBeforeWrite(false);
        s.setAwayHotspotFallback(true);
        s.setAwayReceiveDir(QStringLiteral("  C:\\AwayIn  "));
        s.setAwayLastPeerId(QStringLiteral("  peer-1  "));
        s.setStartAppOrder({QStringLiteral("b"), QStringLiteral("a"),
                            QStringLiteral("b"), QStringLiteral(" ")});
        QCOMPARE(s.startAppOrder(), (QStringList{QStringLiteral("b"), QStringLiteral("a")}));
        s.setTrayOrder({QStringLiteral("battery"), QStringLiteral("bogus"),
                        QStringLiteral("volume"), QStringLiteral("battery")});
        QCOMPARE(s.trayOrder(), (QStringList{QStringLiteral("battery"),
                                             QStringLiteral("volume"),
                                             QStringLiteral("brightness"),
                                             QStringLiteral("connectivity")}));
        s.setUsageEnabled(false);
        QCOMPARE(s.startCardOrder(), (QStringList{QStringLiteral("state"),
                                                  QStringLiteral("weather"),
                                                  QStringLiteral("clock"),
                                                  QStringLiteral("reminder"),
                                                  QStringLiteral("lock"),
                                                  QStringLiteral("usage"),
                                                  QStringLiteral("away"),
                                                  QStringLiteral("help")}));
    }
    {
        Settings s2;
        QCOMPARE(s2.accent(), QStringLiteral("teal"));
        QCOMPARE(s2.reducedMotion(), true);
        QCOMPARE(s2.taskbarMode(), QStringLiteral("native"));
        QCOMPARE(s2.hotkeyStart(), QStringLiteral("off"));
        QCOMPARE(s2.hotkeySettings(), QStringLiteral("off"));
        QCOMPARE(s2.hotkeyNotifications(), QStringLiteral("off"));
        QCOMPARE(s2.hotkeyTaskMgr(), QStringLiteral("off"));
        QCOMPARE(s2.hotkeyExplorer(), QStringLiteral("off"));
        QCOMPARE(s2.fileManagerLastPath(), QStringLiteral("C:\\Users"));
        QCOMPARE(s2.fileManagerWindowGeometry(), QStringLiteral("10,20,1120,720"));
        QCOMPARE(s2.fileManagerQuickAccess(), (QStringList{QStringLiteral("C:\\Users"), QStringLiteral("C:\\Windows")}));
        QCOMPARE(s2.fileManagerFrequent(), (QStringList{QStringLiteral("3\tC:\\Users")}));
        QCOMPARE(s2.fileManagerSortKey(), QStringLiteral("created"));
        QCOMPARE(s2.fileManagerSortDescending(), true);
        QCOMPARE(s2.fileManagerShowHidden(), true);
        QCOMPARE(s2.fileManagerCustomIcons(), (QStringList{QStringLiteral("C:\\note.txt\timage")}));
        QCOMPARE(s2.fileManagerAdminRun(), (QStringList{QStringLiteral("C:\\tool.exe")}));
        QCOMPARE(s2.switcherThumbnails(), false);
        QCOMPARE(s2.pinnedAppIds(), (QStringList{QStringLiteral("taskbar:1")}));
        QCOMPARE(s2.startPinnedAppIds(),
                 (QStringList{QStringLiteral("start:1"), QStringLiteral("start:2")}));
        QCOMPARE(s2.usageEnabled(), false);
        QCOMPARE(s2.awayEnabled(), true);
        QCOMPARE(s2.awayApiUrl(), QStringLiteral("http://127.0.0.1:8080/v1/chat/completions"));
        QCOMPARE(s2.awayModel(), QStringLiteral("demo-model"));
        QCOMPARE(s2.awayBackupBeforeWrite(), false);
        QCOMPARE(s2.awayHotspotFallback(), true);
        QCOMPARE(s2.awayReceiveDir(), QStringLiteral("C:\\AwayIn"));
        QCOMPARE(s2.awayLastPeerId(), QStringLiteral("peer-1"));
        QCOMPARE(s2.startCardLayout(), (QStringList{QStringLiteral("clock:0:0"),
                                                    QStringLiteral("usage:100:200"),
                                                    QStringLiteral("away:30:40")}));
        QCOMPARE(s2.startAppOrder(), (QStringList{QStringLiteral("b"), QStringLiteral("a")}));
        QCOMPARE(s2.trayOrder(), (QStringList{QStringLiteral("battery"),
                                              QStringLiteral("volume"),
                                              QStringLiteral("brightness"),
                                              QStringLiteral("connectivity")}));
        QCOMPARE(s2.startCardOrder(), (QStringList{QStringLiteral("state"),
                                                   QStringLiteral("weather"),
                                                   QStringLiteral("clock"),
                                                   QStringLiteral("reminder"),
                                                   QStringLiteral("lock"),
                                                   QStringLiteral("usage"),
                                                   QStringLiteral("away"),
                                                   QStringLiteral("help")}));
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::searchRanking()
{
    QVariantList apps{
        makeApp(QStringLiteral("Visual Studio Code"), QStringLiteral("开发")),
        makeApp(QStringLiteral("Codex"), QStringLiteral("开发")),
        makeApp(QStringLiteral("微信"), QStringLiteral("社交")),
        makeApp(QStringLiteral("计算器"), QStringLiteral("系统")),
    };

    QVERIFY(SearchService::search(apps, QStringLiteral("  ")).isEmpty());

    const QVariantList code = SearchService::search(apps, QStringLiteral("code"));
    QCOMPARE(namesOf(code), (QVariantList{QStringLiteral("Codex"), QStringLiteral("Visual Studio Code")}));

    const QVariantList wechat = SearchService::search(apps, QStringLiteral("微信"));
    QCOMPARE(wechat.size(), 1);
    QCOMPARE(wechat.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("微信"));

    const QVariantList group = SearchService::search(apps, QStringLiteral("开发"));
    QCOMPARE(group.size(), 2);

    QVERIFY(SearchService::search(apps, QStringLiteral("zzz")).isEmpty());

    QCOMPARE(SearchService::score(QStringLiteral("Calculator"), QStringLiteral("系统"), QStringLiteral("calc")), 0);
    QCOMPARE(SearchService::score(QStringLiteral("My Calculator"), QStringLiteral("系统"), QStringLiteral("calc")), 1);
    QCOMPARE(SearchService::score(QStringLiteral("Supercalculator"), QStringLiteral("系统"), QStringLiteral("calc")), 2);
    QCOMPARE(SearchService::score(QStringLiteral("Foo"), QStringLiteral("系统工具"), QStringLiteral("工具")), 3);
}

void TestCore::searchPinyin()
{
    QVariantList apps{
        makeApp(QStringLiteral("相机"), QStringLiteral("系统")),
        makeApp(QStringLiteral("音乐"), QStringLiteral("影音")),
        makeApp(QStringLiteral("计算器"), QStringLiteral("系统")),
        makeApp(QStringLiteral("微信"), QStringLiteral("社交")),
    };

    auto firstName = [&apps](const QString &query) {
        const QVariantList hits = SearchService::search(apps, query);
        return hits.isEmpty() ? QString()
                              : hits.first().toMap().value(QStringLiteral("name")).toString();
    };

    // Forgot to switch IME: full pinyin, partial syllable, initials, spaced input.
    QCOMPARE(firstName(QStringLiteral("xiangji")), QStringLiteral("相机"));
    QCOMPARE(firstName(QStringLiteral("xiangj")), QStringLiteral("相机"));
    QCOMPARE(firstName(QStringLiteral("XiangJi")), QStringLiteral("相机"));
    QCOMPARE(firstName(QStringLiteral("xj")), QStringLiteral("相机"));
    QCOMPARE(firstName(QStringLiteral("xiang ji")), QStringLiteral("相机"));
    // Polyphonic 乐 (le/yue): 音乐 must match yinyue, not only yinle.
    QCOMPARE(firstName(QStringLiteral("yinyue")), QStringLiteral("音乐"));
    // Substring after a later syllable.
    QCOMPARE(firstName(QStringLiteral("suanqi")), QStringLiteral("计算器"));
    QCOMPARE(firstName(QStringLiteral("weixin")), QStringLiteral("微信"));
    QCOMPARE(firstName(QStringLiteral("wx")), QStringLiteral("微信"));

    // Chinese input still matches as before.
    QCOMPARE(firstName(QStringLiteral("相机")), QStringLiteral("相机"));
    QVERIFY(SearchService::search(apps, QStringLiteral("zzz")).isEmpty());

    QCOMPARE(SearchService::score(QStringLiteral("相机"), QStringLiteral("系统"), QStringLiteral("xiangji")), 4);
    QCOMPARE(SearchService::score(QStringLiteral("相机"), QStringLiteral("系统"), QStringLiteral("xj")), 5);
    QCOMPARE(SearchService::score(QStringLiteral("相机"), QStringLiteral("系统"), QStringLiteral("angji")), 6);
    QCOMPARE(SearchService::score(QStringLiteral("Foo"), QStringLiteral("系统"), QStringLiteral("xitong")), 7);
    // Non-ASCII queries never take the pinyin path.
    QCOMPARE(SearchService::score(QStringLiteral("相机"), QStringLiteral("系统"), QStringLiteral("相机x")), -1);
}

void TestCore::searchCorrection()
{
    QVariantList apps{
        makeApp(QStringLiteral("相机"), QStringLiteral("系统")),
        makeApp(QStringLiteral("微信"), QStringLiteral("社交")),
        makeApp(QStringLiteral("Microsoft Edge"), QStringLiteral("浏览器")),
        makeApp(QStringLiteral("PowerPoint"), QStringLiteral("办公")),
        makeApp(QStringLiteral("计算器"), QStringLiteral("系统")),
    };
    auto firstName = [&apps](const QString &query) {
        const QVariantList hits = SearchService::search(apps, query);
        return hits.isEmpty() ? QString()
                              : hits.first().toMap().value(QStringLiteral("name")).toString();
    };

    // Pinyin typos (adjacent transposition / extra letter).
    QCOMPARE(firstName(QStringLiteral("xiangjii")), QStringLiteral("相机"));
    QCOMPARE(firstName(QStringLiteral("weixni")), QStringLiteral("微信"));
    // Latin token typo and missing letter.
    QCOMPARE(firstName(QStringLiteral("edeg")), QStringLiteral("Microsoft Edge"));
    QCOMPARE(firstName(QStringLiteral("powerpnt")), QStringLiteral("PowerPoint"));
    // Wrong homophone Hanzi.
    QCOMPARE(firstName(QStringLiteral("像机")), QStringLiteral("相机"));
    QVERIFY(SearchService::search(apps, QStringLiteral("zzzz")).isEmpty());

    // Direct matches still win; corrections only appear when nothing matched.
    QVariantList bar{makeApp(QStringLiteral("Edge"), QStringLiteral("浏览器"))};
    const QVariantList direct = SearchService::search(bar, QStringLiteral("edg"));
    QCOMPARE(direct.size(), 1);
}

void TestCore::windowFilter()
{
    WindowCandidate base;
    base.className = QStringLiteral("Notepad");
    base.title = QStringLiteral("Untitled");
    base.visible = true;
    base.width = 800;
    base.height = 600;
    QVERIFY(isCandidateWindow(base));

    WindowCandidate w = base;
    w.visible = false;
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.cloaked = true;
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.title = QStringLiteral("   ");
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.width = 0;
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.toolWindow = true;
    QVERIFY(!isCandidateWindow(w));
    w.appWindow = true;
    QVERIFY(isCandidateWindow(w));
    w = base;
    w.hasOwner = true;
    QVERIFY(!isCandidateWindow(w));
    w.appWindow = true;
    QVERIFY(isCandidateWindow(w));
    w = base;
    w.className = QStringLiteral("Progman");
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.ownProcess = true;
    QVERIFY(!isCandidateWindow(w));
}

void TestCore::hotkeyWinTap()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    auto r = st.onKey(HotkeyState::KeyLWin, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("start"));
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyWinComboForwards()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    // Win+E -> synthesize Win down + E down, then up pairs.
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(0x45, true, false); // E
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QVERIFY(r.inject[0].down);
    QCOMPARE(r.inject[1].vk, 0x45);
    QVERIFY(r.inject[1].down);

    // Auto-repeat of E must not duplicate injection.
    r = st.onKey(0x45, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(0x45, false, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, 0x45);
    QVERIFY(!r.inject[0].down);

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QVERIFY(!r.inject[0].down);

    // Injected events pass straight through.
    r = st.onKey(HotkeyState::KeyLWin, true, true);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyShowDesktop()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyD, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("showDesktop"));
    QVERIFY(r.inject.isEmpty());

    // Auto-repeat must not retrigger while D is held.
    r = st.onKey(HotkeyState::KeyD, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    r = st.onKey(HotkeyState::KeyD, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Win release after a handled combo must not open the start screen.
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Win released before D: D key-up passes through, next press fires again.
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = st.onKey(HotkeyState::KeyD, true, false);
    QCOMPARE(r.action, QStringLiteral("showDesktop"));
    QVERIFY(st.onKey(HotkeyState::KeyLWin, false, false).swallow);
    r = st.onKey(HotkeyState::KeyD, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    QCOMPARE(st.onKey(HotkeyState::KeyD, true, false).action, QStringLiteral("showDesktop"));
}

void TestCore::hotkeyWinCharms()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyC, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("charms"));
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyC, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyC, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyWinSettings()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, false, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyS, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("settings"));
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyS, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Releasing S while Win is still held must allow a second Win+S.
    r = st.onKey(HotkeyState::KeyS, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyS, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("settings"));

    r = st.onKey(HotkeyState::KeyS, false, false);
    QVERIFY(r.swallow);

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyWinN()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, false, false, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyN, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("notifications"));
    QVERIFY(r.inject.isEmpty());

    // Auto-repeat is swallowed without firing again.
    r = st.onKey(HotkeyState::KeyN, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Release N while Win is still held, then press again: must fire again.
    r = st.onKey(HotkeyState::KeyN, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    r = st.onKey(HotkeyState::KeyN, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("notifications"));
    r = st.onKey(HotkeyState::KeyN, false, false);
    QVERIFY(r.swallow);

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Disabled: Win+N is forwarded as a native combo.
    HotkeyState off;
    off.setEnabled(true, true, true, true, false, false, false, false);
    QVERIFY(off.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = off.onKey(HotkeyState::KeyN, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QCOMPARE(r.inject[1].vk, HotkeyState::KeyN);
}

void TestCore::hotkeyWinCharmsRetriggersAfterRelease()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyC, true, false);
    QCOMPARE(r.action, QStringLiteral("charms"));

    // Release C only (Win stays held): the swallowed key-up must clear the
    // latch so a second C press fires Charms again.
    r = st.onKey(HotkeyState::KeyC, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyC, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("charms"));

    r = st.onKey(HotkeyState::KeyC, false, false);
    QVERIFY(r.swallow);

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.action.isEmpty());
}

void TestCore::hotkeyWinRRetriggersAfterRelease()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyR, true, false);
    QCOMPARE(r.action, QStringLiteral("run"));

    r = st.onKey(HotkeyState::KeyR, false, false);
    QVERIFY(r.swallow);

    r = st.onKey(HotkeyState::KeyR, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("run"));

    st.onKey(HotkeyState::KeyR, false, false);
    st.onKey(HotkeyState::KeyLWin, false, false);
}

void TestCore::hotkeyWinR()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyR, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("run"));
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyR, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyR, false, false);
    QVERIFY(r.swallow);
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Disabled: Win+R is forwarded as a native combo.
    HotkeyState st2;
    st2.setEnabled(true, true, true, true, false);
    QVERIFY(st2.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = st2.onKey(HotkeyState::KeyR, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QCOMPARE(r.inject[1].vk, HotkeyState::KeyR);
}

void TestCore::hotkeyCtrlShiftEsc()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, true);

    // Ctrl+Shift+Esc is left to Windows (native Task Manager); opening Task
    // Manager is suppressed by the default app-lock rule instead.
    QVERIFY(!st.onKey(HotkeyState::KeyLControl, true, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyEscape, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyEscape, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, false, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLControl, false, false).swallow);

    // Even when the Tender task manager hotkey is disabled, Ctrl+Shift+Esc passes.
    HotkeyState off;
    off.setEnabled(true, true, true, true, false, false);
    QVERIFY(!off.onKey(HotkeyState::KeyLControl, true, false).swallow);
    QVERIFY(!off.onKey(HotkeyState::KeyLShift, true, false).swallow);
    r = off.onKey(HotkeyState::KeyEscape, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyWinT()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyT, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("taskMgr"));
    QVERIFY(r.inject.isEmpty());

    // Auto-repeat is swallowed without firing again.
    r = st.onKey(HotkeyState::KeyT, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Release T and press again while Win is still held.
    r = st.onKey(HotkeyState::KeyT, false, false);
    QVERIFY(r.swallow);
    r = st.onKey(HotkeyState::KeyT, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("taskMgr"));
    QVERIFY(st.onKey(HotkeyState::KeyT, false, false).swallow);

    // Releasing Win commits nothing and does not fire the Start screen.
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Disabled: Win+T is forwarded as a native combo.
    HotkeyState off;
    off.setEnabled(true, true, true, true, false, false);
    QVERIFY(off.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = off.onKey(HotkeyState::KeyT, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QCOMPARE(r.inject[1].vk, HotkeyState::KeyT);
}

void TestCore::runMatcherFuzzy()
{
    QVariantMap powershell;
    powershell.insert(QStringLiteral("name"), QStringLiteral("powershell"));
    powershell.insert(QStringLiteral("kind"), QStringLiteral("exe"));
    powershell.insert(QStringLiteral("execute"), QStringLiteral("powershell"));
    QVariantMap notepad;
    notepad.insert(QStringLiteral("name"), QStringLiteral("notepad"));
    notepad.insert(QStringLiteral("kind"), QStringLiteral("exe"));
    notepad.insert(QStringLiteral("execute"), QStringLiteral("notepad"));
    QVariantMap calc;
    calc.insert(QStringLiteral("name"), QStringLiteral("calc"));
    calc.insert(QStringLiteral("kind"), QStringLiteral("exe"));
    calc.insert(QStringLiteral("execute"), QStringLiteral("calc"));
    QVariantMap history;
    history.insert(QStringLiteral("name"), QStringLiteral("powershell -NoProfile"));
    history.insert(QStringLiteral("matchKey"), QStringLiteral("powershell"));
    history.insert(QStringLiteral("kind"), QStringLiteral("history"));
    history.insert(QStringLiteral("execute"), QStringLiteral("powershell -NoProfile"));

    const QVariantList candidates = {powershell, notepad, calc, history};

    QVERIFY(RunMatcher::scoreName(QStringLiteral("powershell"), QStringLiteral("powresheel")) >= 0);
    QVERIFY(RunMatcher::scoreName(QStringLiteral("powershell"), QStringLiteral("power")) >= 0);
    QVERIFY(RunMatcher::scoreName(QStringLiteral("notepad"), QStringLiteral("xyz")) < 0);

    auto out = RunMatcher::match(candidates, QStringLiteral("powresheel"), 8);
    QVERIFY(!out.isEmpty());
    QCOMPARE(out.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("powershell"));

    // Typos prefix match ranks before fuzzy history match.
    QVERIFY(RunMatcher::scoreName(QStringLiteral("powershell"), QStringLiteral("power"))
            < RunMatcher::scoreName(QStringLiteral("powershell"), QStringLiteral("powresheel")));

    // Empty query lists history.
    out = RunMatcher::match(candidates, QString(), 8);
    QCOMPARE(out.size(), 1);
    QCOMPARE(out.first().toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("history"));

    // Extension and case are normalized.
    QCOMPARE(RunMatcher::scoreName(QStringLiteral("POWERSHELL.EXE"), QStringLiteral("powershell")), 0);
}

void TestCore::hotkeyWinTabEnabledAndDisabled()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("winTabShow"));
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyTab, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    // Releasing Win does not commit: Win+Tab is a sticky toggle (the second
    // Win+Tab press closes it in ShellController).
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Disabled: Win+Tab is forwarded as a native combo.
    HotkeyState st2;
    st2.setEnabled(true, true, false, true);
    QVERIFY(st2.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = st2.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QCOMPARE(r.inject[1].vk, HotkeyState::KeyTab);
    r = st2.onKey(HotkeyState::KeyTab, false, false);
    QCOMPARE(r.inject.size(), 1);
    QVERIFY(!r.inject[0].down);
    r = st2.onKey(HotkeyState::KeyLWin, false, false);
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
}

void TestCore::hotkeyAltTab()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    // Alt itself passes through so apps/OLE see the real modifier; only
    // Alt+Tab is swallowed.
    auto r = st.onKey(HotkeyState::KeyLMenu, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("altTabShowFwd"));
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyTab, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("altTabNext"));

    // Shift+Tab -> backward
    r = st.onKey(HotkeyState::KeyLShift, true, false);
    QVERIFY(!r.swallow);
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QCOMPARE(r.action, QStringLiteral("altTabPrev"));
    r = st.onKey(HotkeyState::KeyLShift, false, false);
    QVERIFY(!r.swallow);

    // Esc cancels
    r = st.onKey(HotkeyState::KeyEscape, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("altTabCancel"));
    r = st.onKey(HotkeyState::KeyEscape, false, false);
    QVERIFY(r.swallow);

    r = st.onKey(HotkeyState::KeyLMenu, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Backward start with Shift held.
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLMenu, true, false).swallow);
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QCOMPARE(r.action, QStringLiteral("altTabShowBack"));
    QVERIFY(st.onKey(HotkeyState::KeyTab, false, false).swallow);
    r = st.onKey(HotkeyState::KeyLMenu, false, false);
    QCOMPARE(r.action, QStringLiteral("altTabCommit"));
    QVERIFY(st.onKey(HotkeyState::KeyLShift, false, false).swallow == false);
}

void TestCore::hotkeyAltComboForwards()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    auto r = st.onKey(HotkeyState::KeyLMenu, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(0x73, true, false); // F4
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(0x73, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyLMenu, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    QVERIFY(r.action.isEmpty());
}

void TestCore::hotkeyWinAutoRepeatKeepsInjection()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(0x45, true, false); // E down forwards Win down + E down
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QCOMPARE(r.inject[1].vk, 0x45);

    // Auto-repeat of held Win must not wipe combo / injection state.
    r = st.onKey(HotkeyState::KeyLWin, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // E release still gets its matching synthesized key-up.
    r = st.onKey(0x45, false, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, 0x45);
    QVERIFY(!r.inject[0].down);

    // Win release injects the matching Win-up and does not open Start.
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QVERIFY(!r.inject[0].down);
}

void TestCore::hotkeyAltAutoRepeatKeepsInjection()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    auto r = st.onKey(HotkeyState::KeyLMenu, true, false);
    QVERIFY(!r.swallow);
    r = st.onKey(0x73, true, false); // F4
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyLMenu, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(0x73, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyLMenu, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyResetReleasesSynthesizedKeys()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    QVERIFY(st.onKey(0x45, true, false).swallow); // Win+E injected, E held

    auto r = st.reset();
    bool eUp = false;
    bool winUp = false;
    for (const auto &inj : r.inject) {
        if (inj.vk == 0x45 && !inj.down)
            eUp = true;
        if (inj.vk == HotkeyState::KeyLWin && !inj.down)
            winUp = true;
    }
    QVERIFY(eUp);
    QVERIFY(winUp);
    QVERIFY(!st.winDown());

    // After reset ordinary keys pass through untouched.
    r = st.onKey(0x41, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyWinUpBeforeKeyUpKeepsSwallow()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyC, true, false);
    QCOMPARE(r.action, QStringLiteral("charms"));

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // C was swallowed while Win was held; its late key-up must stay swallowed.
    r = st.onKey(HotkeyState::KeyC, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyDisabledPassThrough()
{
    HotkeyState st;
    st.setEnabled(true, true, true, false); // Alt+Tab hook disabled

    auto r = st.onKey(HotkeyState::KeyLMenu, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(!r.swallow);

    HotkeyState st2;
    st2.setEnabled(false, false, false, true); // all Win features disabled
    r = st2.onKey(HotkeyState::KeyLWin, true, false);
    QVERIFY(!r.swallow);
    r = st2.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(!r.swallow);
}

void TestCore::hotkeyMediaKeys()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    auto r = st.onKey(HotkeyState::KeyVolumeUp, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("volumeUp"));
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyVolumeUp, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyVolumeDown, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("volumeDown"));
    r = st.onKey(HotkeyState::KeyVolumeDown, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyVolumeMute, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("mute"));
    r = st.onKey(HotkeyState::KeyVolumeMute, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Our own injected input never loops back into actions.
    r = st.onKey(HotkeyState::KeyVolumeUp, true, true);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());

    // Disabled: media keys pass through to Windows (native OSD / endpoint).
    HotkeyState off;
    off.setEnabled(true, true, true, true, false, false, false, false, false);
    r = off.onKey(HotkeyState::KeyVolumeUp, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
    r = off.onKey(HotkeyState::KeyVolumeMute, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
}

void TestCore::hotkeyWinE()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, false, false, false, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyE, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("explorer"));
    QVERIFY(r.inject.isEmpty());

    // Auto-repeat while Win is held must not fire again.
    r = st.onKey(HotkeyState::KeyE, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyE, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Modified combo (Win+Shift+E) stays native (forwarded), never hijacked.
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    r = st.onKey(HotkeyState::KeyE, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!r.inject.isEmpty());
    st.onKey(HotkeyState::KeyE, false, false);
    st.onKey(HotkeyState::KeyLShift, false, false);
    st.onKey(HotkeyState::KeyLWin, false, false);

    // Explorer hotkey disabled: Win+E is forwarded natively.
    HotkeyState off;
    off.setEnabled(true, true, true, true, false, false, false, false, true, false);
    QVERIFY(off.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = off.onKey(HotkeyState::KeyE, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!r.inject.isEmpty());

    // Explorer enabled even with every other Win feature off: Win is captured
    // only to route Win+E, and Win+E fires.
    HotkeyState only;
    only.setEnabled(false, false, false, true, false, false, false, false, true, true);
    QVERIFY(only.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = only.onKey(HotkeyState::KeyE, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("explorer"));
    only.onKey(HotkeyState::KeyE, false, false);
    only.onKey(HotkeyState::KeyLWin, false, false);
}

void TestCore::hotkeyWinV()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, false, false, false, true, true, true, false, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyV, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("clipboard"));
    QVERIFY(r.inject.isEmpty());

    // Auto-repeat while Win is held must not fire again.
    r = st.onKey(HotkeyState::KeyV, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyV, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Releasing Win after the combo must not also tap Start.
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Modified combo (Win+Shift+V) is not hijacked.
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    r = st.onKey(HotkeyState::KeyV, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!r.inject.isEmpty());
    st.onKey(HotkeyState::KeyV, false, false);
    st.onKey(HotkeyState::KeyLShift, false, false);
    st.onKey(HotkeyState::KeyLWin, false, false);

    // Disabled: Win+V is forwarded to the OS (native clipboard history).
    HotkeyState off;
    off.setEnabled(true, true, true, true, false, false, false, false, true, true, true, false, false);
    QVERIFY(off.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = off.onKey(HotkeyState::KeyV, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!r.inject.isEmpty());

    // Clipboard enabled with every other Win feature off: Win is still captured
    // only to route Win+V, and Win+V fires.
    HotkeyState only;
    only.setEnabled(false, false, false, false, false, false, false, false, true, false, true, false, true);
    QVERIFY(only.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = only.onKey(HotkeyState::KeyV, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("clipboard"));
    only.onKey(HotkeyState::KeyV, false, false);
    only.onKey(HotkeyState::KeyLWin, false, false);
}

void TestCore::hotkeyCtrlAlwaysPassThrough()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, false, false, false, true, true);

    // Ctrl is never swallowed or injected, regardless of Win/Alt state.
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyLControl, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyRControl, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    QVERIFY(st.ctrlDown());
    r = st.onKey(HotkeyState::KeyRControl, false, false);
    QVERIFY(!r.swallow);
    r = st.onKey(HotkeyState::KeyLControl, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(!st.ctrlDown());
    QVERIFY(st.onKey(HotkeyState::KeyLWin, false, false).swallow);

    QVERIFY(!st.onKey(HotkeyState::KeyLMenu, true, false).swallow);
    r = st.onKey(HotkeyState::KeyLControl, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyLControl, false, false);
    QVERIFY(!r.swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLMenu, false, false).swallow);
}

void TestCore::hotkeyResetClearsAllLatches()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, false, false, false, true, true);

    // Ctrl/Shift latched, then reset must clear them so Win+E is not blocked.
    QVERIFY(!st.onKey(HotkeyState::KeyLControl, true, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    st.reset();
    QVERIFY(!st.ctrlDown());
    QVERIFY(!st.shiftDown());
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyE, true, false);
    QCOMPARE(r.action, QStringLiteral("explorer"));
    st.onKey(HotkeyState::KeyE, false, false);
    st.onKey(HotkeyState::KeyLWin, false, false);

    // Shift latched, then reset: Alt+Tab must start forward, not backward.
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    st.reset();
    QVERIFY(!st.onKey(HotkeyState::KeyLMenu, true, false).swallow);
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QCOMPARE(r.action, QStringLiteral("altTabShowFwd"));
    st.onKey(HotkeyState::KeyTab, false, false);
    st.onKey(HotkeyState::KeyLMenu, false, false);

    // reset also clears Win/Alt latches and injected flags.
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    QVERIFY(st.onKey(HotkeyState::KeyE, true, false).inject.isEmpty());
    st.reset();
    QVERIFY(!st.winDown());
    QVERIFY(!st.winInjected());
    QVERIFY(!st.altDown());
    QVERIFY(!st.hasLatchedKeys());
}

void TestCore::hotkeyReconcileStuckModifiers()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, true, true, true, true, true, true, true, true);

    // Missed Shift key-up (secure desktop): Win+E is bypassed into generic
    // forwarding until physical reconciliation clears the stale latch.
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyE, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!r.inject.isEmpty());
    st.onKey(HotkeyState::KeyE, false, false);
    st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(st.shiftDown());

    r = st.reconcileModifiers(false, true);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!st.shiftDown());

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = st.onKey(HotkeyState::KeyE, true, false);
    QCOMPARE(r.action, QStringLiteral("explorer"));
    st.onKey(HotkeyState::KeyE, false, false);
    st.onKey(HotkeyState::KeyLWin, false, false);

    // Missed Ctrl key-up: PrtSc is passed through instead of captured until
    // reconciliation clears Ctrl.
    r = st.onKey(HotkeyState::KeyLControl, true, false);
    QCOMPARE(r.action, QStringLiteral("magnifierCtrlDown"));
    QVERIFY(st.ctrlDown());
    r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
    st.onKey(HotkeyState::KeySnapshot, false, false);
    QVERIFY(st.ctrlDown());

    r = st.reconcileModifiers(true, false);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!st.ctrlDown());
    r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("capture"));
    st.onKey(HotkeyState::KeySnapshot, false, false);

    // A latched Ctrl-peek (magnifier) is released when Ctrl turns out stale.
    r = st.onKey(HotkeyState::KeyLControl, true, false);
    QCOMPARE(r.action, QStringLiteral("magnifierCtrlDown"));
    r = st.reconcileModifiers(true, false);
    QCOMPARE(r.action, QStringLiteral("magnifierCtrlUp"));
    QVERIFY(!st.ctrlDown());

    // A physically held Shift must not be cleared.
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    r = st.reconcileModifiers(true, true);
    QVERIFY(r.action.isEmpty());
    QVERIFY(st.shiftDown());
}

void TestCore::hotkeyExtendedKeyClassification()
{
    QVERIFY(HotkeyState::isExtendedKey(HotkeyState::KeyLWin));
    QVERIFY(HotkeyState::isExtendedKey(HotkeyState::KeyRWin));
    QVERIFY(HotkeyState::isExtendedKey(HotkeyState::KeyRControl));
    QVERIFY(HotkeyState::isExtendedKey(HotkeyState::KeyRMenu));
    for (int vk : {0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x2C, 0x2D, 0x2E,
                   0x5D, 0x6F, 0x90}) {
        QVERIFY2(HotkeyState::isExtendedKey(vk), qPrintable(QString::number(vk, 16)));
    }
    QVERIFY(!HotkeyState::isExtendedKey(HotkeyState::KeyE));
    QVERIFY(!HotkeyState::isExtendedKey(HotkeyState::KeyTab));
    QVERIFY(!HotkeyState::isExtendedKey(HotkeyState::KeyLControl));
    QVERIFY(!HotkeyState::isExtendedKey(HotkeyState::KeyLMenu));
    QVERIFY(!HotkeyState::isExtendedKey(HotkeyState::KeyLShift));
}

void TestCore::fileListModelAndFormatting()
{
    FileListModel model;
    FileEntry a;
    a.name = QStringLiteral("a.txt");
    a.path = QStringLiteral("C:\\d\\a.txt");
    a.size = 2048;
    a.iconKey = QStringLiteral("file:ext:txt");
    a.iconKind = QStringLiteral("text");
    a.extension = QStringLiteral("txt");
    a.typeName = QStringLiteral("TXT 文件");
    FileEntry b;
    b.name = QStringLiteral("b");
    b.path = QStringLiteral("C:\\d\\b");
    b.isDir = true;
    b.iconKey = QStringLiteral("file:folder");
    b.typeName = QStringLiteral("文件夹");
    FileEntry c;
    c.name = QStringLiteral("c.bin");
    c.path = QStringLiteral("C:\\d\\c.bin");
    c.size = 5;
    c.modified = 1700000000000LL;
    c.iconKey = QStringLiteral("file:ext:bin");
    c.typeName = QStringLiteral("BIN 文件");
    const QVector<FileEntry> entries{a, b, c};

    model.setEntries(entries);
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.index(0, 0).data(FileListModel::PathRole).toString(), QStringLiteral("C:\\d\\a.txt"));
    QCOMPARE(model.index(1, 0).data(FileListModel::IsDirRole).toBool(), true);
    QCOMPARE(model.index(0, 0).data(FileListModel::IconKindRole).toString(), QStringLiteral("text"));
    QVERIFY(!model.index(0, 0).data(FileListModel::CutRole).toBool());
    model.setCutPaths({QStringLiteral("C:\\d\\a.txt")});
    QVERIFY(model.index(0, 0).data(FileListModel::CutRole).toBool());
    QVERIFY(!model.index(1, 0).data(FileListModel::CutRole).toBool());
    model.setCutPaths({});
    QVERIFY(!model.index(0, 0).data(FileListModel::CutRole).toBool());
    QCOMPARE(model.index(0, 0).data(FileListModel::SizeTextRole).toString(), QStringLiteral("2 KB"));
    QCOMPARE(FileListModel::formatSize(0), QStringLiteral("0 B"));
    QCOMPARE(FileListModel::formatSize(1536), QStringLiteral("2 KB"));
    QCOMPARE(FileListModel::formatSize(5 * 1024 * 1024), QStringLiteral("5.0 MB"));
    QCOMPARE(FileListModel::formatModified(0), QString());
    QVERIFY(!model.index(2, 0).data(FileListModel::ModifiedTextRole).toString().isEmpty());

    model.selectOnly(0);
    QCOMPARE(model.selectedCount(), 1);
    QVERIFY(model.index(0, 0).data(FileListModel::SelectedRole).toBool());
    model.toggleSelection(2);
    QCOMPARE(model.selectedCount(), 2);
    model.selectRange(0, 2, false);
    QCOMPARE(model.selectedCount(), 3);
    model.clearSelection();
    QCOMPARE(model.selectedCount(), 0);
    model.selectPaths({QStringLiteral("B")});
    QCOMPARE(model.selectedCount(), 1);
    QVERIFY(model.index(1, 0).data(FileListModel::SelectedRole).toBool());

    // Refresh keeps selection by path, drops paths that disappeared.
    model.setEntries(entries);
    QVERIFY(model.index(1, 0).data(FileListModel::SelectedRole).toBool());
    model.setEntries({a});
    QCOMPARE(model.selectedCount(), 0);
    QCOMPARE(model.count(), 1);

    // Marquee application / snapshot restore.
    model.setEntries(entries);
    model.applyMarquee({0, 2}, false);
    QCOMPARE(model.selectedCount(), 2);
    QVERIFY(model.index(0, 0).data(FileListModel::SelectedRole).toBool());
    QVERIFY(!model.index(1, 0).data(FileListModel::SelectedRole).toBool());
    model.applyMarquee({1}, true);
    QCOMPARE(model.selectedCount(), 3);
    const QSet<QString> snapshot = model.selectedPaths();
    model.clearSelection();
    QCOMPARE(model.selectedCount(), 0);
    model.restoreSelection(snapshot);
    QCOMPARE(model.selectedCount(), 3);
}

void TestCore::fileListModelSearchFilter()
{
    FileListModel model;
    FileEntry a;
    a.name = QStringLiteral("alpha.txt");
    a.path = QStringLiteral("C:\\d\\alpha.txt");
    a.size = 10;
    FileEntry b;
    b.name = QStringLiteral("Beta.log");
    b.path = QStringLiteral("C:\\d\\Beta.log");
    b.size = 20;
    FileEntry c;
    c.name = QStringLiteral("gamma.txt");
    c.path = QStringLiteral("C:\\d\\gamma.txt");
    c.size = 30;
    const QVector<FileEntry> entries{a, b, c};
    model.setEntries(entries);
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.totalCount(), 3);
    QVERIFY(model.filter().isEmpty());

    QSignalSpy filterSpy(&model, &FileListModel::filterChanged);
    QSignalSpy countSpy(&model, &FileListModel::countChanged);

    // Case-insensitive substring, trimmed.
    model.setFilter(QStringLiteral("  TXT "));
    QCOMPARE(model.filter(), QStringLiteral("TXT"));
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.totalCount(), 3);
    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(filterSpy.count(), 1);
    QCOMPARE(countSpy.count(), 1);
    QCOMPARE(model.entryAt(0)->path, QStringLiteral("C:\\d\\alpha.txt"));
    QCOMPARE(model.entryAt(1)->path, QStringLiteral("C:\\d\\gamma.txt"));
    QVERIFY(model.entryAt(2) == nullptr);
    QCOMPARE(model.index(0, 0).data(FileListModel::NameRole).toString(), QStringLiteral("alpha.txt"));
    QCOMPARE(model.index(1, 0).data(FileListModel::PathRole).toString(), QStringLiteral("C:\\d\\gamma.txt"));

    // Same filter again is a no-op.
    model.setFilter(QStringLiteral("TXT"));
    QCOMPARE(filterSpy.count(), 1);

    // Selection is pruned to visible rows; selectAll only selects visible ones.
    model.setFilter(QString());
    QCOMPARE(model.count(), 3);
    model.selectAll();
    QCOMPARE(model.selectedCount(), 3);
    model.setFilter(QStringLiteral("beta"));
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.selectedCount(), 1);
    QVERIFY(model.isSelected(0));
    QVERIFY(model.selectedPaths().contains(QStringLiteral("C:\\d\\Beta.log")));
    QVERIFY(!model.selectedPaths().contains(QStringLiteral("C:\\d\\alpha.txt")));
    model.selectAll();
    QCOMPARE(model.selectedCount(), 1);

    // Range / marquee / restoreSelection operate on visible rows.
    model.setFilter(QStringLiteral(".txt"));
    QCOMPARE(model.count(), 2);
    model.selectRange(0, 1, false);
    QCOMPARE(model.selectedCount(), 2);
    model.applyMarquee({1}, false);
    QCOMPARE(model.selectedCount(), 1);
    QVERIFY(model.isSelected(1));
    QVERIFY(model.selectedPaths().contains(QStringLiteral("C:\\d\\gamma.txt")));
    model.restoreSelection({QStringLiteral("C:\\d\\alpha.txt"), QStringLiteral("C:\\d\\Beta.log")});
    QCOMPARE(model.selectedCount(), 1);
    QVERIFY(model.selectedPaths().contains(QStringLiteral("C:\\d\\alpha.txt")));

    // Icon key / cut marks survive hidden rows and reappear unfiltered.
    model.setFilter(QStringLiteral("alpha"));
    QVERIFY(model.setIconKeyForPath(QStringLiteral("C:\\d\\gamma.txt"), QStringLiteral("fresh")));
    QVERIFY(model.setIconKeyForPath(QStringLiteral("C:\\d\\alpha.txt"), QStringLiteral("fresh")));
    QCOMPARE(model.index(0, 0).data(FileListModel::IconKeyRole).toString(), QStringLiteral("fresh"));
    model.setCutPaths({QStringLiteral("C:\\d\\Beta.log")});
    model.setFilter(QString());
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.index(2, 0).data(FileListModel::IconKeyRole).toString(), QStringLiteral("fresh"));
    QVERIFY(model.index(1, 0).data(FileListModel::CutRole).toBool());

    // No match → zero rows, selection cleared.
    model.setFilter(QStringLiteral("zzz"));
    QCOMPARE(model.count(), 0);
    QCOMPARE(model.totalCount(), 3);
    QCOMPARE(model.selectedCount(), 0);

    // New entries keep the active filter applied.
    FileEntry n;
    n.name = QStringLiteral("new.txt");
    n.path = QStringLiteral("C:\\d\\new.txt");
    model.setFilter(QStringLiteral("new"));
    model.setEntries({a, n});
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.totalCount(), 2);
    QCOMPARE(model.entryAt(0)->path, QStringLiteral("C:\\d\\new.txt"));
    model.clear();
    QCOMPARE(model.count(), 0);
    QCOMPARE(model.totalCount(), 0);
}

void TestCore::fileIconThemeAndDropFiles()
{
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("dir"), true), QStringLiteral("folder"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.txt"), false, QStringLiteral("txt")), QStringLiteral("text"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.docx"), false, QStringLiteral("docx")), QStringLiteral("doc"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.png"), false, QStringLiteral("png")), QStringLiteral("image"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.mp4"), false, QStringLiteral("mp4")), QStringLiteral("video"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.mp3"), false, QStringLiteral("mp3")), QStringLiteral("audio"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.zip"), false, QStringLiteral("zip")), QStringLiteral("archive"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.cpp"), false, QStringLiteral("cpp")), QStringLiteral("code"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.pdf"), false, QStringLiteral("pdf")), QStringLiteral("pdf"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.exe"), false, QStringLiteral("exe")), QStringLiteral("exe"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.lnk"), false, QStringLiteral("lnk")), QStringLiteral("lnk"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.lnk"), false, QString(), true), QStringLiteral("lnk"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("noext"), false, QString()), QStringLiteral("file"));
    QCOMPARE(FileIconTheme::kindFor(QStringLiteral("a.unknownext"), false, QStringLiteral("unknownext")), QStringLiteral("file"));

    const QStringList paths = {
        QStringLiteral("C:\\Users\\37549\\Desktop\\a b.txt"),
        QStringLiteral("C:\\Users\\37549\\中文目录\\测试.png")
    };
    const QByteArray blob = FileManagerService::encodeDropFiles(paths);
    QVERIFY(blob.size() > 20);
    const QStringList decoded = FileManagerService::decodeDropFiles(blob);
    QCOMPARE(decoded, paths);
    QVERIFY(FileManagerService::decodeDropFiles(QByteArray()).isEmpty());
    QVERIFY(FileManagerService::decodeDropFiles(QByteArray("junk")).isEmpty());

    // System clipboard CF_HDROP + Preferred DropEffect roundtrip (copy / cut).
    if (FileManagerService::writeClipboardPaths(paths, true)) {
        QStringList got;
        bool cut = false;
        QVERIFY(FileManagerService::readClipboardPaths(&got, &cut));
        QCOMPARE(got, paths);
        QVERIFY(cut);
        QVERIFY(FileManagerService::writeClipboardPaths(paths, false));
        QVERIFY(FileManagerService::readClipboardPaths(&got, &cut));
        QVERIFY(!cut);
        FileManagerService::clearClipboardPaths();
    }
}

void TestCore::fileManagerPathUtils()
{
    QCOMPARE(FileManagerService::normalizeInputPath(QStringLiteral("  \"C:\\Windows\"  ")),
             QStringLiteral("C:\\Windows"));
    QCOMPARE(FileManagerService::normalizeInputPath(QStringLiteral("C:/Windows/")),
             QStringLiteral("C:\\Windows"));
    QCOMPARE(FileManagerService::normalizeInputPath(QStringLiteral("C:\\")), QStringLiteral("C:\\"));
    QCOMPARE(FileManagerService::normalizeInputPath(QString()), QString());
    QCOMPARE(FileManagerService::normalizeInputPath(QStringLiteral("https://example.com")), QString());

    QVERIFY(FileManagerService::isRecyclePath(QStringLiteral("shell:RecycleBinFolder")));
    QVERIFY(FileManagerService::isRecyclePath(QStringLiteral("SHELL:recyclebinfolder")));
    QVERIFY(FileManagerService::isRecyclePath(QStringLiteral("::{645FF040-5081-101B-9F08-00AA002F954E}")));
    QVERIFY(!FileManagerService::isRecyclePath(QStringLiteral("C:\\")));
    QVERIFY(FileManagerService::isShellPath(QStringLiteral("shell:MyComputerFolder")));
    QVERIFY(!FileManagerService::isShellPath(QStringLiteral("C:\\Windows")));
}

void TestCore::winUtilShortcutTarget()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString targetExe = QDir::toNativeSeparators(dir.filePath(QStringLiteral("target.exe")));
    QFile exe(targetExe);
    QVERIFY(exe.open(QIODevice::WriteOnly));
    exe.write("MZ");
    exe.close();
    const QString lnkPath = QDir::toNativeSeparators(dir.filePath(QStringLiteral("short.lnk")));
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW *link = nullptr;
    QVERIFY(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&link))));
    link->SetPath(reinterpret_cast<LPCWSTR>(targetExe.utf16()));
    IPersistFile *file = nullptr;
    QVERIFY(SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))));
    QVERIFY(SUCCEEDED(file->Save(reinterpret_cast<LPCOLESTR>(lnkPath.utf16()), TRUE)));
    file->Release();
    link->Release();
    QCOMPARE(winutil::resolveShortcutTarget(lnkPath).toLower(), targetExe.toLower());
    QVERIFY(winutil::resolveShortcutTarget(QString()).isEmpty());
    if (SUCCEEDED(hr))
        CoUninitialize();
}

void TestCore::desktopDirShortcutDropTarget()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir root(dir.path());
    QVERIFY(root.mkdir(QStringLiteral("target")));
    QVERIFY(root.mkdir(QStringLiteral("links")));
    const QString targetDir = QDir::toNativeSeparators(QDir(root.filePath(QStringLiteral("target"))).absolutePath());
    const QString filePath = QDir::toNativeSeparators(root.filePath(QStringLiteral("plain.txt")));
    {
        QFile f(filePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
    }
    const QString linksDir = root.filePath(QStringLiteral("links"));

    // Directory shortcut resolves to its target directory.
    const QString dirLnk = FileManagerService::createShellShortcut(targetDir, linksDir);
    QVERIFY(!dirLnk.isEmpty());
    QCOMPARE(DesktopIconService::resolvedDirShortcutTarget(dirLnk), targetDir);

    // File shortcut is not a folder drop target.
    const QString fileLnk = FileManagerService::createShellShortcut(filePath, linksDir);
    QVERIFY(!fileLnk.isEmpty());
    QVERIFY(DesktopIconService::resolvedDirShortcutTarget(fileLnk).isEmpty());

    // Missing target and empty input resolve to nothing rather than a fallback.
    QVERIFY(DesktopIconService::resolvedDirShortcutTarget(QString()).isEmpty());
    QVERIFY(DesktopIconService::resolvedDirShortcutTarget(
                QDir::toNativeSeparators(root.filePath(QStringLiteral("missing.lnk"))))
                .isEmpty());

    // Service level: expose dir shortcut fields and route drops to its target.
    QTemporaryDir configDir;
    QVERIFY(configDir.isValid());
    const QByteArray prevConfigDir = qgetenv("TENDER_CONFIG_DIR");
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const QString deskDir = QDir::toNativeSeparators(root.filePath(QStringLiteral("desk")));
    QVERIFY(root.mkdir(QStringLiteral("desk")));
    const QString deskTarget = QDir::toNativeSeparators(deskDir + QStringLiteral("/target"));
    QVERIFY(QDir().mkpath(deskTarget));
    const QString dragFile = QDir::toNativeSeparators(deskDir + QStringLiteral("/drag.txt"));
    {
        QFile f(dragFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("d");
    }
    const QString insideFile = QDir::toNativeSeparators(deskTarget + QStringLiteral("/inside.txt"));
    {
        QFile f(insideFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("i");
    }
    const QString deskLnk = FileManagerService::createShellShortcut(deskTarget, deskDir);
    QVERIFY(!deskLnk.isEmpty());
    {
        Settings settings;
        DesktopIconService svc(&settings, nullptr, nullptr, QStringList{deskDir});
        svc.refresh();
        bool foundShortcut = false;
        for (const QVariant &v : svc.items()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("path")).toString().compare(deskLnk, Qt::CaseInsensitive) != 0)
                continue;
            foundShortcut = true;
            QCOMPARE(m.value(QStringLiteral("isDirShortcut")).toBool(), true);
            QCOMPARE(m.value(QStringLiteral("shortcutTargetDir")).toString(), deskTarget);
        }
        QVERIFY(foundShortcut);

        QSignalSpy transferSpy(&svc, &DesktopIconService::transferRequested);
        svc.dropPaths({dragFile}, deskLnk, QStringLiteral("move"));
        QCOMPARE(transferSpy.count(), 1);
        QCOMPARE(transferSpy.at(0).at(0).toString(), QStringLiteral("move"));
        QCOMPARE(transferSpy.at(0).at(1).toStringList(), QStringList{dragFile});
        QCOMPARE(transferSpy.at(0).at(2).toString(), deskTarget);
        svc.dropPaths({dragFile}, deskLnk, QStringLiteral("copy"));
        QCOMPARE(transferSpy.count(), 2);
        QCOMPARE(transferSpy.at(1).at(0).toString(), QStringLiteral("copy"));
        QCOMPARE(transferSpy.at(1).at(2).toString(), deskTarget);

        // Same-folder and descendant guards still apply with resolved targets.
        svc.dropPaths({insideFile}, deskLnk, QStringLiteral("move"));
        svc.dropPaths({deskDir}, deskLnk, QStringLiteral("move"));
        QCOMPARE(transferSpy.count(), 2);
        // Alt-drop creates a shortcut inside the target directory.
        svc.dropPaths({dragFile}, deskLnk, QStringLiteral("link"));
        const QString expectedLnk = QDir::toNativeSeparators(
            QDir(deskTarget).filePath(QStringLiteral("drag.txt.lnk")));
        QVERIFY(GetFileAttributesW(expectedLnk.toStdWString().c_str()) != INVALID_FILE_ATTRIBUTES);
        QCOMPARE(transferSpy.count(), 2);

        // Target vanished: drop is ignored (not moved to the desktop) and the
        // refreshed item stops advertising itself as a dir shortcut.
        QVERIFY(QDir().rename(deskTarget, deskDir + QStringLiteral("/target-gone")));
        svc.dropPaths({dragFile}, deskLnk, QStringLiteral("move"));
        QCOMPARE(transferSpy.count(), 2);
        svc.refresh();
        for (const QVariant &v : svc.items()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("path")).toString().compare(deskLnk, Qt::CaseInsensitive) != 0)
                continue;
            QCOMPARE(m.value(QStringLiteral("isDirShortcut")).toBool(), false);
            QVERIFY(m.value(QStringLiteral("shortcutTargetDir")).toString().isEmpty());
        }
    }
    if (prevConfigDir.isEmpty())
        qunsetenv("TENDER_CONFIG_DIR");
    else
        qputenv("TENDER_CONFIG_DIR", prevConfigDir);

    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::desktopRenameRefreshesItems()
{
    QTemporaryDir configDir;
    QTemporaryDir desktopDir;
    QVERIFY(configDir.isValid());
    QVERIFY(desktopDir.isValid());
    const QByteArray prevConfigDir = qgetenv("TENDER_CONFIG_DIR");
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());

    QDir d(desktopDir.path());
    const QString oldName = QStringLiteral("tender-rename-old.txt");
    const QString newName = QStringLiteral("tender-rename-new.txt");
    const QString oldPath = QDir::toNativeSeparators(d.filePath(oldName));
    const QString newPath = QDir::toNativeSeparators(d.filePath(newName));
    QVERIFY(writeTestFile(oldPath, "rename-me"));

    {
        Settings settings;
        DesktopIconService desktop(
            &settings, nullptr, nullptr,
            QStringList{QDir::toNativeSeparators(desktopDir.path()), QString()});
        desktop.refresh();
        auto itemWithPath = [&desktop](const QString &path) -> QVariantMap {
            for (const QVariant &v : desktop.items()) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("path")).toString().compare(path,
                                                                       Qt::CaseInsensitive) == 0)
                    return m;
            }
            return {};
        };
        QVERIFY(!itemWithPath(oldPath).isEmpty());
        QCOMPARE(itemWithPath(oldPath).value(QStringLiteral("fileName")).toString(), oldName);

        QSignalSpy itemsSpy(&desktop, &DesktopIconService::itemsChanged);
        QSignalSpy renameSpy(&desktop, &DesktopIconService::renameRequested);
        FileTransferService transfer;
        QObject::connect(&desktop, &DesktopIconService::renameRequested, &transfer,
                         [&transfer](const QString &path, const QString &name) {
                             transfer.enqueueRename(path, name);
                         });
        QObject::connect(&transfer, &FileTransferService::taskCompleted, &desktop,
                         [&desktop](int, bool ok, const QString &kind, const QStringList &sources,
                                    const QString &destDir, const QString &newName, bool,
                                    const QStringList &, const QStringList &producedPaths, bool) {
                             desktop.onTaskCompleted(kind, sources, destDir, newName, ok,
                                                     producedPaths);
                         });
        QSignalSpy finished(&transfer, &FileTransferService::taskFinished);

        QVERIFY(desktop.requestRename(oldPath, newName));
        QCOMPARE(renameSpy.count(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, 5000);
        QVERIFY(QFileInfo::exists(newPath));
        QVERIFY(!QFileInfo::exists(oldPath));
        QTRY_VERIFY_WITH_TIMEOUT(itemsSpy.count() >= 1, 3000);
        const QVariantMap renamed = itemWithPath(newPath);
        QVERIFY(!renamed.isEmpty());
        QCOMPARE(renamed.value(QStringLiteral("fileName")).toString(), newName);
        QVERIFY(itemWithPath(oldPath).isEmpty());
    }
    if (prevConfigDir.isEmpty())
        qunsetenv("TENDER_CONFIG_DIR");
    else
        qputenv("TENDER_CONFIG_DIR", prevConfigDir);
}

void TestCore::appRegistryLockTargetPath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString exePath = QDir::toNativeSeparators(dir.filePath(QStringLiteral("tool.exe")));
    QFile exe(exePath);
    QVERIFY(exe.open(QIODevice::WriteOnly));
    exe.write("MZ");
    exe.close();
    const QString lnkPath = QDir::toNativeSeparators(dir.filePath(QStringLiteral("tool.lnk")));
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW *link = nullptr;
    QVERIFY(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&link))));
    link->SetPath(reinterpret_cast<LPCWSTR>(exePath.utf16()));
    IPersistFile *pf = nullptr;
    QVERIFY(SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf))));
    QVERIFY(SUCCEEDED(pf->Save(reinterpret_cast<LPCOLESTR>(lnkPath.utf16()), TRUE)));
    pf->Release();
    link->Release();

    IconStore icons;
    AppRegistry registry(&icons);
    const QVariantMap exeTarget = registry.lockTarget(QStringLiteral("path:") + exePath);
    QCOMPARE(exeTarget.value(QStringLiteral("kind")).toString(), QStringLiteral("exe"));
    QCOMPARE(exeTarget.value(QStringLiteral("match")).toString().toLower(), exePath.toLower());
    QCOMPARE(exeTarget.value(QStringLiteral("name")).toString(), QStringLiteral("tool"));
    const QVariantMap lnkTarget = registry.lockTarget(QStringLiteral("path:") + lnkPath);
    QCOMPARE(lnkTarget.value(QStringLiteral("kind")).toString(), QStringLiteral("exe"));
    QCOMPARE(lnkTarget.value(QStringLiteral("match")).toString().toLower(), exePath.toLower());
    QVERIFY(registry.lockTarget(QStringLiteral("path:") + dir.filePath(QStringLiteral("x.txt"))).isEmpty());
    if (SUCCEEDED(hr))
        CoUninitialize();
}

void TestCore::fileManagerRecycleProbe()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString out = dir.filePath(QStringLiteral("recycle.json"));
    QVERIFY(FileManagerService::probeToFile(QStringLiteral("shell:RecycleBinFolder"), out));
    QFile file(out);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    QCOMPARE(root.value(QStringLiteral("path")).toString(), QStringLiteral("shell:RecycleBinFolder"));
    QVERIFY(root.value(QStringLiteral("recycleView")).toBool());
    QVERIFY(root.value(QStringLiteral("ok")).toBool());
    QVERIFY(root.value(QStringLiteral("entries")).isArray());
}

void TestCore::fileManagerServiceSortingSidebarAndMenus()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("zdir")));
    QFile fileB(d.filePath(QStringLiteral("b.txt")));
    QVERIFY(fileB.open(QIODevice::WriteOnly));
    fileB.write(QByteArray(5, 'b'));
    fileB.close();
    QFile fileA(d.filePath(QStringLiteral("a.txt")));
    QVERIFY(fileA.open(QIODevice::WriteOnly));
    fileA.write(QByteArray(100, 'a'));
    fileA.close();

    {
        Settings s;
        IconStore icons;
        FileManagerService svc(&icons, &s);
        svc.setSortKey(QStringLiteral("name"));
        svc.setSortDescending(false);
        const QString dir = FileManagerService::normalizeInputPath(dataDir.path());
        QVERIFY(svc.navigate(dir));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dir, 5000);
        auto *model = qobject_cast<FileListModel *>(svc.model());
        QVERIFY(model);
        QCOMPARE(model->count(), 3);
        // Directories first, then natural name order: a.txt, b.txt.
        QCOMPARE(model->index(0, 0).data(FileListModel::NameRole).toString(), QStringLiteral("zdir"));
        QCOMPARE(model->index(1, 0).data(FileListModel::NameRole).toString(), QStringLiteral("a.txt"));
        QCOMPARE(model->index(2, 0).data(FileListModel::NameRole).toString(), QStringLiteral("b.txt"));
        QCOMPARE(model->index(0, 0).data(FileListModel::IconKindRole).toString(), QStringLiteral("folder"));
        QCOMPARE(model->index(1, 0).data(FileListModel::IconKindRole).toString(), QStringLiteral("text"));
        QVERIFY(!model->index(0, 0).data(FileListModel::CreatedTextRole).toString().isEmpty());

        // Sort by size ascending -> dir, b(5), a(100); click again -> descending.
        svc.setSort(QStringLiteral("size"));
        QCOMPARE(svc.sortKey(), QStringLiteral("size"));
        QCOMPARE(svc.sortDescending(), false);
        QCOMPARE(model->index(1, 0).data(FileListModel::NameRole).toString(), QStringLiteral("b.txt"));
        QCOMPARE(model->index(2, 0).data(FileListModel::NameRole).toString(), QStringLiteral("a.txt"));
        svc.setSort(QStringLiteral("size"));
        QCOMPARE(svc.sortDescending(), true);
        QCOMPARE(model->index(1, 0).data(FileListModel::NameRole).toString(), QStringLiteral("a.txt"));
        svc.setSort(QStringLiteral("name"));
        QCOMPARE(svc.sortKey(), QStringLiteral("name"));
        QCOMPARE(model->index(1, 0).data(FileListModel::NameRole).toString(), QStringLiteral("a.txt"));

        // Quick access pin/unpin + sidebar sections.
        QVERIFY(!svc.isQuickAccessPinned(dir));
        svc.toggleQuickAccessPin(dir);
        QVERIFY(svc.isQuickAccessPinned(dir));
        QVERIFY(svc.sidebarModel().size() > 0);
        bool sawQuickHeader = false;
        bool sawFrequentHeader = false;
        bool sawQuickItem = false;
        bool sawFrequentItem = false;
        for (const QVariant &v : svc.sidebarModel()) {
            const QVariantMap m = v.toMap();
            const QString kind = m.value(QStringLiteral("kind")).toString();
            if (kind == QStringLiteral("header")
                && m.value(QStringLiteral("name")).toString() == QStringLiteral("快速访问"))
                sawQuickHeader = true;
            if (kind == QStringLiteral("header")
                && m.value(QStringLiteral("name")).toString() == QStringLiteral("经常访问"))
                sawFrequentHeader = true;
            if (kind == QStringLiteral("item")
                && m.value(QStringLiteral("path")).toString() == dir) {
                sawQuickItem = true;
            }
            if (kind == QStringLiteral("item")
                && m.value(QStringLiteral("path")).toString() == dir
                && m.contains(QStringLiteral("count")))
                sawFrequentItem = true;
        }
        QVERIFY(sawQuickHeader);
        QVERIFY(sawFrequentHeader);
        QVERIFY(sawQuickItem);
        QVERIFY(sawFrequentItem);

        // Quick access magnetic reorder persists the new order.
        const QVariantList quickBefore = svc.quickAccess();
        if (quickBefore.size() >= 2) {
            const QString firstName = quickBefore.at(0).toMap().value(QStringLiteral("path")).toString();
            const QString secondName = quickBefore.at(1).toMap().value(QStringLiteral("path")).toString();
            svc.moveQuickAccess(0, 1);
            const QVariantList quickAfter = svc.quickAccess();
            QCOMPARE(quickAfter.at(0).toMap().value(QStringLiteral("path")).toString(), secondName);
            QCOMPARE(quickAfter.at(1).toMap().value(QStringLiteral("path")).toString(), firstName);
            QCOMPARE(s.fileManagerQuickAccess().at(0), secondName);
        }
        svc.toggleQuickAccessPin(dir);
        QVERIFY(!svc.isQuickAccessPinned(dir));

        // Context-menu item models: item vs backdrop. Round 12: cold items and
        // Shell items live inside the top-level "显示更多选项" submenu.
        auto topIds = [&svc](const QString &path, bool backdrop) {
            QStringList ids;
            for (const QVariant &v : svc.contextMenuItems(path, backdrop))
                ids.append(v.toMap().value(QStringLiteral("id")).toString());
            return ids;
        };
        auto deepIds = [&svc](const QString &path, bool backdrop) {
            QStringList ids;
            for (const QVariant &v : svc.contextMenuItems(path, backdrop)) {
                const QVariantMap m = v.toMap();
                ids.append(m.value(QStringLiteral("id")).toString());
                for (const QVariant &sv : m.value(QStringLiteral("submenu")).toList())
                    ids.append(sv.toMap().value(QStringLiteral("id")).toString());
            }
            return ids;
        };
        const QStringList itemTop = topIds(dir, false);
        const QStringList itemIds = deepIds(dir, false);
        QVERIFY(itemTop.contains(QStringLiteral("open")));
        QVERIFY(itemTop.contains(QStringLiteral("copyPath")));
        QVERIFY(itemTop.contains(QStringLiteral("moreOptions")));
        QVERIFY(!itemTop.contains(QStringLiteral("pinQuick")));
        QVERIFY(!itemTop.contains(QStringLiteral("unlock")));
        QVERIFY(itemIds.contains(QStringLiteral("pinQuick")));
        QVERIFY(!itemIds.contains(QStringLiteral("compress")));
        QVERIFY(!itemIds.contains(QStringLiteral("unlock")));
        QVERIFY(!itemIds.contains(QStringLiteral("properties")));
        QVERIFY(!itemIds.contains(QStringLiteral("runAsAdmin")));
        const QStringList backdropTop = topIds(QString(), true);
        const QStringList backdropIds = deepIds(QString(), true);
        const QString txtPath = d.filePath(QStringLiteral("a.txt"));
        const QStringList txtIds = deepIds(txtPath, false);
        QVERIFY(txtIds.contains(QStringLiteral("open")));
        QVERIFY(txtIds.contains(QStringLiteral("copyPath")));
        QVERIFY(!txtIds.contains(QStringLiteral("properties")));
        QVERIFY(!txtIds.contains(QStringLiteral("compress")));

        QVERIFY(backdropTop.contains(QStringLiteral("newFolder")));
        QVERIFY(backdropTop.contains(QStringLiteral("refresh")));
        QVERIFY(backdropTop.contains(QStringLiteral("moreOptions")));
        QVERIFY(!backdropTop.contains(QStringLiteral("openTerminal")));
        QVERIFY(!backdropIds.contains(QStringLiteral("openTerminal")));
        QVERIFY(!backdropIds.contains(QStringLiteral("unlock")));

        // lnk item (even an empty one) still gets the regular file menu.
        const QString lnkPath = d.filePath(QStringLiteral("short.lnk"));
        QFile lnk(lnkPath);
        QVERIFY(lnk.open(QIODevice::WriteOnly));
        lnk.write("x");
        lnk.close();
        const QStringList lnkIds = deepIds(lnkPath, false);
        QVERIFY(lnkIds.contains(QStringLiteral("open")));
        QVERIFY(!lnkIds.contains(QStringLiteral("properties")));
        QVERIFY(!lnkIds.contains(QStringLiteral("compress")));

        // exe item exposes admin run / pin / location actions.
        const QString exePath = d.filePath(QStringLiteral("tool.exe"));
        QFile exe(exePath);
        QVERIFY(exe.open(QIODevice::WriteOnly));
        exe.write("MZ");
        exe.close();
        const QStringList exeIds = deepIds(exePath, false);
        QVERIFY(exeIds.contains(QStringLiteral("runAsAdmin")));
        QVERIFY(exeIds.contains(QStringLiteral("pinStart")));
        QVERIFY(exeIds.contains(QStringLiteral("pinTaskbar")));
        QVERIFY(exeIds.contains(QStringLiteral("lockApp")));
        QVERIFY(exeIds.contains(QStringLiteral("openLocation")));
        QVERIFY(lnkIds.contains(QStringLiteral("lockApp")));

        // Unlock opens automatically on conflicts; no Unlock menu entry remains.
        auto findItem = [](const QVariantList &list, const QString &id) {
            for (const QVariant &v : list) {
                if (v.toMap().value(QStringLiteral("id")).toString() == id)
                    return v.toMap();
            }
            return QVariantMap();
        };
        const QVariantList itemMenu = svc.contextMenuItems(txtPath, false);
        const QVariantMap moreItem = findItem(itemMenu, QStringLiteral("moreOptions"));
        QVERIFY(!moreItem.isEmpty());
        const QVariantList moreSub = moreItem.value(QStringLiteral("submenu")).toList();
        QVERIFY(findItem(moreSub, QStringLiteral("unlock")).isEmpty());
        auto findDeep = [&findItem, &svc](const QString &path, bool backdrop, const QString &id) {
            const QVariantList list = svc.contextMenuItems(path, backdrop);
            const QVariantMap direct = findItem(list, id);
            if (!direct.isEmpty())
                return direct;
            const QVariantMap more = findItem(list, QStringLiteral("moreOptions"));
            return findItem(more.value(QStringLiteral("submenu")).toList(), id);
        };
        QVERIFY(findDeep(QString(), true, QStringLiteral("unlock")).isEmpty());
        QVERIFY(findDeep(txtPath, false, QStringLiteral("unlock")).isEmpty());
        QVERIFY(!txtIds.contains(QStringLiteral("lockApp")));
        QVERIFY(!txtIds.contains(QStringLiteral("unlockMove")));
        QVERIFY(!txtIds.contains(QStringLiteral("unlockDelete")));
        QVERIFY(!txtIds.contains(QStringLiteral("unlockRename")));
        QCOMPARE(findDeep(exePath, false, QStringLiteral("lockApp"))
                     .value(QStringLiteral("label")).toString(),
                 QStringLiteral("设置应用锁"));
        QCOMPARE(findDeep(lnkPath, false, QStringLiteral("lockApp"))
                     .value(QStringLiteral("label")).toString(),
                 QStringLiteral("设置应用锁"));

        QSignalSpy lockSpy(&svc, &FileManagerService::lockAppRequested);
        svc.invokeContextMenu(QStringLiteral("lockApp"), exePath);
        QCOMPARE(lockSpy.count(), 1);
        QCOMPARE(lockSpy.at(0).at(0).toString(), exePath);

        // R0.1: openLocation / navigate use Win32 attributes so .lnk jumps too.
        const QString subDir = FileManagerService::normalizeInputPath(
            d.filePath(QStringLiteral("zdir")));
        QVERIFY(svc.navigate(subDir));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == subDir, 5000);
        svc.invokeContextMenu(QStringLiteral("openLocation"), lnkPath);
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dir, 5000);
        QCOMPARE(model->selectedCount(), 1);
        QCOMPARE(QFileInfo(model->selectedPaths().values().value(0)).fileName(),
                 QStringLiteral("short.lnk"));

        QVERIFY(svc.navigate(subDir));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == subDir, 5000);
        svc.invokeContextMenu(QStringLiteral("openLocation"), exePath);
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dir, 5000);
        QCOMPARE(model->selectedCount(), 1);
        QCOMPARE(QFileInfo(model->selectedPaths().values().value(0)).fileName(),
                 QStringLiteral("tool.exe"));

        QVERIFY(svc.navigate(subDir));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == subDir, 5000);
        QVERIFY(svc.navigate(lnkPath));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dir, 5000);
        QCOMPARE(model->selectedCount(), 1);
        QCOMPARE(QFileInfo(model->selectedPaths().values().value(0)).fileName(),
                 QStringLiteral("short.lnk"));

        // openLocation on a real .lnk jumps to the target's folder and selects it.
        QVERIFY(d.mkdir(QStringLiteral("targetdir")));
        const QString targetExe = QDir::toNativeSeparators(d.filePath(QStringLiteral("targetdir/app.exe")));
        QFile targetFile(targetExe);
        QVERIFY(targetFile.open(QIODevice::WriteOnly));
        targetFile.write("MZ");
        targetFile.close();
        const QString realLnk = QDir::toNativeSeparators(d.filePath(QStringLiteral("real.lnk")));
        IShellLinkW *shellLink = nullptr;
        QVERIFY(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&shellLink))));
        shellLink->SetPath(reinterpret_cast<LPCWSTR>(targetExe.utf16()));
        IPersistFile *persist = nullptr;
        QVERIFY(SUCCEEDED(shellLink->QueryInterface(IID_PPV_ARGS(&persist))));
        QVERIFY(SUCCEEDED(persist->Save(reinterpret_cast<LPCOLESTR>(realLnk.utf16()), TRUE)));
        persist->Release();
        shellLink->Release();
        QVERIFY(svc.navigate(subDir));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == subDir, 5000);
        svc.invokeContextMenu(QStringLiteral("openLocation"), realLnk);
        const QString targetDir = FileManagerService::normalizeInputPath(
            d.filePath(QStringLiteral("targetdir")));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == targetDir, 5000);
        QCOMPARE(model->selectedCount(), 1);
        QCOMPARE(QFileInfo(model->selectedPaths().values().value(0)).fileName(),
                 QStringLiteral("app.exe"));
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::fileManagerSearchFilter()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("docs")));
    for (const QString &name : {QStringLiteral("alpha.txt"), QStringLiteral("beta.txt"),
                                QStringLiteral("gamma.log")}) {
        QFile f(d.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(4, 'x'));
        f.close();
    }

    Settings s;
    IconStore icons;
    FileManagerService svc(&icons, &s);
    svc.setSortKey(QStringLiteral("name"));
    svc.setSortDescending(false);
    const QString dir = FileManagerService::normalizeInputPath(dataDir.path());
    QVERIFY(svc.navigate(dir));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dir, 5000);
    auto *model = qobject_cast<FileListModel *>(svc.model());
    QVERIFY(model);
    QCOMPARE(model->count(), 4);

    QSignalSpy querySpy(&svc, &FileManagerService::searchQueryChanged);

    // Current-folder filter: case-insensitive substring over the loaded entries.
    svc.setSearchQuery(QStringLiteral("txt"));
    QCOMPARE(svc.searchQuery(), QStringLiteral("txt"));
    QCOMPARE(querySpy.count(), 1);
    QCOMPARE(model->count(), 2);
    QCOMPARE(model->totalCount(), 4);
    QCOMPARE(model->index(0, 0).data(FileListModel::NameRole).toString(), QStringLiteral("alpha.txt"));
    QCOMPARE(model->index(1, 0).data(FileListModel::NameRole).toString(), QStringLiteral("beta.txt"));
    QVERIFY(svc.statusText().contains(QStringLiteral("2 项")));
    QVERIFY(svc.statusText().contains(QStringLiteral("共 4 项")));
    QCOMPARE(QFileInfo(svc.rowPath(0)).fileName(), QStringLiteral("alpha.txt"));

    // Select-all only picks visible rows.
    svc.selectAll();
    QCOMPARE(svc.selectedCount(), 2);
    QVERIFY(svc.selectedPaths().contains(model->entryAt(0)->path));
    QVERIFY(svc.selectedPaths().contains(model->entryAt(1)->path));

    // No match: empty view, selection pruned, status shows 0 of total.
    svc.setSearchQuery(QStringLiteral("zzz"));
    QCOMPARE(querySpy.count(), 2);
    QCOMPARE(model->count(), 0);
    QCOMPARE(model->totalCount(), 4);
    QCOMPARE(svc.selectedCount(), 0);
    QVERIFY(svc.statusText().startsWith(QStringLiteral("0 项（共 4 项）")));

    // Clearing restores every entry.
    svc.setSearchQuery(QStringLiteral(""));
    QCOMPARE(querySpy.count(), 3);
    QCOMPARE(model->count(), 4);
    QVERIFY(svc.statusText().startsWith(QStringLiteral("4 项")));

    // Refresh in place keeps the active filter.
    svc.setSearchQuery(QStringLiteral("gamma"));
    QCOMPARE(model->count(), 1);
    svc.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading(), 5000);
    QCOMPARE(svc.searchQuery(), QStringLiteral("gamma"));
    QCOMPARE(model->count(), 1);
    QCOMPARE(model->index(0, 0).data(FileListModel::NameRole).toString(), QStringLiteral("gamma.log"));

    // Navigating to another directory clears the filter and emits the change.
    const int beforeNav = querySpy.count();
    const QString subDir = FileManagerService::normalizeInputPath(d.filePath(QStringLiteral("docs")));
    QVERIFY(svc.navigate(subDir));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == subDir, 5000);
    QVERIFY(svc.searchQuery().isEmpty());
    QCOMPARE(querySpy.count(), beforeNav + 1);
    QCOMPARE(model->count(), 0);

    svc.back();
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dir, 5000);
    QVERIFY(svc.searchQuery().isEmpty());
    QCOMPARE(model->count(), 4);

    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::fileManagerHiddenIconAndAdminRun()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QTemporaryDir iconDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    QVERIFY(iconDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QDir d(dataDir.path());
    const QString txtPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("note.txt")));
    QFile f(txtPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("hello");
    f.close();
    const QString exePath = QDir::toNativeSeparators(d.filePath(QStringLiteral("tool.exe")));
    QFile exe(exePath);
    QVERIFY(exe.open(QIODevice::WriteOnly));
    exe.write("MZ");
    exe.close();

    {
        Settings s;
        IconStore icons;
        FileManagerService svc(&icons, &s);
        const QString dir = FileManagerService::normalizeInputPath(dataDir.path());
        QVERIFY(svc.navigate(dir));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dir, 5000);
        auto *model = qobject_cast<FileListModel *>(svc.model());
        QVERIFY(model);
        QCOMPARE(model->count(), 2);

        auto menuItem = [&svc](const QString &path, const QString &id) {
            for (const QVariant &v : svc.contextMenuItems(path, false)) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("id")).toString() == id)
                    return m;
                for (const QVariant &sv : m.value(QStringLiteral("submenu")).toList()) {
                    const QVariantMap sm = sv.toMap();
                    if (sm.value(QStringLiteral("id")).toString() == id)
                        return sm;
                }
            }
            return QVariantMap();
        };

        const QVariantMap hideItem = menuItem(txtPath, QStringLiteral("hideFile"));
        QCOMPARE(hideItem.value(QStringLiteral("label")).toString(), QStringLiteral("隐藏文件"));
        QCOMPARE(hideItem.value(QStringLiteral("checked")).toBool(), false);
        const QVariantMap iconItem = menuItem(txtPath, QStringLiteral("changeIcon"));
        QCOMPARE(iconItem.value(QStringLiteral("label")).toString(), QStringLiteral("更改图标"));
        // Folders also expose changeIcon + hideFile.
        QVERIFY(!menuItem(dir, QStringLiteral("hideFile")).isEmpty());
        QVERIFY(!menuItem(dir, QStringLiteral("changeIcon")).isEmpty());

        auto iconOf = [model](const QString &name) {
            for (int r = 0; r < model->count(); ++r) {
                if (model->index(r, 0).data(FileListModel::NameRole).toString() == name)
                    return model->index(r, 0).data(FileListModel::IconKindRole).toString();
            }
            return QString();
        };
        auto iconFileOf = [model](const QString &name) {
            for (int r = 0; r < model->count(); ++r) {
                if (model->index(r, 0).data(FileListModel::NameRole).toString() == name)
                    return model->index(r, 0).data(FileListModel::IconFileRole).toString();
            }
            return QString();
        };
        const QString icoPath = QDir::toNativeSeparators(
            QDir(iconDir.path()).filePath(QStringLiteral("custom.ico")));
        QFile icoFile(icoPath);
        QVERIFY(icoFile.open(QIODevice::WriteOnly));
        icoFile.write("ICO");
        icoFile.close();
        svc.setCustomIcon(txtPath, icoPath);
        QCOMPARE(svc.customIconFor(txtPath), icoPath);
        QCOMPARE(s.fileManagerCustomIcons().size(), 1);
        QCOMPARE(iconFileOf(QStringLiteral("note.txt")),
                 QUrl::fromLocalFile(icoPath).toString());
        QVERIFY(!menuItem(txtPath, QStringLiteral("resetIcon")).isEmpty());
        svc.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading(), 5000);
        QCOMPARE(iconFileOf(QStringLiteral("note.txt")),
                 QUrl::fromLocalFile(icoPath).toString());
        svc.invokeContextMenu(QStringLiteral("resetIcon"), txtPath);
        QCOMPARE(svc.customIconFor(txtPath), QString());
        QCOMPARE(iconFileOf(QStringLiteral("note.txt")), QString());
        QCOMPARE(iconOf(QStringLiteral("note.txt")), QStringLiteral("text"));
        QVERIFY(menuItem(txtPath, QStringLiteral("resetIcon")).isEmpty());

        // "保持管理员方式运行" is now a persistent checkable attribute of the file;
        // single-run is Ctrl+Shift+double-click (no menu item).
        QCOMPARE(menuItem(exePath, QStringLiteral("runAsAdmin"))
                     .value(QStringLiteral("label")).toString(),
                 QStringLiteral("保持管理员方式运行"));
        QCOMPARE(menuItem(exePath, QStringLiteral("runAsAdmin"))
                     .value(QStringLiteral("checked")).toBool(), false);
        QVERIFY(menuItem(exePath, QStringLiteral("runAsAdminOnce")).isEmpty());
        QVERIFY(!svc.runAsAdminOnce(txtPath));
        svc.invokeContextMenu(QStringLiteral("runAsAdmin"), exePath);
        QCOMPARE(svc.isAdminRun(exePath), true);
        QCOMPARE(s.fileManagerAdminRun().size(), 1);
        QCOMPARE(menuItem(exePath, QStringLiteral("runAsAdmin"))
                     .value(QStringLiteral("checked")).toBool(), true);
        svc.invokeContextMenu(QStringLiteral("runAsAdmin"), exePath);
        QCOMPARE(svc.isAdminRun(exePath), false);
        QCOMPARE(s.fileManagerAdminRun().size(), 0);

        // Marquee/smudge snapshot selection API (replaces selection by paths).
        svc.setSelectedPaths({txtPath});
        QCOMPARE(svc.selectedCount(), 1);
        QVERIFY(svc.isPathSelected(txtPath));
        svc.setSelectedPaths({txtPath, QStringLiteral("C:\\does-not-exist")});
        QCOMPARE(svc.selectedCount(), 1);
        svc.setSelectedPaths({});
        QCOMPARE(svc.selectedCount(), 0);

        // File cards use the associated application icon (Shell file type
        // icon) while folders keep their self-drawn glyph.
        {
            QVector<FileEntry> iconEntries;
            FileEntry entry;
            entry.name = QStringLiteral("note.txt");
            entry.path = txtPath;
            entry.extension = QStringLiteral("txt");
            iconEntries.push_back(entry);
            FileEntry folderEntry;
            folderEntry.name = QStringLiteral("folder");
            folderEntry.path = QDir(dataDir.path()).filePath(QStringLiteral("folder"));
            folderEntry.isDir = true;
            iconEntries.push_back(folderEntry);
            IconStore typeIcons;
            FileManagerService::applyShellFileIcons(&typeIcons, iconEntries);
            QVERIFY(!iconEntries.at(0).iconKey.isEmpty());
            QVERIFY(typeIcons.contains(iconEntries.at(0).iconKey));
            QVERIFY(iconEntries.at(1).iconKey.isEmpty());
        }

        // "隐藏文件" toggles FILE_ATTRIBUTE_HIDDEN; hidden entries are filtered by default.
        svc.invokeContextMenu(QStringLiteral("hideFile"), txtPath);
        DWORD attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(txtPath.utf16()));
        QVERIFY(attrs != INVALID_FILE_ATTRIBUTES);
        QVERIFY((attrs & FILE_ATTRIBUTE_HIDDEN) != 0);
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading(), 5000);
        QCOMPARE(model->count(), 1);
        QCOMPARE(menuItem(txtPath, QStringLiteral("hideFile"))
                     .value(QStringLiteral("checked")).toBool(), true);

        // Turning on 显示隐藏文件 lists it again, marked hidden (dimmed card).
        s.setFileManagerShowHidden(true);
        QVERIFY(s.fileManagerShowHidden());
        svc.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading(), 5000);
        QCOMPARE(model->count(), 2);
        bool sawHidden = false;
        for (int r = 0; r < model->count(); ++r) {
            if (model->index(r, 0).data(FileListModel::NameRole).toString() == QStringLiteral("note.txt"))
                sawHidden = model->index(r, 0).data(FileListModel::HiddenRole).toBool();
        }
        QVERIFY(sawHidden);

        // Toggle back to visible.
        svc.invokeContextMenu(QStringLiteral("hideFile"), txtPath);
        attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(txtPath.utf16()));
        QVERIFY(attrs != INVALID_FILE_ATTRIBUTES);
        QVERIFY((attrs & FILE_ATTRIBUTE_HIDDEN) == 0);
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading(), 5000);
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::weatherCityMapping()
{
    QCOMPARE(weather::cityCodeForText(QStringLiteral("天津")), QStringLiteral("101030100"));
    QCOMPARE(weather::cityCodeForText(QStringLiteral("天津市")), QStringLiteral("101030100"));
    QCOMPARE(weather::cityCodeForText(QStringLiteral("101010100")), QStringLiteral("101010100"));
    QCOMPARE(weather::cityCodeForText(QStringLiteral("不存在")), QString());
    QCOMPARE(weather::cityNameForCode(QStringLiteral("101280301")), QStringLiteral("惠州"));

    // Nominatim for 天津西青区: city=西青区 (no match), state=天津市.
    QJsonObject address;
    address.insert(QStringLiteral("city"), QStringLiteral("西青区"));
    address.insert(QStringLiteral("state"), QStringLiteral("天津市"));
    QCOMPARE(weather::cityCodeForAddress(address, QStringLiteral("精武镇, 西青区, 天津市, 中国")),
             QStringLiteral("101030100"));

    // City field wins over province name (吉林 vs 长春).
    QJsonObject jilin;
    jilin.insert(QStringLiteral("city"), QStringLiteral("长春市"));
    jilin.insert(QStringLiteral("state"), QStringLiteral("吉林省"));
    QCOMPARE(weather::cityCodeForAddress(jilin, QString()), QStringLiteral("101060101"));

    QCOMPARE(weather::glyphForType(QStringLiteral("晴")), QString(QChar(0xE706)));
    QCOMPARE(weather::glyphForType(QStringLiteral("小雨")), QString(QChar(0xE753)));
}

void TestCore::weatherWlocProtocol()
{
    const QByteArray request = weather::buildWlocRequest(
        {QStringLiteral("F0:1B:24:0B:B5:FF"), QStringLiteral("aa:bb:cc:dd:ee:ff")});
    QVERIFY(request.startsWith(QByteArray("\x00\x01\x00\x05" "en_US", 9)));
    QVERIFY(request.contains("f0:1b:24:0b:b5:ff"));
    QVERIFY(request.contains("aa:bb:cc:dd:ee:ff"));

    auto varint = [](quint64 value) {
        QByteArray out;
        while (value >= 0x80) {
            out.append(char((value & 0x7F) | 0x80));
            value >>= 7;
        }
        out.append(char(value));
        return out;
    };
    auto bytesField = [&varint](int field, const QByteArray &payload) {
        QByteArray out;
        out.append(char((field << 3) | 2));
        out.append(varint(quint64(payload.size())));
        out.append(payload);
        return out;
    };

    const qint64 lat = 3907504100LL; // 39.075041
    const qint64 lon = 11711103800LL; // 117.111038
    QByteArray loc;
    loc.append(char((1 << 3) | 0));
    loc.append(varint(quint64(lat)));
    loc.append(char((2 << 3) | 0));
    loc.append(varint(quint64(lon)));
    QByteArray device;
    device.append(bytesField(1, QByteArray("aa:bb:cc:dd:ee:ff")));
    device.append(bytesField(2, loc));
    QByteArray body(10, '\0');
    body.append(bytesField(2, device));

    const QList<weather::Coordinates> points = weather::parseWlocResponse(body);
    QCOMPARE(points.size(), 1);
    QVERIFY(qAbs(points.first().latitude - 39.075041) < 1e-6);
    QVERIFY(qAbs(points.first().longitude - 117.111038) < 1e-6);

    const weather::Coordinates median = weather::medianCoordinates(
        {{1.0, 2.0}, {3.0, 4.0}, {5.0, 10.0}});
    QCOMPARE(median.latitude, 3.0);
    QCOMPARE(median.longitude, 4.0);
}

void TestCore::stateServiceValidationOrderingAndMigration()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("states.json"));
    StateService service(path);
    QVERIFY(service.entries().isEmpty());

    QVERIFY(!service.addState(QStringLiteral("2026-02-30"), QStringLiteral("x"),
                              QStringLiteral("happy")));
    QVERIFY(!service.addState(QStringLiteral("2026-12-16"), QStringLiteral("x"),
                              QStringLiteral("not-a-state")));
    QVERIFY(service.entries().isEmpty());

    QVERIFY(service.addState(QStringLiteral("2026-12-16"), QStringLiteral("第一"),
                             QStringLiteral("happy")));
    QVERIFY(service.addState(QStringLiteral("2026-12-16"), QStringLiteral("第二"),
                             QStringLiteral("calm")));
    QVERIFY(service.addState(QStringLiteral("2026-12-16"), QStringLiteral("第三"),
                             QStringLiteral("focused")));
    QVERIFY(service.addState(QStringLiteral("2026-12-15"), QStringLiteral("前一天"),
                             QStringLiteral("excited")));
    QCOMPARE(service.entries().size(), 4);
    auto idsForDate = [&](const QString &date) {
        QStringList ids;
        for (const QVariant &v : service.entries()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("date")).toString() == date)
                ids.append(m.value(QStringLiteral("id")).toString());
        }
        return ids;
    };
    const QStringList order0 = idsForDate(QStringLiteral("2026-12-16"));
    QCOMPARE(order0.size(), 3);

    // Move down / up within the same date.
    QVERIFY(service.moveState(order0.at(0), 1));
    const QStringList order1 = idsForDate(QStringLiteral("2026-12-16"));
    QCOMPARE(order1.at(0), order0.at(1));
    QCOMPARE(order1.at(1), order0.at(0));
    QVERIFY(service.moveState(order1.at(1), -1));
    const QStringList order2 = idsForDate(QStringLiteral("2026-12-16"));
    QCOMPARE(order2, order0);
    QVERIFY(!service.moveState(order2.at(0), -1)); // already at top

    // Pin to top.
    QVERIFY(service.pinState(order2.at(2)));
    const QStringList order3 = idsForDate(QStringLiteral("2026-12-16"));
    QCOMPARE(order3.at(0), order2.at(2));
    QVERIFY(!service.pinState(order3.at(0))); // already pinned

    // Update title/state; reload persistence.
    const QString firstId = order3.at(0);
    QVERIFY(service.updateState(firstId, QStringLiteral("2026-12-16"), QStringLiteral("改名"),
                                QStringLiteral("angry")));
    QVERIFY(!service.updateState(QStringLiteral("missing"), QStringLiteral("2026-12-16"),
                                 QStringLiteral("x"), QStringLiteral("happy")));
    StateService reloaded(path);
    QCOMPARE(reloaded.entries().size(), 4);
    QCOMPARE(reloaded.entries().at(1).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("改名"));
    QCOMPARE(reloaded.entries().at(1).toMap().value(QStringLiteral("state")).toString(),
             QStringLiteral("angry"));
    QVERIFY(reloaded.removeState(firstId));
    QCOMPARE(reloaded.entries().size(), 3);
    QCOMPARE(StateService::labelForState(QStringLiteral("calm")), QStringLiteral("平静"));
    QCOMPARE(StateService::accentForState(QStringLiteral("calm")), QStringLiteral("cyan"));

    // Legacy schedules.json (v2 state field and v1 color field) migrates preserving
    // date/title/state and ordering by the old start time.
    QTemporaryDir legacyDir;
    QVERIFY(legacyDir.isValid());
    const QString legacyFile = QDir(legacyDir.path()).filePath(QStringLiteral("schedules.json"));
    QFile legacy(legacyFile);
    QVERIFY(legacy.open(QIODevice::WriteOnly | QIODevice::Truncate));
    legacy.write(R"({"version":2,"events":[
        {"id":"late","date":"2026-12-20","start":"14:00","end":"15:00","title":"下午","state":"calm"},
        {"id":"early","date":"2026-12-20","start":"09:00","end":"10:00","title":"上午","state":"happy"},
        {"id":"old","date":"2026-12-20","start":"12:00","end":"13:00","title":"旧","color":"cobalt"}
    ]})");
    legacy.close();
    const QString migratedPath = QDir(legacyDir.path()).filePath(QStringLiteral("states.json"));
    StateService migrated(migratedPath);
    QCOMPARE(migrated.entries().size(), 3);
    QCOMPARE(migrated.entries().at(0).toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("early"));
    QCOMPARE(migrated.entries().at(1).toMap().value(QStringLiteral("state")).toString(),
             QStringLiteral("focused"));
    QCOMPARE(migrated.entries().at(1).toMap().value(QStringLiteral("order")).toInt(), 1);
    QCOMPARE(migrated.entries().at(2).toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("late"));
    QVERIFY(QFile::exists(legacyFile));
    QVERIFY(QFile::exists(migratedPath));
}

void TestCore::routineServiceRecurrenceCompletionAndSnooze()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Static helpers.
    QCOMPARE(RoutineService::resolveOnceDate(QStringLiteral("09:00"),
                                             QDateTime(QDate(2026, 12, 17), QTime(8, 0))),
             QStringLiteral("2026-12-17"));
    QCOMPARE(RoutineService::resolveOnceDate(QStringLiteral("09:00"),
                                             QDateTime(QDate(2026, 12, 17), QTime(10, 0))),
             QStringLiteral("2026-12-18"));
    QCOMPARE(RoutineService::repeatLabel(QStringLiteral("weekdays"), {}),
             QStringLiteral("工作日"));
    QCOMPARE(RoutineService::repeatLabel(QStringLiteral("custom"), {1, 3, 5}),
             QStringLiteral("周一三五"));

    // Validation.
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-validate.json"));
        RoutineService service(path);
        QVERIFY(service.routines().isEmpty());
        QVERIFY(!service.addRoutine(QStringLiteral("  "), QStringLiteral("09:00"),
                                    QStringLiteral("daily"), QString(), {}));
        QVERIFY(!service.addRoutine(QStringLiteral("x"), QStringLiteral("25:00"),
                                    QStringLiteral("daily"), QString(), {}));
        QVERIFY(!service.addRoutine(QStringLiteral("x"), QStringLiteral("09:00"),
                                    QStringLiteral("bogus"), QString(), {}));
        QVERIFY(!service.addRoutine(QStringLiteral("x"), QStringLiteral("09:00"),
                                    QStringLiteral("custom"), QString(), {}));
        QVERIFY(!service.addRoutine(QStringLiteral("x"), QStringLiteral("09:00"),
                                    QStringLiteral("once"), QStringLiteral("2020-01-01"), {}));
        QVERIFY(service.addRoutine(QStringLiteral("x"), QStringLiteral("09:00"),
                                   QStringLiteral("custom"), QString(), {1, 3, 5}));
        QVariantMap row = service.routines().at(0).toMap();
        QCOMPARE(row.value(QStringLiteral("repeatLabel")).toString(), QStringLiteral("周一三五"));
        QCOMPARE(row.value(QStringLiteral("time")).toString(), QStringLiteral("09:00"));
    }

    // Daily recurrence: fires once, completes today's occurrence, resets next day.
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-daily.json"));
        RoutineService service(path);
        const QDate day(2026, 12, 20);
        service.tick(QDateTime(day, QTime(7, 0)));
        QVERIFY(service.addRoutine(QStringLiteral("起床"), QStringLiteral("08:00"),
                                   QStringLiteral("daily"), QString(), {}));
        const QString id = service.routines().at(0).toMap().value(QStringLiteral("id")).toString();
        service.tick(QDateTime(day, QTime(8, 0, 10)));
        QCOMPARE(service.activeReminders().size(), 1);
        service.tick(QDateTime(day, QTime(8, 0, 30)));
        QCOMPARE(service.activeReminders().size(), 1);
        QVERIFY(service.completeReminder(id));
        QVERIFY(service.activeReminders().isEmpty());
        QCOMPARE(service.routines().at(0).toMap().value(QStringLiteral("lastDoneDate")).toString(),
                 QStringLiteral("2026-12-20"));
        service.tick(QDateTime(day, QTime(8, 0, 40)));
        QVERIFY(service.activeReminders().isEmpty());
        service.tick(QDateTime(day.addDays(1), QTime(8, 0, 10)));
        QCOMPARE(service.activeReminders().size(), 1);
    }

    // Weekdays / weekends / custom day matching + catch-up after a long gap.
    {
        RoutineService service(QDir(dir.path()).filePath(QStringLiteral("routines-weekday.json")));
        service.tick(QDateTime(QDate(2026, 12, 19), QTime(7, 0))); // Saturday
        QVERIFY(service.addRoutine(QStringLiteral("工作日提醒"), QStringLiteral("09:00"),
                                   QStringLiteral("weekdays"), QString(), {}));
        service.tick(QDateTime(QDate(2026, 12, 19), QTime(9, 0, 10)));
        QVERIFY(service.activeReminders().isEmpty());
        service.tick(QDateTime(QDate(2026, 12, 21), QTime(9, 0, 10))); // Monday
        QCOMPARE(service.activeReminders().size(), 1);
    }
    {
        RoutineService service(QDir(dir.path()).filePath(QStringLiteral("routines-weekend.json")));
        service.tick(QDateTime(QDate(2026, 12, 18), QTime(7, 0))); // Friday
        QVERIFY(service.addRoutine(QStringLiteral("周末提醒"), QStringLiteral("10:00"),
                                   QStringLiteral("weekends"), QString(), {}));
        service.tick(QDateTime(QDate(2026, 12, 19), QTime(10, 0, 10))); // Saturday
        QCOMPARE(service.activeReminders().size(), 1);
    }
    {
        RoutineService service(QDir(dir.path()).filePath(QStringLiteral("routines-custom.json")));
        service.tick(QDateTime(QDate(2026, 12, 21), QTime(7, 0))); // Monday
        QVERIFY(service.addRoutine(QStringLiteral("自定义"), QStringLiteral("11:00"),
                                   QStringLiteral("custom"), QString(), {3})); // Wednesday
        service.tick(QDateTime(QDate(2026, 12, 22), QTime(11, 0, 10))); // Tuesday
        QVERIFY(service.activeReminders().isEmpty());
        service.tick(QDateTime(QDate(2026, 12, 23), QTime(11, 0, 10))); // Wednesday
        QCOMPARE(service.activeReminders().size(), 1);
    }
    {
        // Catch-up: app slept across the scheduled time.
        RoutineService service(QDir(dir.path()).filePath(QStringLiteral("routines-catchup.json")));
        service.tick(QDateTime(QDate(2026, 12, 20), QTime(7, 0)));
        QVERIFY(service.addRoutine(QStringLiteral("补提醒"), QStringLiteral("08:00"),
                                   QStringLiteral("daily"), QString(), {}));
        service.tick(QDateTime(QDate(2026, 12, 20), QTime(9, 30)));
        QCOMPARE(service.activeReminders().size(), 1);
    }

    // Shutdown catch-up: the persisted watermark lets the next launch mark the
    // missed occurrence instead of dropping it silently, and stays silent.
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-offline.json"));
        const QDate day = QDate::currentDate().addDays(-2);
        QString id;
        {
            RoutineService service(path);
            service.tick(QDateTime(day, QTime(7, 0)));
            QVERIFY(service.addRoutine(QStringLiteral("关机错过"), QStringLiteral("08:00"),
                                       QStringLiteral("daily"), QString(), {}));
            id = service.routines().at(0).toMap().value(QStringLiteral("id")).toString();
            service.tick(QDateTime(day, QTime(7, 30)));
            service.stop();
        }
        bool triggered = false;
        RoutineService relaunched(path);
        QObject::connect(&relaunched, &RoutineService::reminderTriggered,
                         [&triggered]() { triggered = true; });
        QVERIFY(relaunched.activeReminders().isEmpty());
        relaunched.tick(QDateTime(day, QTime(9, 30)));
        QVERIFY(!triggered);
        const QVariantList active = relaunched.activeReminders();
        QCOMPARE(active.size(), 1);
        const QVariantMap row = active.at(0).toMap();
        QVERIFY(row.value(QStringLiteral("missed")).toBool());
        QCOMPARE(row.value(QStringLiteral("missedAt")).toString(),
                 day.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T08:00:00"));
        QVERIFY(row.value(QStringLiteral("body")).toString().contains(QStringLiteral("错过")));
        // A second tick must not duplicate or re-ring the missed entry.
        relaunched.tick(QDateTime(day, QTime(9, 31)));
        QCOMPARE(relaunched.activeReminders().size(), 1);
        // Dismissing clears the missed entry and it never comes back on reboot.
        QVERIFY(relaunched.dismissMissed(id));
        QVERIFY(relaunched.activeReminders().isEmpty());
        QVERIFY(!relaunched.dismissMissed(id));
        RoutineService third(path);
        third.tick(QDateTime(day, QTime(10, 0)));
        QVERIFY(third.activeReminders().isEmpty());
    }

    // Sleep shorter than 10 minutes still fires normally (90s gap across 08:00).
    {
        RoutineService service(QDir(dir.path()).filePath(QStringLiteral("routines-boundary.json")));
        const QDate day = QDate::currentDate().addDays(-2);
        bool triggered = false;
        service.tick(QDateTime(day, QTime(7, 0)));
        QVERIFY(service.addRoutine(QStringLiteral("边界"), QStringLiteral("08:00"),
                                   QStringLiteral("daily"), QString(), {}));
        QObject::connect(&service, &RoutineService::reminderTriggered,
                         [&triggered]() { triggered = true; });
        service.tick(QDateTime(day, QTime(7, 59, 30)));
        service.tick(QDateTime(day, QTime(8, 1, 0))); // 90-second gap
        QVERIFY(triggered);
        const QVariantList active = service.activeReminders();
        QCOMPARE(active.size(), 1);
        QVERIFY(!active.at(0).toMap().value(QStringLiteral("missed")).toBool());
    }

    // Several shutdown days collapse to one missed entry per routine (latest).
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-multi-missed.json"));
        const QDate day = QDate::currentDate().addDays(-4);
        {
            RoutineService service(path);
            service.tick(QDateTime(day, QTime(7, 0)));
            QVERIFY(service.addRoutine(QStringLiteral("每日A"), QStringLiteral("08:00"),
                                       QStringLiteral("daily"), QString(), {}));
            QVERIFY(service.addRoutine(QStringLiteral("每日B"), QStringLiteral("09:00"),
                                       QStringLiteral("daily"), QString(), {}));
        }
        bool triggered = false;
        RoutineService relaunched(path);
        QObject::connect(&relaunched, &RoutineService::reminderTriggered,
                         [&triggered]() { triggered = true; });
        relaunched.tick(QDateTime(day.addDays(2), QTime(12, 0)));
        QVERIFY(!triggered);
        const QVariantList active = relaunched.activeReminders();
        QCOMPARE(active.size(), 2);
        for (const QVariant &v : active) {
            const QVariantMap m = v.toMap();
            QVERIFY(m.value(QStringLiteral("missed")).toBool());
            const QDateTime when = QDateTime::fromString(
                m.value(QStringLiteral("missedAt")).toString(), Qt::ISODate);
            QCOMPARE(when.date(), day.addDays(2));
        }
    }

    // A once reminder whose date passed while Tender was off is flagged missed,
    // can be renamed in place, and must be rescheduled to the future.
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-once-missed.json"));
        const QDate today = QDate::currentDate();
        const QDate dueDay = today.addDays(1);
        const QString dueText = dueDay.toString(QStringLiteral("yyyy-MM-dd"));
        const QDate missedDay = today.addDays(-1);
        const QString missedText = missedDay.toString(QStringLiteral("yyyy-MM-dd"));
        QString id;
        {
            RoutineService service(path);
            service.tick(QDateTime(today.addDays(-2), QTime(0, 0, 5)));
            QVERIFY(service.addRoutine(QStringLiteral("单次错过"), QStringLiteral("09:00"),
                                       QStringLiteral("once"), dueText, {}));
            id = service.routines().at(0).toMap().value(QStringLiteral("id")).toString();
            service.stop();
        }
        // Simulate the date passing while Tender was off: addRoutine refuses
        // past dates against the wall clock, so rewrite the saved date.
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QByteArray raw = file.readAll();
            file.close();
            raw.replace(dueText.toUtf8(), missedText.toUtf8());
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(raw);
            file.close();
        }
        RoutineService relaunched(path);
        relaunched.tick(QDateTime(today, QTime(11, 0)));
        QVariantMap row = relaunched.routines().at(0).toMap();
        QCOMPARE(row.value(QStringLiteral("missedAt")).toString(),
                 missedDay.toString(QStringLiteral("yyyy-MM-dd")) + QStringLiteral("T09:00:00"));
        QCOMPARE(relaunched.activeReminders().size(), 1);
        // Renaming keeps the past schedule and the missed flag...
        QVERIFY(relaunched.updateRoutine(id, QStringLiteral("改名"), QStringLiteral("09:00"),
                                        QStringLiteral("once"), missedText, {}));
        QVERIFY(!relaunched.routines().at(0).toMap()
                     .value(QStringLiteral("missedAt")).toString().isEmpty());
        // ...rescheduling to another past date is still rejected...
        const QString olderText = today.addDays(-3).toString(QStringLiteral("yyyy-MM-dd"));
        QVERIFY(!relaunched.updateRoutine(id, QStringLiteral("改名"), QStringLiteral("09:00"),
                                         QStringLiteral("once"), olderText, {}));
        // ...and rescheduling to the future clears the missed flag.
        const QString futureText = today.addDays(2).toString(QStringLiteral("yyyy-MM-dd"));
        QVERIFY(relaunched.updateRoutine(id, QStringLiteral("改名"), QStringLiteral("09:00"),
                                        QStringLiteral("once"), futureText, {}));
        row = relaunched.routines().at(0).toMap();
        QVERIFY(row.value(QStringLiteral("missedAt")).toString().isEmpty());
        QVERIFY(relaunched.activeReminders().isEmpty());
    }

    // A snooze that expires while Tender is off surfaces as missed too.
    {
        const QString path =
            QDir(dir.path()).filePath(QStringLiteral("routines-snooze-offline.json"));
        const QDateTime now = QDateTime::currentDateTime();
        const QDateTime target = now.addSecs(65);
        const QString time = target.time().toString(QStringLiteral("HH:mm"));
        QString id;
        {
            RoutineService service(path);
            QVERIFY(service.addRoutine(QStringLiteral("延后错过"), time,
                                       QStringLiteral("daily"), QString(), {}));
            id = service.routines().at(0).toMap().value(QStringLiteral("id")).toString();
            service.tick(target);
            QCOMPARE(service.activeReminders().size(), 1);
            QVERIFY(service.snoozeReminder(id, 10));
            QVERIFY(service.activeReminders().isEmpty());
            service.stop();
        }
        RoutineService relaunched(path);
        const QDateTime snoozed = QDateTime::fromString(
            relaunched.routines().at(0).toMap().value(QStringLiteral("snoozedUntil")).toString(),
            Qt::ISODate);
        QVERIFY(snoozed.isValid());
        bool triggered = false;
        QObject::connect(&relaunched, &RoutineService::reminderTriggered,
                         [&triggered]() { triggered = true; });
        relaunched.tick(snoozed.addSecs(30));
        QVERIFY(!triggered);
        const QVariantList active = relaunched.activeReminders();
        QCOMPARE(active.size(), 1);
        QVERIFY(active.at(0).toMap().value(QStringLiteral("missed")).toBool());
        QCOMPARE(active.at(0).toMap().value(QStringLiteral("missedAt")).toString(),
                 snoozed.toString(Qt::ISODate));
    }

    // Same-time one-shot routines sort by date ascending (earlier date first).
    {
        RoutineService service(QDir(dir.path()).filePath(QStringLiteral("routines-sort.json")));
        const QDate base = QDate::currentDate();
        const auto dayText = [base](int offset) {
            return base.addDays(offset).toString(QStringLiteral("yyyy-MM-dd"));
        };
        QVERIFY(service.addRoutine(QStringLiteral("以后"), QStringLiteral("10:00"),
                                   QStringLiteral("once"), dayText(30), {}));
        QVERIFY(service.addRoutine(QStringLiteral("更以后"), QStringLiteral("10:00"),
                                   QStringLiteral("once"), dayText(27), {}));
        QVERIFY(service.addRoutine(QStringLiteral("最近"), QStringLiteral("10:00"),
                                   QStringLiteral("once"), dayText(23), {}));
        const QVariantList rows = service.routines();
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("最近"));
        QCOMPARE(rows.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("更以后"));
        QCOMPARE(rows.at(2).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("以后"));
    }

    // Once routine: explicit date, completes permanently, default date = nearest.
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-once.json"));
        RoutineService service(path);
        // addRoutine validates once dates against the wall clock, so derive the
        // scheduled day from today instead of pinning a calendar date.
        const QDate dueDay = QDate::currentDate().addDays(2);
        const QString dueText = dueDay.toString(QStringLiteral("yyyy-MM-dd"));
        service.tick(QDateTime(dueDay.addDays(-1), QTime(7, 0)));
        auto byTitle = [](const QVariantList &list, const QString &title) {
            for (const QVariant &v : list) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("title")).toString() == title)
                    return m;
            }
            return QVariantMap();
        };
        QVERIFY(service.addRoutine(QStringLiteral("单次"), QStringLiteral("09:00"),
                                   QStringLiteral("once"), dueText, {}, true));
        const QString id = byTitle(service.routines(), QStringLiteral("单次"))
                               .value(QStringLiteral("id")).toString();
        QVERIFY(!byTitle(service.routines(), QStringLiteral("单次"))
                     .value(QStringLiteral("skipNext")).toBool());
        QVERIFY(!service.skipNextReminder(id));
        service.tick(QDateTime(dueDay, QTime(9, 0, 10)));
        QCOMPARE(service.activeReminders().size(), 1);
        QVERIFY(service.completeReminder(id));
        QCOMPARE(byTitle(service.routines(), QStringLiteral("单次"))
                     .value(QStringLiteral("completed")).toBool(),
                 true);
        service.tick(QDateTime(dueDay.addDays(1), QTime(9, 0, 10)));
        QVERIFY(service.activeReminders().isEmpty());
        RoutineService reloaded(path);
        QCOMPARE(reloaded.routines().size(), 1);
        QVERIFY(byTitle(reloaded.routines(), QStringLiteral("单次"))
                    .value(QStringLiteral("completed")).toBool());
    }
    {
        // Empty once date resolves to the nearest upcoming occurrence (today/tomorrow).
        RoutineService service(QDir(dir.path()).filePath(QStringLiteral("routines-default-date.json")));
        QVERIFY(service.addRoutine(QStringLiteral("默认单次"), QStringLiteral("09:00"),
                                   QStringLiteral("once"), QString(), {}));
        const QDate resolved = QDate::fromString(
            service.routines().at(0).toMap().value(QStringLiteral("date")).toString(),
            QStringLiteral("yyyy-MM-dd"));
        QVERIFY(resolved.isValid());
        const QDate today = QDate::currentDate();
        QVERIFY(resolved == today || resolved == today.addDays(1));
    }

    // "下次别叫我": skip only the next occurrence, then resume automatically.
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-skip.json"));
        RoutineService service(path);
        const QDate day(2026, 12, 20);
        service.tick(QDateTime(day, QTime(7, 0)));
        QVERIFY(service.addRoutine(QStringLiteral("闹钟"), QStringLiteral("08:00"),
                                   QStringLiteral("daily"), QString(), {}, true));
        const QString id = service.routines().at(0).toMap().value(QStringLiteral("id")).toString();
        service.tick(QDateTime(day, QTime(8, 0, 10)));
        QVERIFY(service.activeReminders().isEmpty());
        QVERIFY(!service.routines().at(0).toMap().value(QStringLiteral("skipNext")).toBool());
        service.tick(QDateTime(day.addDays(1), QTime(8, 0, 10)));
        QCOMPARE(service.activeReminders().size(), 1);
        // Skip next from a ringing reminder: hides it and skips the following occurrence.
        QVERIFY(service.skipNextReminder(id));
        QVERIFY(service.activeReminders().isEmpty());
        QVERIFY(service.routines().at(0).toMap().value(QStringLiteral("skipNext")).toBool());
        service.tick(QDateTime(day.addDays(2), QTime(8, 0, 10)));
        QVERIFY(service.activeReminders().isEmpty());
        QVERIFY(!service.routines().at(0).toMap().value(QStringLiteral("skipNext")).toBool());
        service.tick(QDateTime(day.addDays(3), QTime(8, 0, 10)));
        QCOMPARE(service.activeReminders().size(), 1);
    }

    // Two reminders active at once: completing one must leave the other active.
 {
 const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-multi.json"));
 RoutineService service(path);
 service.tick(QDateTime(QDate(2026, 12, 20), QTime(7, 0)));
 QVERIFY(service.addRoutine(QStringLiteral("第一个"), QStringLiteral("08:00"),
 QStringLiteral("daily"), QString(), {}));
 QVERIFY(service.addRoutine(QStringLiteral("第二个"), QStringLiteral("08:00"),
 QStringLiteral("daily"), QString(), {}));
 service.tick(QDateTime(QDate(2026, 12, 20), QTime(8, 0, 10)));
 QCOMPARE(service.activeReminders().size(), 2);
 const QVariantList active = service.activeReminders();
 const QString keepId = active.at(0).toMap().value(QStringLiteral("id")).toString();
 const QString doneId = active.at(1).toMap().value(QStringLiteral("id")).toString();
 QVERIFY(service.completeReminder(doneId));
 QCOMPARE(service.activeReminders().size(), 1);
 QCOMPARE(service.activeReminders().at(0).toMap().value(QStringLiteral("id")).toString(),
 keepId);
 }
 // Snooze: only sets snoozedUntil, preserves original time, re-fires after expiry.
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-snooze.json"));
        RoutineService service(path);
        const QDateTime now = QDateTime::currentDateTime();
        const QDateTime target = now.addSecs(65);
        const QString time = target.time().toString(QStringLiteral("HH:mm"));
        QVERIFY(service.addRoutine(QStringLiteral("延后测试"), time,
                                   QStringLiteral("daily"), QString(), {}));
        service.tick(target);
        QCOMPARE(service.activeReminders().size(), 1);
        const QString id = service.routines().at(0).toMap().value(QStringLiteral("id")).toString();
        QVERIFY(service.snoozeReminder(id, 10));
        QVERIFY(service.activeReminders().isEmpty());
        QVariantMap row = service.routines().at(0).toMap();
        QCOMPARE(row.value(QStringLiteral("time")).toString(), time);
        QVERIFY(!row.value(QStringLiteral("snoozedUntil")).toString().isEmpty());
        const QDateTime snoozed = QDateTime::fromString(
            row.value(QStringLiteral("snoozedUntil")).toString(), Qt::ISODate);
        service.tick(snoozed.addSecs(-60));
        QVERIFY(service.activeReminders().isEmpty());
        service.tick(snoozed.addSecs(1));
        QCOMPARE(service.activeReminders().size(), 1);
    }

    // Casual memo ("随手"): no time, never fires, completion persists, sorted after timed.
    {
        QCOMPARE(RoutineService::repeatLabel(QStringLiteral("memo"), {}),
                 QStringLiteral("随手"));
        const QString path = QDir(dir.path()).filePath(QStringLiteral("routines-memo.json"));
        RoutineService service(path);
        QVERIFY(!service.addRoutine(QStringLiteral(" "), QString(), QStringLiteral("memo"),
                                    QString(), {}));
        QVERIFY(service.addRoutine(QStringLiteral("晚上买牛奶"), QString(),
                                   QStringLiteral("memo"), QStringLiteral("2020-01-01"),
                                   {1, 2}, true));
        QVERIFY(service.addRoutine(QStringLiteral("八点开会"), QStringLiteral("08:00"),
                                   QStringLiteral("daily"), QString(), {}));
        const QVariantList rows = service.routines();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.at(0).toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("八点开会"));
        const QVariantMap memo = rows.at(1).toMap();
        QCOMPARE(memo.value(QStringLiteral("repeat")).toString(), QStringLiteral("memo"));
        QCOMPARE(memo.value(QStringLiteral("repeatLabel")).toString(), QStringLiteral("随手"));
        QCOMPARE(memo.value(QStringLiteral("time")).toString(), QString());
        QCOMPARE(memo.value(QStringLiteral("date")).toString(), QString());
        QVERIFY(memo.value(QStringLiteral("days")).toList().isEmpty());
        QVERIFY(!memo.value(QStringLiteral("skipNext")).toBool());
        const QString memoId = memo.value(QStringLiteral("id")).toString();

        bool triggered = false;
        QObject::connect(&service, &RoutineService::reminderTriggered,
                         [&triggered]() { triggered = true; });
        service.tick(QDateTime(QDate(2026, 12, 21), QTime(7, 59, 50)));
        service.tick(QDateTime(QDate(2026, 12, 21), QTime(8, 0, 10)));
        QCOMPARE(service.activeReminders().size(), 1);
        QCOMPARE(service.activeReminders().at(0).toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("八点开会"));
        QVERIFY(triggered);
        triggered = false;
        service.tick(QDateTime(QDate(2026, 12, 21), QTime(9, 30)));
        for (const QVariant &v : service.activeReminders()) {
            QCOMPARE(v.toMap().value(QStringLiteral("id")).toString() == memoId, false);
        }
        QVERIFY(!triggered);

        QVERIFY(!service.skipNextReminder(memoId));
        QVERIFY(service.setRoutineDone(memoId, true));
        QCOMPARE(service.routines().at(1).toMap().value(QStringLiteral("completed")).toBool(),
                 true);
        QCOMPARE(service.routines().at(1).toMap().value(QStringLiteral("doneToday")).toBool(),
                 true);
        RoutineService reloaded(path);
        QCOMPARE(reloaded.routines().size(), 2);
        QVERIFY(reloaded.routines().at(1).toMap().value(QStringLiteral("completed")).toBool());
        QVERIFY(reloaded.setRoutineDone(memoId, false));
        QVERIFY(!reloaded.routines().at(1).toMap().value(QStringLiteral("completed")).toBool());

        // Switching memo -> timed clears memo completion and requires a valid time.
        QVERIFY(!reloaded.updateRoutine(memoId, QStringLiteral("晚上买牛奶"), QString(),
                                        QStringLiteral("daily"), QString(), {}));
        QVERIFY(reloaded.updateRoutine(memoId, QStringLiteral("晚上买牛奶"), QStringLiteral("21:00"),
                                       QStringLiteral("daily"), QString(), {}));
        const QVariantMap converted = reloaded.routines().at(1).toMap();
        QCOMPARE(converted.value(QStringLiteral("time")).toString(), QStringLiteral("21:00"));
        QCOMPARE(converted.value(QStringLiteral("repeat")).toString(), QStringLiteral("daily"));
        QVERIFY(!converted.value(QStringLiteral("completed")).toBool());
    }
}


void TestCore::iconStoreBoundsMemoryWithLru()
{
    // Oversized images are stored downscaled so a single icon cannot dominate
    // the cache.
    {
        IconStore icons(/*budgetBytes*/ 300 * 1024, /*maxImageDimension*/ 64);
        QImage big(256, 256, QImage::Format_ARGB32_Premultiplied);
        big.fill(Qt::red);
        icons.setImage(QStringLiteral("i2_big"), big);
        QVERIFY(icons.contains(QStringLiteral("i2_big")));
        QCOMPARE(icons.image(QStringLiteral("i2_big")).width(), 64);
        QCOMPARE(icons.image(QStringLiteral("i2_big")).height(), 64);
        QVERIFY(icons.bytesUsed() <= 64LL * 64 * 4);
    }

    // Protected keys survive while regenerable file-browser thumbnails are
    // evicted least-recently-used to stay within the byte budget.
    {
        IconStore icons(/*budgetBytes*/ 100 * 1024, /*maxImageDimension*/ 64);
        QImage icon(64, 64, QImage::Format_ARGB32_Premultiplied);
        icon.fill(Qt::red);
        QImage thumb(64, 64, QImage::Format_ARGB32_Premultiplied);
        thumb.fill(Qt::blue);
        icons.setImage(QStringLiteral("i2_app"), icon);
        icons.setImage(QStringLiteral("dicon2_desktop"), icon);
        for (int i = 0; i < 20; ++i)
            icons.setImage(QStringLiteral("vthumb2:%1").arg(i), thumb);
        QVERIFY(icons.contains(QStringLiteral("i2_app")));
        QVERIFY(icons.contains(QStringLiteral("dicon2_desktop")));
        QVERIFY(icons.contains(QStringLiteral("vthumb2:19")));
        QVERIFY(!icons.contains(QStringLiteral("vthumb2:0")));
        QVERIFY(icons.bytesUsed() <= 100 * 1024);
    }
}

void TestCore::lockCryptoAndMatching()
{
    LockPinRecord record;
    record.iterations = 1000;
    record.salt = QByteArray::fromBase64("AAECAwQFBgcICQoLDA0ODw==");
    record.hash = QByteArray::fromBase64("bjhJERvo0wcGNCIGZuk8Vdv9dekj8001cWgFRkwKfq8=");
    QVERIFY(LockService::verifyRecord(record, QStringLiteral("123456")));
    QVERIFY(!LockService::verifyRecord(record, QStringLiteral("123457")));

    const LockPinRecord created = LockService::createRecord(QStringLiteral("aB3dE9"));
    QVERIFY(created.isValid());
    QCOMPARE(created.iterations, 200000);
    QVERIFY(LockService::verifyRecord(created, QStringLiteral("aB3dE9")));
    QVERIFY(!LockService::verifyRecord(created, QStringLiteral("aB3dE0")));

    QCOMPARE(LockService::normalizeRecovery(QStringLiteral("o1l- 2_3")), QStringLiteral("01123"));
    QCOMPARE(LockService::normalizeAnswer(QStringLiteral("  \uFF21\uFF22\uFF23\u3000 D ")),
             QStringLiteral("abc d"));
    QCOMPARE(LockService::canonicalizeAnswer(LockService::matrixQuestion(), QStringLiteral("2.25")),
             QStringLiteral("9/4"));
    QCOMPARE(LockService::canonicalizeAnswer(LockService::matrixQuestion(), QStringLiteral("9/4")),
             QStringLiteral("9/4"));
    QCOMPARE(LockService::canonicalizeAnswer(QStringLiteral("自定义"), QStringLiteral("  Hello  World ")),
             QStringLiteral("hello world"));

    QVERIFY(LockService::exeMatches(QStringLiteral("C:\\Tools\\App.exe"),
                                    QStringLiteral("\\\\?\\c:\\tools\\app.exe ")));
    QVERIFY(!LockService::exeMatches(QStringLiteral("C:\\Tools\\App.exe"),
                                     QStringLiteral("C:\\Tools\\Other.exe")));
    const QString winDir = qEnvironmentVariable("WINDIR", QStringLiteral("C:/Windows"));
    QVERIFY(LockService::exeMatches(QStringLiteral("%windir%\\System32\\Taskmgr.exe"),
                                    QDir(winDir).filePath(QStringLiteral("System32/Taskmgr.exe"))));
    QVERIFY(LockService::packageMatches(QStringLiteral("Microsoft.WindowsCalculator_8wekyb3d8bbwe!App"),
                                        QStringLiteral("microsoft.windowscalculator_8wekyb3d8bbwe!app")));
    QVERIFY(LockService::packageMatches(QStringLiteral("Microsoft.WindowsCalculator_8wekyb3d8bbwe"),
                                        QStringLiteral("Microsoft.WindowsCalculator_8wekyb3d8bbwe!App")));
    QVERIFY(!LockService::packageMatches(QStringLiteral("Other"), QStringLiteral("A!B")));
}

void TestCore::lockServiceSetupRulesAndPersistence()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    {
        LockService lock;
        QVERIFY(!lock.configured());
        QVERIFY(!lock.completeSetup(QStringLiteral("12345"), QStringLiteral("12345"),
                                    LockService::matrixQuestion(), QStringLiteral("9/4")));
        QVERIFY(!lock.completeSetup(QStringLiteral("123456"), QStringLiteral("123457"),
                                    LockService::matrixQuestion(), QStringLiteral("9/4")));
        QVERIFY(lock.completeSetup(QStringLiteral("123456"), QStringLiteral("123456"),
                                   LockService::matrixQuestion(), QStringLiteral("2.25")));
        QVERIFY(lock.configured());
        QVERIFY(lock.verifyPin(QStringLiteral("123456")));
        QVERIFY(!lock.verifyPin(QStringLiteral("654321")));
        QVERIFY(!lock.runningApps().isEmpty());
        QVERIFY(lock.verifyPin(QStringLiteral("123456")));
        QVERIFY(lock.addRule(QStringLiteral("exe"), QStringLiteral("C:\\Windows\\System32\\notepad.exe"),
                             QStringLiteral("记事本")));
        QVERIFY(!lock.addRule(QStringLiteral("exe"), QStringLiteral("c:/windows/system32/notepad.exe"),
                              QStringLiteral("重复")));
        QVERIFY(lock.addRule(QStringLiteral("package"), QStringLiteral("Contoso.App_123!App"),
                             QStringLiteral("商店应用")));
        QCOMPARE(lock.ruleCount(), 3);
        QCOMPARE(lock.enabledRuleCount(), 3);
        bool hasTaskMgr = false;
        QString id;
        for (const QVariant &v : lock.rules()) {
            const QVariantMap r = v.toMap();
            const QString match = r.value(QStringLiteral("match")).toString();
            if (match.contains(QStringLiteral("taskmgr.exe"), Qt::CaseInsensitive))
                hasTaskMgr = true;
            if (match.contains(QStringLiteral("notepad.exe"), Qt::CaseInsensitive))
                id = r.value(QStringLiteral("id")).toString();
        }
        QVERIFY(hasTaskMgr);
        QVERIFY(!id.isEmpty());
        QVERIFY(lock.setRulePin(id, QStringLiteral("abc123")));
        bool ownPin = false;
        for (const QVariant &v : lock.rules()) {
            const QVariantMap r = v.toMap();
            if (r.value(QStringLiteral("id")).toString() == id)
                ownPin = r.value(QStringLiteral("hasOwnPin")).toBool();
        }
        QVERIFY(ownPin);
        QVERIFY(lock.setRuleEnabled(id, false));
        QCOMPARE(lock.enabledRuleCount(), 2);
        QVERIFY(lock.pause(15, QStringLiteral("123456")));
        QVERIFY(lock.paused());
        QVERIFY(lock.resume(QStringLiteral("123456")));
        QVERIFY(!lock.paused());
        lock.regenerateRecovery();
        QCOMPARE(lock.lastRecoveryCode().size(), 8);
        QVERIFY(lock.hasRecovery());
        QVERIFY(LockService::normalizeRecovery(lock.lastRecoveryCode()).size() == 8);
    }
    {
        LockService reloaded;
        QVERIFY(reloaded.configured());
        QCOMPARE(reloaded.ruleCount(), 3);
        QCOMPARE(reloaded.enabledRuleCount(), 2);
        QCOMPARE(reloaded.securityQuestion(), LockService::matrixQuestion());
        QVERIFY(reloaded.hasRecovery());
        bool hasOwnPin = false;
        for (const QVariant &v : reloaded.rules()) {
            const QVariantMap r = v.toMap();
            if (r.value(QStringLiteral("match")).toString().contains(
                    QStringLiteral("notepad.exe"), Qt::CaseInsensitive))
                hasOwnPin = r.value(QStringLiteral("hasOwnPin")).toBool();
        }
        QVERIFY(hasOwnPin);
        QVERIFY(reloaded.verifyPin(QStringLiteral("123456")));
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::lockServiceProfileNameAndAvatar()
{
    QTemporaryDir dir;
    QTemporaryDir srcDir;
    QVERIFY(dir.isValid());
    QVERIFY(srcDir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    const QString sourceImage = QDir(srcDir.path()).filePath(QStringLiteral("me.png"));
    {
        QImage img(64, 32, QImage::Format_RGB32);
        img.fill(QColor(200, 80, 60));
        QVERIFY(img.save(sourceImage));
    }
    const QString badFile = QDir(srcDir.path()).filePath(QStringLiteral("bad.txt"));
    {
        QFile f(badFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not an image");
    }
    {
        LockService lock;
        // Defaults: unset name falls back to "Blinvo" and initial "B".
        QCOMPARE(lock.profileName(), QString());
        QCOMPARE(lock.lockScreenUserName(), QStringLiteral("Blinvo"));
        QCOMPARE(lock.lockScreenUserInitial(), QStringLiteral("B"));
        QVERIFY(lock.profileAvatar().isEmpty());
        QVERIFY(lock.profileAvatarUrl().isEmpty());

        QSignalSpy profileSpy(&lock, &LockService::profileChanged);
        lock.setProfileName(QStringLiteral("  小明  "));
        QCOMPARE(lock.profileName(), QStringLiteral("小明"));
        QCOMPARE(lock.lockScreenUserName(), QStringLiteral("小明"));
        QCOMPARE(lock.lockScreenUserInitial(), QStringLiteral("小"));
        QCOMPARE(profileSpy.count(), 1);
        lock.setProfileName(QStringLiteral("小明"));
        QCOMPARE(profileSpy.count(), 1);
        lock.setProfileName(QStringLiteral("   "));
        QCOMPARE(lock.profileName(), QString());
        QCOMPARE(lock.lockScreenUserName(), QStringLiteral("Blinvo"));

        QVERIFY(!lock.setProfileAvatarFromFile(badFile));
        QVERIFY(!lock.setProfileAvatarFromFile(
            QDir(srcDir.path()).filePath(QStringLiteral("missing.png"))));
        QVERIFY(lock.profileAvatar().isEmpty());

        QVERIFY(lock.setProfileAvatarFromFile(sourceImage));
        QVERIFY(!lock.profileAvatar().isEmpty());
        QVERIFY(QFileInfo::exists(lock.profileAvatar()));
        QCOMPARE(QFileInfo(lock.profileAvatar()).fileName(),
                 QStringLiteral("profile-avatar.png"));
        QVERIFY(lock.profileAvatarUrl().startsWith(QStringLiteral("image://profileavatar/")));

        ProfileAvatarProvider provider(&lock);
        QSize size;
        const QImage avatar = provider.requestImage(QStringLiteral("0"), &size, QSize(64, 64));
        QVERIFY(!avatar.isNull());
        QCOMPARE(avatar.size(), QSize(64, 64));
        QCOMPARE(avatar.pixelColor(0, 0).alpha(), 0);
        QVERIFY(avatar.pixelColor(32, 32).alpha() > 200);

        // Picking the stored avatar again must not delete the destination.
        const QString stored = lock.profileAvatar();
        QVERIFY(lock.setProfileAvatarFromFile(stored));
        QVERIFY(QFileInfo::exists(stored));
        lock.setProfileName(QStringLiteral("Alice"));
    }
    {
        LockService reloaded;
        QCOMPARE(reloaded.profileName(), QStringLiteral("Alice"));
        QCOMPARE(reloaded.lockScreenUserName(), QStringLiteral("Alice"));
        QVERIFY(!reloaded.profileAvatar().isEmpty());
        QVERIFY(QFileInfo::exists(reloaded.profileAvatar()));
        reloaded.clearProfileAvatar();
        QVERIFY(reloaded.profileAvatar().isEmpty());
        QVERIFY(reloaded.profileAvatarUrl().isEmpty());
        QVERIFY(!QFileInfo::exists(
            QDir(dir.path()).filePath(QStringLiteral("profile-avatar.png"))));
    }
    {
        LockService cleared;
        QVERIFY(cleared.profileAvatar().isEmpty());
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::lockServiceAvatarCrop()
{
    QTemporaryDir dir;
    QTemporaryDir srcDir;
    QVERIFY(dir.isValid());
    QVERIFY(srcDir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    const QString sourceImage = QDir(srcDir.path()).filePath(QStringLiteral("wide.png"));
    {
        QImage img(200, 100, QImage::Format_RGB32);
        img.fill(QColor(30, 140, 220));
        QPainter p(&img);
        p.fillRect(0, 0, 100, 100, QColor(220, 40, 40));
        p.fillRect(100, 0, 100, 100, QColor(40, 200, 60));
        p.end();
        QVERIFY(img.save(sourceImage));
    }
    const QString badFile = QDir(srcDir.path()).filePath(QStringLiteral("bad.txt"));
    {
        QFile f(badFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not an image");
    }
    {
        LockService lock;
        QVERIFY(!lock.setProfileAvatarFromCrop(badFile, 0.5, 0.5, 0.25));
        QVERIFY(!lock.setProfileAvatarFromCrop(
            QDir(srcDir.path()).filePath(QStringLiteral("missing.png")), 0.5, 0.5, 0.25));
        QVERIFY(!lock.setProfileAvatarFromCrop(sourceImage, 0.5, 0.5, 0.0));
        QVERIFY(!lock.setProfileAvatarFromCrop(sourceImage, 0.5, 0.5, -0.1));
        QVERIFY(!lock.setProfileAvatarFromCrop(sourceImage, qQNaN(), 0.5, 0.2));
        QVERIFY(!lock.setProfileAvatarFromCrop(sourceImage, 0.5, 0.5, 0.001));
        QVERIFY(lock.profileAvatar().isEmpty());

        // Left half: centre (0.25 width, 0.5 height), radius 0.25 width -> [0,0,100,100] red.
        QVERIFY(lock.setProfileAvatarFromCrop(sourceImage, 0.25, 0.5, 0.25));
        QVERIFY(!lock.profileAvatar().isEmpty());
        QCOMPARE(QFileInfo(lock.profileAvatar()).fileName(),
                 QStringLiteral("profile-avatar.png"));
        {
            const QImage stored(lock.profileAvatar());
            QCOMPARE(stored.size(), QSize(512, 512));
            QCOMPARE(stored.pixelColor(0, 0).alpha(), 0);
            QCOMPARE(stored.pixelColor(511, 511).alpha(), 0);
            const QColor c = stored.pixelColor(256, 256);
            QVERIFY(c.alpha() > 240);
            QVERIFY(c.red() > c.green() + 80);
            QVERIFY(c.red() > c.blue() + 80);
        }
        // Saving the cropped PNG clears legacy extension files.
        const QString oldJpg = QDir(dir.path()).filePath(QStringLiteral("profile-avatar.jpg"));
        {
            QFile f(oldJpg);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("old");
        }
        // Right half: centre (0.75 width, 0.5 height) -> green.
        QVERIFY(lock.setProfileAvatarFromCrop(sourceImage, 0.75, 0.5, 0.25));
        QVERIFY(!QFileInfo::exists(oldJpg));
        {
            const QImage stored(lock.profileAvatar());
            const QColor c = stored.pixelColor(256, 256);
            QVERIFY(c.green() > c.red() + 80);
            QVERIFY(c.green() > c.blue() + 80);
        }
        // Oversized radius clamps to the image's short side and still yields a square avatar.
        QVERIFY(lock.setProfileAvatarFromCrop(sourceImage, 0.5, 0.5, 2.0));
        QCOMPARE(QImage(lock.profileAvatar()).size(), QSize(512, 512));
        // Cropping from the stored avatar itself is allowed (read fully before rewrite).
        const QString storedPath = lock.profileAvatar();
        QVERIFY(lock.setProfileAvatarFromCrop(storedPath, 0.5, 0.5, 0.30));
        QVERIFY(QFileInfo::exists(storedPath));
        QCOMPARE(QImage(storedPath).size(), QSize(512, 512));
        ProfileAvatarProvider provider(&lock);
        QSize size;
        const QImage avatar = provider.requestImage(QStringLiteral("0"), &size, QSize(64, 64));
        QCOMPARE(avatar.size(), QSize(64, 64));
        QCOMPARE(avatar.pixelColor(0, 0).alpha(), 0);
        QVERIFY(avatar.pixelColor(32, 32).alpha() > 200);
    }
    {
        LockService reloaded;
        QCOMPARE(QFileInfo(reloaded.profileAvatar()).fileName(),
                 QStringLiteral("profile-avatar.png"));
        QVERIFY(QFileInfo::exists(reloaded.profileAvatar()));
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::faceTemplatesAndLockPersistence()
{
    using namespace FaceTemplates;
    QVector<float> a(kDimension, 0.0f);
    QVector<float> b(kDimension, 0.0f);
    for (int i = 0; i < kDimension; ++i) {
        a[i] = static_cast<float>((i % 7) - 3);
        b[i] = static_cast<float>(((i * 3) % 11) - 5);
    }
    a[5] = 4.0f;
    b[17] = 6.0f;
    const QVector<float> na = normalize(a);
    const QVector<float> nb = normalize(b);
    QCOMPARE(na.size(), kDimension);
    QVERIFY(qAbs(cosine(na, na) - 1.0f) < 1e-4f);
    QVERIFY(qAbs(cosine(na, nb) - cosine(nb, na)) < 1e-5f);
    QVERIFY(normalize(QVector<float>(kDimension, 0.0f)).isEmpty());
    QCOMPARE(normalizeTemplates({a, QVector<float>(10, 1.0f), b}).size(), 2);

    FaceTemplateSet set;
    set.templates << na << nb;
    QVERIFY(set.isValid());
    float sim = 0.0f;
    QVERIFY(isMatch(set, na, &sim));
    QVERIFY(qAbs(sim - 1.0f) < 1e-4f);
    QVERIFY(qAbs(bestSimilarity(set, nb) - 1.0f) < 1e-4f);
    QVector<float> neg;
    neg.reserve(kDimension);
    for (float v : na)
        neg.append(-v);
    FaceTemplateSet onlyA;
    onlyA.templates << na;
    QVERIFY(!isMatch(onlyA, neg, &sim));
    QVERIFY(sim < -0.99f);
    QVERIFY(!isMatch(FaceTemplateSet(), na));

    const QByteArray plain = serialize(set);
    QVERIFY(!plain.isEmpty());
    const FaceTemplateSet back = deserialize(plain);
    QCOMPARE(back.count(), 2);
    QVERIFY(qAbs(bestSimilarity(back, na) - 1.0f) < 1e-4f);
    QVERIFY(!deserialize(plain.left(plain.size() - 3)).isValid());
    QVERIFY(!deserialize(QByteArray("junk")).isValid());
    QVERIFY(!deserialize(QByteArray()).isValid());

    const QByteArray cipher = protect(plain);
    QVERIFY(!cipher.isEmpty());
    QVERIFY(cipher != plain);
    QCOMPARE(unprotect(cipher), plain);
    QVERIFY(unprotect(QByteArray("tampered")).isEmpty());
    const QString b64 = encryptToBase64(set);
    QVERIFY(!b64.isEmpty());
    const FaceTemplateSet decrypted = decryptFromBase64(b64);
    QCOMPARE(decrypted.count(), 2);
    QVERIFY(!decryptFromBase64(QStringLiteral("!!!")).isValid());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    QString ruleId;
    {
        LockService lock;
        QVERIFY(!lock.faceMainEnrolled());
        QVERIFY(lock.completeSetup(QStringLiteral("123456"), QStringLiteral("123456"),
                                   LockService::matrixQuestion(), QStringLiteral("9/4")));
        QVERIFY(lock.setFaceTemplates(QString(), {na, nb}));
        QVERIFY(lock.faceMainEnrolled());
        QVERIFY(lock.faceInheritMain());
        QVERIFY(lock.addRule(QStringLiteral("exe"),
                             QStringLiteral("C:\\Windows\\System32\\notepad.exe"),
                             QStringLiteral("记事本")));
        for (const QVariant &v : lock.rules()) {
            const QVariantMap r = v.toMap();
            if (r.value(QStringLiteral("match")).toString().contains(
                    QStringLiteral("notepad.exe"), Qt::CaseInsensitive))
                ruleId = r.value(QStringLiteral("id")).toString();
        }
        QVERIFY(!ruleId.isEmpty());
        QVERIFY(lock.setFaceTemplates(ruleId, {nb}));
        QVERIFY(!lock.setFaceTemplates(QStringLiteral("missing"), {na}));
        QFile file(QDir(dir.path()).filePath(QStringLiteral("lock.json")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray raw = file.readAll();
        QVERIFY(raw.contains("\"face\""));
        QVERIFY(raw.contains("\"blob\""));
        QVERIFY(!raw.contains(toBase64(plain).toLatin1()));
        QVERIFY(!lock.verifyPin(QString()));
    }
    {
        LockService reloaded;
        QVERIFY(reloaded.configured());
        QVERIFY(reloaded.faceMainEnrolled());
        QVERIFY(reloaded.faceInheritMain());
        bool hasFace = false;
        bool inherited = false;
        for (const QVariant &v : reloaded.rules()) {
            const QVariantMap r = v.toMap();
            if (r.value(QStringLiteral("id")).toString() == ruleId)
                hasFace = r.value(QStringLiteral("hasFace")).toBool();
            if (r.value(QStringLiteral("match")).toString().contains(
                    QStringLiteral("taskmgr.exe"), Qt::CaseInsensitive))
                inherited = r.value(QStringLiteral("faceInherited")).toBool();
        }
        QVERIFY(hasFace);
        QVERIFY(inherited);
        reloaded.setFaceEnabled(false);
        QVERIFY(!reloaded.faceEnabled());
        reloaded.setFaceEnabled(true);
        reloaded.setFaceInheritMain(false);
        QVERIFY(!reloaded.faceInheritMain());
        reloaded.deleteFace(ruleId);
        bool stillOwn = true;
        for (const QVariant &v : reloaded.rules()) {
            if (v.toMap().value(QStringLiteral("id")).toString() == ruleId)
                stillOwn = v.toMap().value(QStringLiteral("hasFace")).toBool();
        }
        QVERIFY(!stillOwn);
        reloaded.deleteFace(QString());
        QVERIFY(!reloaded.faceMainEnrolled());
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::unlockValidationAndSyncOps()
{
    QString error;
    QVERIFY(UnlockService::validateName(QStringLiteral("new name.txt"), &error));
    QVERIFY(!UnlockService::validateName(QString(), &error));
    QVERIFY(!UnlockService::validateName(QStringLiteral("a/b"), &error));
    QVERIFY(!UnlockService::validateName(QStringLiteral("CON"), &error));
    QVERIFY(!UnlockService::validateName(QStringLiteral("trailing."), &error));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.filePath(QStringLiteral("unlock-test.txt"));
    {
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello");
    }
    const QVariantMap scan = UnlockService::scanSync(file);
    QVERIFY(scan.value(QStringLiteral("ok")).toBool());
    QCOMPARE(scan.value(QStringLiteral("name")).toString(), QStringLiteral("unlock-test.txt"));

    const QString renamed = dir.filePath(QStringLiteral("unlock-renamed.txt"));
    QString message;
    QCOMPARE(UnlockService::runSync(QStringLiteral("rename"), file,
                                    QStringLiteral("unlock-renamed.txt"), false, &message), 0);
    QVERIFY(QFileInfo::exists(renamed));
    QVERIFY(!QFileInfo::exists(file));

    QCOMPARE(UnlockService::runSync(QStringLiteral("delete"), renamed, QString(), false, &message), 0);
    QVERIFY(!QFileInfo::exists(renamed));

    const QString movable = QDir::toNativeSeparators(dir.filePath(QStringLiteral("unlock-move.txt")));
    {
        QFile f(movable);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("m");
    }
    const QString destSub = QDir::toNativeSeparators(dir.filePath(QStringLiteral("unlock-dest")));
    QVERIFY(QDir().mkpath(destSub));
    // Explicit target path (the destination the user tried to move to) keeps
    // the destination file name even when it differs from the source name.
    const QString explicitTarget =
        QDir::toNativeSeparators(QDir(destSub).filePath(QStringLiteral("kept name.txt")));
    QCOMPARE(UnlockService::runSync(QStringLiteral("move"), movable, explicitTarget, false,
                                    &message, true), 0);
    QVERIFY(QFileInfo::exists(explicitTarget));
    QVERIFY(!QFileInfo::exists(movable));
    // Directory semantics unchanged: destination dir appends the source name.
    {
        QFile f(movable);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("m2");
    }
    QCOMPARE(UnlockService::runSync(QStringLiteral("move"), movable, destSub, false, &message), 0);
    QVERIFY(QFileInfo::exists(
        QDir::toNativeSeparators(QDir(destSub).filePath(QStringLiteral("unlock-move.txt")))));

    QCOMPARE(UnlockService::runSync(QStringLiteral("delete"), dir.filePath(QStringLiteral("missing.txt")),
                                    QString(), false, &message), 2);
}

void TestCore::unlockScanFindsChildHandleHolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir root(dir.path());
    QVERIFY(root.mkdir(QStringLiteral("BigFolder")));
    QVERIFY(root.mkdir(QStringLiteral("BigFolder/sub")));
    const QString child = QDir::toNativeSeparators(
        root.filePath(QStringLiteral("BigFolder/sub/held.txt")));
    {
        QFile f(child);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("held");
    }
    const QString folder = QDir::toNativeSeparators(
        root.filePath(QStringLiteral("BigFolder")));
    // Hold a child file open without FILE_SHARE_DELETE: renaming the parent
    // directory fails with ERROR_ACCESS_DENIED.
    HANDLE h = CreateFileW(child.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(h != INVALID_HANDLE_VALUE);
    const QVariantMap scan = UnlockService::scanSync(folder, 6000);
    CloseHandle(h);
    QVERIFY(scan.value(QStringLiteral("ok")).toBool());
    QVERIFY(scan.value(QStringLiteral("isDir")).toBool());
    bool foundSelf = false;
    for (const QVariant &v : scan.value(QStringLiteral("holders")).toList()) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("pid")).toInt() == int(QCoreApplication::applicationPid())) {
            foundSelf = true;
            QVERIFY(m.value(QStringLiteral("critical")).toBool());
            QVERIFY(m.value(QStringLiteral("self")).toBool());
        }
    }
    const QVariantList holders = scan.value(QStringLiteral("holders")).toList();
    QVERIFY2(foundSelf, qPrintable(QStringLiteral("holders=%1 timedOut=%2 note=%3")
                                       .arg(holders.size())
                                       .arg(scan.value(QStringLiteral("timedOut")).toBool())
                                       .arg(scan.value(QStringLiteral("note")).toString())));
}

void TestCore::unlockScanFindsWorkingDirHolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir root(dir.path());
    QVERIFY(root.mkdir(QStringLiteral("BigFolder")));
    QVERIFY(root.mkdir(QStringLiteral("BigFolder/sub")));
    const QString folder = QDir::toNativeSeparators(
        root.filePath(QStringLiteral("BigFolder")));
    const QString inner = QDir::toNativeSeparators(
        root.filePath(QStringLiteral("BigFolder/sub")));
    // A process whose CWD is inside the folder also blocks a directory rename
    // (ERROR_ACCESS_DENIED) without owning an open file handle.
    QProcess holder;
    holder.setProgram(QStringLiteral("ping.exe"));
    holder.setArguments({QStringLiteral("-n"), QStringLiteral("20"),
                         QStringLiteral("127.0.0.1")});
    holder.setWorkingDirectory(inner);
    holder.start();
    QVERIFY(holder.waitForStarted(3000));
    QTRY_VERIFY_WITH_TIMEOUT(holder.state() == QProcess::Running, 2000);
    const int holderPid = int(holder.processId());
    const QVariantMap scan = UnlockService::scanSync(folder, 6000);
    holder.kill();
    holder.waitForFinished(2000);
    QVERIFY(scan.value(QStringLiteral("ok")).toBool());
    bool found = false;
    for (const QVariant &v : scan.value(QStringLiteral("holders")).toList()) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("pid")).toInt() != holderPid)
            continue;
        found = true;
        const QString held = m.value(QStringLiteral("heldPath")).toString();
        const QString source = m.value(QStringLiteral("source")).toString();
        QVERIFY2(source == QStringLiteral("working-directory") || source == QStringLiteral("handle-table"),
                 qPrintable(source));
        QVERIFY2(held.compare(inner, Qt::CaseInsensitive) == 0
                     || held.startsWith(inner + QLatin1Char('\\'), Qt::CaseInsensitive),
                 qPrintable(held));
    }
    QVERIFY2(found, qPrintable(QStringLiteral("holders=%1 timedOut=%2 note=%3")
                                   .arg(scan.value(QStringLiteral("holders")).toList().size())
                                   .arg(scan.value(QStringLiteral("timedOut")).toBool())
                                   .arg(scan.value(QStringLiteral("note")).toString())));
}

void TestCore::transferProgressTotals()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir root(dir.path());
    QVERIFY(root.mkdir(QStringLiteral("dest")));
    const QString src = QDir::toNativeSeparators(root.filePath(QStringLiteral("big.bin")));
    const QString destDir = QDir::toNativeSeparators(root.filePath(QStringLiteral("dest")));
    const qint64 size = 4LL * 1024 * 1024;
    {
        QFile f(src);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QByteArray chunk(64 * 1024, 'x');
        qint64 written = 0;
        while (written < size)
            written += f.write(chunk);
        QVERIFY(written == size);
    }
    FileTransferService svc;
    bool sawRunningWithTotal = false;
    bool sawIncrementalPercent = false;
    QObject::connect(&svc, &FileTransferService::tasksChanged, &svc, [&]() {
        for (const QVariant &v : svc.tasks()) {
            const QVariantMap t = v.toMap();
            if (t.value(QStringLiteral("kind")).toString() != QStringLiteral("copy"))
                continue;
            const qint64 total = t.value(QStringLiteral("bytesTotal")).toLongLong();
            const double percent = t.value(QStringLiteral("percent")).toDouble();
            if (total == size && t.value(QStringLiteral("state")).toString()
                                    == QStringLiteral("running"))
                sawRunningWithTotal = true;
            if (percent > 0.0 && percent < 1.0)
                sawIncrementalPercent = true;
        }
    });
    QSignalSpy finished(&svc, &FileTransferService::taskFinished);
    svc.enqueueCopy({src}, destDir);
    QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, 10000);
    QCOMPARE(finished.at(0).at(1).toBool(), true);
    QVERIFY(sawRunningWithTotal);
    const QVariantMap task = svc.tasks().at(0).toMap();
    QCOMPARE(task.value(QStringLiteral("bytesTotal")).toLongLong(), size);
    QCOMPARE(task.value(QStringLiteral("bytesDone")).toLongLong(), size);
    QCOMPARE(task.value(QStringLiteral("percent")).toDouble(), 1.0);
    QVERIFY(!task.value(QStringLiteral("bytesTotalText")).toString().isEmpty());
    Q_UNUSED(sawIncrementalPercent);
}

void TestCore::transferKeepFinishedRetainsResults()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir configDir;
    QTemporaryDir dir;
    QVERIFY(configDir.isValid());
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    QDir root(dir.path());
    QVERIFY(root.mkdir(QStringLiteral("dest")));
    const QString src = QDir::toNativeSeparators(root.filePath(QStringLiteral("held.bin")));
    const QString destDir = QDir::toNativeSeparators(root.filePath(QStringLiteral("dest")));
    QVERIFY(writeTestFile(src, "held"));

    QVariantList fake;
    auto addState = [&fake](const QString &state) {
        QVariantMap m;
        m.insert(QStringLiteral("state"), state);
        fake.append(m);
    };
    addState(QStringLiteral("done"));
    addState(QStringLiteral("done"));
    addState(QStringLiteral("failed"));
    addState(QStringLiteral("cancelled"));
    addState(QStringLiteral("skipped"));
    QCOMPARE(FileTransferService::batchResultSummary(fake),
             QStringLiteral("完成 2 · 失败 1 · 已取消 2"));

    FileTransferService svc;
    QSignalSpy finished(&svc, &FileTransferService::taskFinished);
    QSignalSpy closed(&svc, &FileTransferService::closeWindowRequested);

    // Closed/hidden window: finished results stay and the queue does not
    // auto-clear/auto-close.
    svc.setKeepFinished(true);
    svc.enqueueCopy({src}, destDir);
    QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, 8000);
    QCOMPARE(finished.at(0).at(1).toBool(), true);
    QTest::qWait(700);
    QCOMPARE(svc.tasks().size(), 1);
    QCOMPARE(svc.tasks().at(0).toMap().value(QStringLiteral("state")).toString(),
             QStringLiteral("done"));
    QCOMPARE(closed.count(), 0);

    // A new task while idle releases the retained batch and resumes the normal
    // idle auto-clear/auto-close.
    svc.enqueueNewFolder(destDir, QStringLiteral("made"));
    QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 2, 8000);
    QCOMPARE(finished.at(1).at(1).toBool(), true);
    QVERIFY(!svc.keepFinished());
    QTRY_VERIFY_WITH_TIMEOUT(closed.count() >= 1, 3000);
    QVERIFY(svc.tasks().isEmpty());

    // Failed/cancelled tasks are retained while the hold is enabled (window
    // closed mid-flight), so the completion notice can summarize them.
    const QString locked = QDir::toNativeSeparators(root.filePath(QStringLiteral("locked.txt")));
    QVERIFY(writeTestFile(locked, "locked"));
    HANDLE h = CreateFileW(locked.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(h != INVALID_HANDLE_VALUE);
    QSignalSpy unlockSpy(&svc, &FileTransferService::unlockRequested);
    const int moveId = svc.enqueueMove({locked}, destDir);
    QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() >= 1, 5000);
    svc.setKeepFinished(true);
    svc.cancelTask(moveId);
    QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 3, 8000);
    QCOMPARE(finished.at(2).at(1).toBool(), false);
    QCOMPARE(svc.tasks().size(), 1);
    QCOMPARE(svc.tasks().at(0).toMap().value(QStringLiteral("state")).toString(),
             QStringLiteral("cancelled"));
    QCOMPARE(FileTransferService::batchResultSummary(svc.tasks()),
             QStringLiteral("完成 0 · 失败 0 · 已取消 1"));
    CloseHandle(h);
    svc.setKeepFinished(false);
    svc.clearFinished();
    QVERIFY(svc.tasks().isEmpty());
    QFile::remove(locked);
    qunsetenv("TENDER_CONFIG_DIR");
    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::usageTrackerSegmentsAndMidnight()
{
    auto at = [](int h, int m = 0, int s = 0) {
        return QDateTime(QDate(2026, 8, 12), QTime(h, m, s));
    };
    auto fg = [](const QString &name) {
        UsageForegroundInfo f;
        f.hwnd = 1;
        f.pid = 100;
        f.exePath = QStringLiteral("C:/Apps/") + name;
        f.name = name;
        return f;
    };
    const UsageForegroundInfo a = fg(QStringLiteral("a.exe"));
    const UsageForegroundInfo b = fg(QStringLiteral("b.exe"));

    // 连续同应用累计、切换应用结束旧段、flush 计入当前开放段
    {
        UsageTracker tr;
        tr.tick(at(10, 0, 0), &a);
        tr.tick(at(10, 0, 1), &a);
        tr.tick(at(10, 0, 3), &b);
        const QList<UsageTracker::Record> recs = tr.flush(at(10, 0, 4));
        QCOMPARE(recs.size(), 2);
        QCOMPARE(recs.at(0).appName, QStringLiteral("a.exe"));
        QCOMPARE(recs.at(0).seconds, 3);
        QCOMPARE(recs.at(0).start, QStringLiteral("10:00:00"));
        QCOMPARE(recs.at(0).end, QStringLiteral("10:00:03"));
        QCOMPARE(recs.at(1).appName, QStringLiteral("b.exe"));
        QCOMPARE(recs.at(1).seconds, 1);
        QCOMPARE(recs.at(1).start, QStringLiteral("10:00:03"));
        QCOMPARE(recs.at(1).end, QStringLiteral("10:00:04"));
    }
    // 无前台结束当前段
    {
        UsageTracker tr;
        tr.tick(at(10, 0, 0), &a);
        tr.tick(at(10, 0, 2), nullptr);
        tr.tick(at(10, 0, 5), &b);
        const QList<UsageTracker::Record> recs = tr.flush(at(10, 0, 5));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).appName, QStringLiteral("a.exe"));
        QCOMPARE(recs.at(0).seconds, 2);
        QCOMPARE(recs.at(0).end, QStringLiteral("10:00:02"));
    }
    // 休眠恢复后单次 tick 最多 60s
    {
        UsageTracker tr;
        tr.tick(at(10, 0, 0), &a);
        tr.tick(at(10, 5, 0), &a);
        const QList<UsageTracker::Record> recs = tr.flush(at(10, 5, 0));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).seconds, 60);
        QCOMPARE(recs.at(0).end, QStringLiteral("10:05:00"));
    }
    // 跨午夜在 00:00:00 拆分, 跨边界秒数计入新日期
    {
        UsageTracker tr;
        tr.tick(QDateTime(QDate(2026, 8, 12), QTime(23, 59, 59)), &a);
        tr.tick(QDateTime(QDate(2026, 8, 13), QTime(0, 0, 1)), &a);
        const QList<UsageTracker::Record> recs =
            tr.flush(QDateTime(QDate(2026, 8, 13), QTime(0, 0, 1)));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).date, QStringLiteral("2026-08-13"));
        QCOMPARE(recs.at(0).start, QStringLiteral("00:00:00"));
        QCOMPARE(recs.at(0).end, QStringLiteral("00:00:01"));
        QCOMPARE(recs.at(0).seconds, 2);
    }
    // 跨小时不拆段
    {
        UsageTracker tr;
        tr.tick(QDateTime(QDate(2026, 8, 12), QTime(10, 59, 59)), &a);
        tr.tick(QDateTime(QDate(2026, 8, 12), QTime(11, 0, 2)), &a);
        const QList<UsageTracker::Record> recs =
            tr.flush(QDateTime(QDate(2026, 8, 12), QTime(11, 0, 2)));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).start, QStringLiteral("10:59:59"));
        QCOMPARE(recs.at(0).end, QStringLiteral("11:00:02"));
        QCOMPARE(recs.at(0).seconds, 3);
    }
    // 无增量切换不产生零秒段
    {
        UsageTracker tr;
        tr.tick(at(9, 0, 0), &a);
        tr.tick(at(9, 0, 0), &b);
        QCOMPARE(tr.flush(at(9, 0, 0)).size(), 0);
        QCOMPARE(tr.flush(at(9, 0, 0)).size(), 0);
    }
    // 亚秒抖动: 990ms 定时器提前触发不丢整秒
    {
        UsageTracker tr;
        const QDateTime base = at(10, 0, 0);
        tr.tick(base, &a);
        for (int i = 1; i <= 10; ++i)
            tr.tick(base.addMSecs(i * 990), &a);
        const QList<UsageTracker::Record> recs = tr.flush(base.addMSecs(10 * 990));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).seconds, 9);
    }
    // 早/晚触发交替: 计入墙钟总时长 10s
    {
        UsageTracker tr;
        const QDateTime base = at(10, 0, 0);
        tr.tick(base, &a);
        qint64 ms = 0;
        for (int i = 1; i <= 10; ++i) {
            ms += (i % 2) ? 990 : 1010;
            tr.tick(base.addMSecs(ms), &a);
        }
        const QList<UsageTracker::Record> recs = tr.flush(base.addMSecs(ms));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).seconds, 10);
    }
}

void TestCore::usageTrackerPauseAndFlush()
{
    const QDateTime base(QDate(2026, 8, 12), QTime(10, 0, 0));
    auto fg = [](const QString &name) {
        UsageForegroundInfo f;
        f.hwnd = 1;
        f.pid = 100;
        f.exePath = QStringLiteral("C:/Apps/") + name;
        f.name = name;
        return f;
    };
    const UsageForegroundInfo a = fg(QStringLiteral("a.exe"));

    // 暂停/恢复只计恢复后的时间
    {
        UsageTracker tr;
        tr.tick(base, &a);
        tr.pause();
        tr.tick(base.addSecs(2), &a);
        QVERIFY(tr.isPaused());
        QVERIFY(tr.currentApp().isEmpty());
        tr.resume();
        tr.tick(base.addSecs(4), &a);
        const QList<UsageTracker::Record> recs = tr.flush(base.addSecs(5));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).seconds, 1);
    }
    // flush 保持开放段并覆盖累计
    {
        UsageTracker tr;
        tr.tick(base, &a);
        QList<UsageTracker::Record> first = tr.flush(base.addSecs(5));
        QCOMPARE(first.size(), 1);
        QCOMPARE(first.at(0).seconds, 5);
        tr.tick(base.addSecs(6), &a);
        tr.tick(base.addSecs(8), &a);
        QList<UsageTracker::Record> second = tr.flush(base.addSecs(10));
        QCOMPARE(second.size(), 1);
        QCOMPARE(second.at(0).start, QStringLiteral("10:00:00"));
        QCOMPARE(second.at(0).end, QStringLiteral("10:00:10"));
        QCOMPARE(second.at(0).seconds, 10);
    }
    // 已关闭段 flush 一次后消失
    {
        UsageTracker tr;
        tr.tick(base, &a);
        tr.tick(base.addSecs(3), nullptr);
        QCOMPARE(tr.flush(base.addSecs(3)).size(), 1);
        QCOMPARE(tr.flush(base.addSecs(4)).size(), 0);
    }
    // pending 只算未入库增量, 不重复计入已持久化的开放段
    {
        UsageTracker tr;
        tr.tick(base, &a);
        tr.tick(base.addSecs(4), &a);
        QCOMPARE(tr.pendingSeconds(QStringLiteral("2026-08-12")), 4);
        QCOMPARE(tr.pendingSeconds(QStringLiteral("2026-08-13")), 0);
        tr.flush(base.addSecs(4));
        QCOMPARE(tr.pendingSeconds(QStringLiteral("2026-08-12")), 0);

        UsageTracker tr2;
        tr2.tick(base, &a);
        tr2.flush(base.addSecs(10));
        tr2.tick(base.addSecs(13), &a);
        QCOMPARE(tr2.pendingSeconds(QStringLiteral("2026-08-12")), 3);
        tr2.tick(base.addSecs(15), &a);
        tr2.tick(base.addSecs(16), nullptr);
        QCOMPARE(tr2.pendingSeconds(QStringLiteral("2026-08-12")), 6);
        tr2.flush(base.addSecs(16));
        QCOMPARE(tr2.pendingSeconds(QStringLiteral("2026-08-12")), 0);
    }
    // 空 tracker flush
    {
        UsageTracker tr;
        QVERIFY(tr.flush(base).isEmpty());
        tr.tick(base, nullptr);
        QVERIFY(tr.flush(base.addSecs(1)).isEmpty());
    }
}

void TestCore::usageStoreQueriesAndLegacyImport()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    UsageStore store;
    QString error;
    QVERIFY2(store.open(dir.filePath(QStringLiteral("usage.db")), &error),
             qPrintable(error));

    auto rec = [](const QString &date, const QString &start, const QString &end,
                  const QString &name, int seconds) {
        UsageTracker::Record r;
        r.date = date;
        r.start = start;
        r.end = end;
        r.appPath = QStringLiteral("C:/Apps/") + name;
        r.appName = name;
        r.seconds = seconds;
        return r;
    };

    // 同 (date, start, app_path) 覆盖刷新
    QVERIFY(store.addRecords({rec(QStringLiteral("2026-08-01"), QStringLiteral("10:00:00"),
                                  QStringLiteral("10:00:10"), QStringLiteral("a.exe"), 10)}));
    QVERIFY(store.addRecords({rec(QStringLiteral("2026-08-01"), QStringLiteral("10:00:00"),
                                  QStringLiteral("10:00:25"), QStringLiteral("a.exe"), 25)}));
    QCOMPARE(store.todayTotal(QStringLiteral("2026-08-01")), 25);

    // 占比列表汇总 + 排序
    QVERIFY(store.addRecords({
        rec(QStringLiteral("2026-08-02"), QStringLiteral("09:00:00"),
            QStringLiteral("09:00:03"), QStringLiteral("a.exe"), 3),
        rec(QStringLiteral("2026-08-02"), QStringLiteral("10:00:00"),
            QStringLiteral("10:00:06"), QStringLiteral("a.exe"), 6),
        rec(QStringLiteral("2026-08-02"), QStringLiteral("10:00:00"),
            QStringLiteral("10:00:09"), QStringLiteral("b.exe"), 9),
    }));
    QVariantList breakdown = store.dailyBreakdown(QStringLiteral("2026-08-02"));
    QCOMPARE(breakdown.size(), 2);
    QCOMPARE(breakdown.at(0).toMap().value(QStringLiteral("app_name")).toString(),
             QStringLiteral("b.exe"));
    QCOMPARE(breakdown.at(1).toMap().value(QStringLiteral("app_name")).toString(),
             QStringLiteral("a.exe"));
    QCOMPARE(breakdown.at(1).toMap().value(QStringLiteral("seconds")).toInt(), 9);
    QCOMPARE(breakdown.at(1).toMap().value(QStringLiteral("display_name")).toString(),
             QStringLiteral("a.exe"));

    // 甘特段起止分钟与排序
    QVERIFY(store.addRecords({
        rec(QStringLiteral("2026-08-03"), QStringLiteral("10:05:00"),
            QStringLiteral("10:08:00"), QStringLiteral("a.exe"), 180),
        rec(QStringLiteral("2026-08-03"), QStringLiteral("11:30:00"),
            QStringLiteral("11:45:00"), QStringLiteral("a.exe"), 900),
        rec(QStringLiteral("2026-08-03"), QStringLiteral("20:00:00"),
            QStringLiteral("22:00:00"), QStringLiteral("b.exe"), 7200),
    }));
    QVariantList apps = store.appSegments(QStringLiteral("2026-08-03"));
    QCOMPARE(apps.size(), 2);
    QCOMPARE(apps.at(0).toMap().value(QStringLiteral("app_name")).toString(),
             QStringLiteral("b.exe"));
    const QVariantMap appA = apps.at(1).toMap();
    QCOMPARE(appA.value(QStringLiteral("seconds")).toInt(), 1080);
    const QVariantList segs = appA.value(QStringLiteral("segments")).toList();
    QCOMPARE(segs.size(), 2);
    QCOMPARE(segs.at(0).toMap().value(QStringLiteral("start_min")).toInt(), 605);
    QCOMPARE(segs.at(0).toMap().value(QStringLiteral("end_min")).toInt(), 608);
    QCOMPARE(segs.at(1).toMap().value(QStringLiteral("start_min")).toInt(), 690);
    QCOMPARE(segs.at(1).toMap().value(QStringLiteral("end_min")).toInt(), 705);
    const QVariantMap appB = apps.at(0).toMap();
    const QVariantMap segB = appB.value(QStringLiteral("segments")).toList().at(0).toMap();
    QCOMPARE(segB.value(QStringLiteral("start_min")).toInt(), 1200);
    QCOMPARE(segB.value(QStringLiteral("end_min")).toInt(), 1320);
    QVERIFY(store.appSegments(QStringLiteral("2026-08-04")).isEmpty());

    // 午夜结束映射为 1440
    QVERIFY(store.addRecords({rec(QStringLiteral("2026-08-05"), QStringLiteral("23:50:00"),
                                  QStringLiteral("00:00:00"), QStringLiteral("a.exe"), 600)}));
    const QVariantMap midnightApp = store.appSegments(QStringLiteral("2026-08-05")).at(0).toMap();
    const QVariantMap midnightSeg =
        midnightApp.value(QStringLiteral("segments")).toList().at(0).toMap();
    QCOMPARE(midnightSeg.value(QStringLiteral("start_min")).toInt(), 1430);
    QCOMPARE(midnightSeg.value(QStringLiteral("end_min")).toInt(), 1440);

    // 零秒忽略
    QVERIFY(store.addRecords({rec(QStringLiteral("2026-08-06"), QStringLiteral("10:00:00"),
                                  QStringLiteral("10:00:00"), QStringLiteral("a.exe"), 0)}));
    QCOMPARE(store.todayTotal(QStringLiteral("2026-08-06")), 0);

    // 近 N 天含空日
    QVERIFY(store.addRecords({rec(QStringLiteral("2026-08-10"), QStringLiteral("10:00:00"),
                                  QStringLiteral("10:01:00"), QStringLiteral("a.exe"), 60)}));
    const QVariantList days = store.lastNDays(3, QDate(2026, 8, 12));
    QCOMPARE(days.size(), 3);
    QCOMPARE(days.at(0).toMap().value(QStringLiteral("date")).toString(),
             QStringLiteral("2026-08-10"));
    QCOMPARE(days.at(0).toMap().value(QStringLiteral("seconds")).toInt(), 60);
    QCOMPARE(days.at(1).toMap().value(QStringLiteral("date")).toString(),
             QStringLiteral("2026-08-11"));
    QCOMPARE(days.at(1).toMap().value(QStringLiteral("seconds")).toInt(), 0);
    QCOMPARE(days.at(2).toMap().value(QStringLiteral("seconds")).toInt(), 0);

    // 旧库导入 (源库只读不动)
    const QString legacyPath = dir.filePath(QStringLiteral("legacy.db"));
    {
        UsageStore legacy;
        QVERIFY(legacy.open(legacyPath));
        QVERIFY(legacy.addRecords({rec(QStringLiteral("2026-08-07"), QStringLiteral("08:00:00"),
                                       QStringLiteral("08:00:07"), QStringLiteral("a.exe"), 7)}));
        legacy.close();
    }
    UsageStore target;
    QVERIFY(target.open(dir.filePath(QStringLiteral("target.db")), &error));
    QCOMPARE(target.importSegmentsFrom(legacyPath), 1);
    QCOMPARE(target.todayTotal(QStringLiteral("2026-08-07")), 7);
    QCOMPARE(target.segmentCount(), 1);
    // 再导入一次幂等覆盖
    QCOMPARE(target.importSegmentsFrom(legacyPath), 1);
    QCOMPARE(target.segmentCount(), 1);
}

void TestCore::connectivityGlyph()
{
    QCOMPARE(connectivityTrayGlyph(false, false), QStringLiteral("\uF384"));
    QCOMPARE(connectivityTrayGlyph(false, true), QStringLiteral("\uF384"));
    QCOMPARE(connectivityTrayGlyph(true, true), QStringLiteral("\uE701"));
    QCOMPARE(connectivityTrayGlyph(true, false), QStringLiteral("\uE774"));
}

void TestCore::attentionTrackerShellMessages()
{
    AttentionTracker tracker;
    const quintptr hwnd = 0x1234;
    QVERIFY(tracker.state(hwnd) == AttentionState::None);

    // First flash starts flashing; alternating toggles keep it flashing.
    QVERIFY(tracker.onFlash(hwnd, 1000));
    QVERIFY(tracker.state(hwnd) == AttentionState::Flashing);
    QVERIFY(tracker.nextDeadline().has_value());
    QCOMPARE(*tracker.nextDeadline(), qint64(1000) + AttentionTracker::kGraceMs);
    QVERIFY(!tracker.onRedraw(hwnd, 1530));
    QVERIFY(!tracker.onFlash(hwnd, 2060));
    QVERIFY(tracker.state(hwnd) == AttentionState::Flashing);

    // Not yet expired: still flashing.
    QVERIFY(tracker.tick(2060 + AttentionTracker::kGraceMs - 1).isEmpty());
    // Last toggle was lit -> stays highlighted.
    const QList<quintptr> settled = tracker.tick(2060 + AttentionTracker::kGraceMs);
    QCOMPARE(settled.size(), 1);
    QVERIFY(tracker.state(hwnd) == AttentionState::Highlighted);
    QVERIFY(!tracker.nextDeadline().has_value());

    // Unrelated redraw after the flash ended is ignored.
    QVERIFY(!tracker.onRedraw(hwnd, 9000));
    QVERIFY(tracker.state(hwnd) == AttentionState::Highlighted);

    // Activation (or destroy) clears the highlight.
    QVERIFY(tracker.clear(hwnd));
    QVERIFY(tracker.state(hwnd) == AttentionState::None);
    QVERIFY(!tracker.clear(hwnd));

    // Counted flash ending on the off toggle clears after grace.
    QVERIFY(tracker.onFlash(7, 100));
    tracker.onRedraw(7, 630);
    QCOMPARE(tracker.tick(630 + AttentionTracker::kGraceMs).size(), 1);
    QVERIFY(tracker.state(7) == AttentionState::None);

    // A new flash on a highlighted window resumes flashing.
    QVERIFY(tracker.onFlash(9, 100));
    tracker.tick(100 + AttentionTracker::kGraceMs);
    QVERIFY(tracker.state(9) == AttentionState::Highlighted);
    QVERIFY(tracker.onFlash(9, 5000));
    QVERIFY(tracker.state(9) == AttentionState::Flashing);

    // Windows that disappeared from the taskbar drop their attention state.
    QSet<quintptr> alive;
    alive.insert(9);
    tracker.prune(alive);
    QVERIFY(tracker.state(9) == AttentionState::Flashing);
    QVERIFY(tracker.state(7) == AttentionState::None);
}

void TestCore::fileManagerOpenWithAndIconPicker()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("sub")));
    const QString txtPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("note.txt")));
    QFile f(txtPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("hello");
    f.close();

    {
        Settings s;
        IconStore icons;
        FileManagerService svc(&icons, &s);
        const QString dir = FileManagerService::normalizeInputPath(dataDir.path());
        QVERIFY(svc.navigate(dir));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dir, 5000);

        QStringList txtIds;
        for (const QVariant &v : svc.contextMenuItems(txtPath, false))
            txtIds.append(v.toMap().value(QStringLiteral("id")).toString());
        QVERIFY(txtIds.contains(QStringLiteral("openWith")));
        QCOMPARE(txtIds.indexOf(QStringLiteral("openWith")),
                 txtIds.indexOf(QStringLiteral("open")) + 1);
        QVariantMap openWithItem;
        for (const QVariant &v : svc.contextMenuItems(txtPath, false)) {
            if (v.toMap().value(QStringLiteral("id")).toString() == QStringLiteral("openWith"))
                openWithItem = v.toMap();
        }
        QCOMPARE(openWithItem.value(QStringLiteral("label")).toString(),
                 QStringLiteral("打开方式…"));

        QStringList dirIds;
        for (const QVariant &v : svc.contextMenuItems(dir, false))
            dirIds.append(v.toMap().value(QStringLiteral("id")).toString());
        QVERIFY(!dirIds.contains(QStringLiteral("openWith")));

        QStringList recycleIds;
        for (const QVariant &v : svc.contextMenuItems(QStringLiteral("shell:RecycleBinFolder"), false))
            recycleIds.append(v.toMap().value(QStringLiteral("id")).toString());
        QVERIFY(!recycleIds.contains(QStringLiteral("openWith")));

        QCOMPARE(FileManagerService::openWithArguments(
                     {QStringLiteral("C:\\a b\\c.txt"), QStringLiteral("D:\\d.txt")}),
                 QStringLiteral("\"C:\\a b\\c.txt\" \"D:\\d.txt\""));
        QCOMPARE(FileManagerService::openWithArguments(QStringList()), QString());

        QSignalSpy pickSpy(&svc, &FileManagerService::pickerRequested);
        svc.invokeContextMenu(QStringLiteral("openWith"), txtPath);
        QCOMPARE(pickSpy.count(), 1);
        QCOMPARE(pickSpy.at(0).at(0).toString(), QStringLiteral("openExecutable"));
        QCOMPARE(pickSpy.at(0).at(3).toString(), QStringLiteral("file.openWith"));
        const QJsonDocument ctx = QJsonDocument::fromJson(pickSpy.at(0).at(4).toString().toUtf8());
        QVERIFY(ctx.isArray());
        QCOMPARE(ctx.array().size(), 1);
        QCOMPARE(ctx.array().at(0).toString(), txtPath);

        svc.invokeContextMenu(QStringLiteral("changeIcon"), txtPath);
        QCOMPARE(pickSpy.count(), 2);
        QCOMPARE(pickSpy.at(1).at(0).toString(), QStringLiteral("pickIcon"));
        QCOMPARE(pickSpy.at(1).at(3).toString(), QStringLiteral("file.icon"));
        QCOMPARE(pickSpy.at(1).at(4).toString(), txtPath);

        svc.invokeContextMenu(QStringLiteral("openWith"), dir);
        QCOMPARE(pickSpy.count(), 2);
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::filePickerFiltersAndProbe()
{
    QVERIFY(FilePickerService::validModes().contains(QStringLiteral("saveFile")));
    QCOMPARE(FilePickerService::titleForMode(QStringLiteral("openExecutable")),
             QStringLiteral("选择程序"));
    QCOMPARE(FilePickerService::primaryTextForMode(QStringLiteral("pickFolder")),
             QStringLiteral("选择此文件夹"));
    QCOMPARE(FilePickerService::primaryTextForMode(QStringLiteral("pickIcon")),
             QStringLiteral("使用此图标"));
    QCOMPARE(FilePickerService::primaryTextForMode(QStringLiteral("saveFile")),
             QStringLiteral("保存"));
    QVERIFY(FilePickerService::validateSaveFileName(QStringLiteral("")).size() > 0);
    QVERIFY(FilePickerService::validateSaveFileName(QStringLiteral("a<b.png")).size() > 0);
    QVERIFY(FilePickerService::validateSaveFileName(QStringLiteral("CON.txt")).size() > 0);
    QVERIFY(FilePickerService::validateSaveFileName(QStringLiteral("note.txt")).size() > 0);
    QVERIFY(FilePickerService::validateSaveFileName(QStringLiteral("bad.")).size() > 0);
    QVERIFY(FilePickerService::validateSaveFileName(QStringLiteral("shot.png")).isEmpty());
    QVERIFY(FilePickerService::validateSaveFileName(QStringLiteral("shot.JPG")).isEmpty());
    QVERIFY(FilePickerService::validateSaveFileName(QStringLiteral("shot")).isEmpty());
    QCOMPARE(FilePickerService::completeSaveFileName(QStringLiteral("shot")),
             QStringLiteral("shot.png"));
    QCOMPARE(FilePickerService::completeSaveFileName(QStringLiteral("shot.jpg")),
             QStringLiteral("shot.jpg"));
    QVERIFY(FilePickerService::completeSaveFileName(QStringLiteral("shot.txt")).isEmpty());

    const QStringList parsed = FilePickerService::parseFilter(QStringLiteral("*.EXE; lnk|txt"));
    QCOMPARE(parsed, QStringList({QStringLiteral("exe"), QStringLiteral("lnk"),
                                  QStringLiteral("txt")}));
    QVERIFY(FilePickerService::matchesExtensions(QStringLiteral("Tool.EXE"), false,
                                                 {QStringLiteral("exe")}));
    QVERIFY(FilePickerService::matchesExtensions(QStringLiteral("dir"), true, {}));
    QVERIFY(!FilePickerService::matchesExtensions(QStringLiteral("readme"), false,
                                                  {QStringLiteral("exe")}));

    QVERIFY(FilePickerService::isAllowedByMode(QStringLiteral("openExecutable"), QString(),
                                               QStringLiteral("a.exe"), false));
    QVERIFY(FilePickerService::isAllowedByMode(QStringLiteral("openExecutable"), QString(),
                                               QStringLiteral("s.lnk"), false));
    QVERIFY(!FilePickerService::isAllowedByMode(QStringLiteral("openExecutable"), QString(),
                                                QStringLiteral("a.txt"), false));
    QVERIFY(FilePickerService::isAllowedByMode(QStringLiteral("openExecutable"), QString(),
                                               QStringLiteral("sub"), true));
    QVERIFY(!FilePickerService::isAllowedByMode(QStringLiteral("pickFolder"), QString(),
                                                QStringLiteral("a.txt"), false));
    QVERIFY(FilePickerService::isAllowedByMode(QStringLiteral("pickFolder"), QString(),
                                               QStringLiteral("sub"), true));
    QVERIFY(FilePickerService::isAllowedByMode(QStringLiteral("pickImage"), QString(),
                                               QStringLiteral("a.GIF"), false));
    QVERIFY(!FilePickerService::isAllowedByMode(QStringLiteral("pickImage"), QString(),
                                                QStringLiteral("a.webp"), false));
    QVERIFY(FilePickerService::isAllowedByMode(QStringLiteral("pickIcon"), QString(),
                                               QStringLiteral("a.ICO"), false));
    QVERIFY(FilePickerService::isAllowedByMode(QStringLiteral("openFile"), QStringLiteral("txt"),
                                               QStringLiteral("a.txt"), false));
    QVERIFY(!FilePickerService::isAllowedByMode(QStringLiteral("openFile"), QStringLiteral("txt"),
                                                QStringLiteral("a.pdf"), false));

    QVERIFY(FilePickerService::canSelect(QStringLiteral("pickFolder"), QString(),
                                         QStringLiteral("sub"), true));
    QVERIFY(!FilePickerService::canSelect(QStringLiteral("pickFolder"), QString(),
                                          QStringLiteral("a.txt"), false));
    QVERIFY(!FilePickerService::canSelect(QStringLiteral("openFile"), QString(),
                                          QStringLiteral("sub"), true));
    QVERIFY(FilePickerService::canSelect(QStringLiteral("openFile"), QString(),
                                         QStringLiteral("a.txt"), false));
    QVERIFY(FilePickerService::canSelect(QStringLiteral("openExecutable"), QString(),
                                         QStringLiteral("a.exe"), false));
    QVERIFY(!FilePickerService::canSelect(QStringLiteral("openExecutable"), QString(),
                                          QStringLiteral("a.txt"), false));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir d(dir.path());
    QVERIFY(d.mkdir(QStringLiteral("sub")));
    auto writeFile = [&d](const QString &name) {
        QFile f(d.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
    };
    writeFile(QStringLiteral("tool.exe"));
    writeFile(QStringLiteral("note.txt"));
    writeFile(QStringLiteral("short.lnk"));
    writeFile(QStringLiteral("pic.GIF"));
    writeFile(QStringLiteral("icon.ICO"));
    writeFile(QStringLiteral("doc.pdf"));

    const QString outExe = d.filePath(QStringLiteral("probe-exe.json"));
    QVERIFY(FilePickerService::probeToFile(QStringLiteral("openExecutable"), QString(),
                                           dir.path(), outExe));
    {
        QFile f(outExe);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        QVERIFY(root.value(QStringLiteral("ok")).toBool());
        QCOMPARE(root.value(QStringLiteral("count")).toInt(), 3);
        QCOMPARE(root.value(QStringLiteral("selectableCount")).toInt(), 2);
        QVERIFY(!root.value(QStringLiteral("confirmable")).toBool());
        QCOMPARE(root.value(QStringLiteral("primaryText")).toString(), QStringLiteral("选择"));
    }
    const QString outFolder = d.filePath(QStringLiteral("probe-folder.json"));
    QVERIFY(FilePickerService::probeToFile(QStringLiteral("pickFolder"), QString(),
                                           dir.path(), outFolder));
    {
        QFile f(outFolder);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("count")).toInt(), 1);
        QCOMPARE(root.value(QStringLiteral("selectableCount")).toInt(), 1);
        QVERIFY(root.value(QStringLiteral("confirmable")).toBool());
        QCOMPARE(root.value(QStringLiteral("primaryText")).toString(),
                 QStringLiteral("选择此文件夹"));
    }
    const QString outOpen = d.filePath(QStringLiteral("probe-open.json"));
    QVERIFY(FilePickerService::probeToFile(QStringLiteral("openFile"), QStringLiteral("TXT"),
                                           dir.path(), outOpen));
    {
        QFile f(outOpen);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("count")).toInt(), 2);
        QCOMPARE(root.value(QStringLiteral("selectableCount")).toInt(), 1);
    }
    const QString outIcon = d.filePath(QStringLiteral("probe-icon.json"));
    QVERIFY(FilePickerService::probeToFile(QStringLiteral("pickIcon"), QString(), dir.path(),
                                           outIcon));
    {
        QFile f(outIcon);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("count")).toInt(), 2);
        QCOMPARE(root.value(QStringLiteral("selectableCount")).toInt(), 1);
    }

    const QString pngPath = d.filePath(QStringLiteral("preview.png"));
    QImage img(20, 10, QImage::Format_RGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(pngPath));
    const QVariantMap preview = FilePickerService::buildPreview(QStringLiteral("pickImage"),
                                                                pngPath);
    QVERIFY(preview.value(QStringLiteral("ok")).toBool());
    QCOMPARE(preview.value(QStringLiteral("width")).toInt(), 20);
    QCOMPARE(preview.value(QStringLiteral("height")).toInt(), 10);
    QCOMPARE(preview.value(QStringLiteral("frames")).toInt(), 1);
    QVERIFY(preview.value(QStringLiteral("url")).toString().startsWith(QStringLiteral("file:")));
    const QVariantMap badPreview = FilePickerService::buildPreview(
        QStringLiteral("pickIcon"), d.filePath(QStringLiteral("missing.ico")));
    QVERIFY(!badPreview.value(QStringLiteral("ok")).toBool());
    QVERIFY(!badPreview.value(QStringLiteral("error")).toString().isEmpty());
    const QVariantMap openTxt = FilePickerService::buildPreview(
        QStringLiteral("openFile"), d.filePath(QStringLiteral("note.txt")));
    QVERIFY(openTxt.value(QStringLiteral("ok")).toBool());
    QCOMPARE(openTxt.value(QStringLiteral("kind")).toString(), QStringLiteral("text"));
    QVERIFY(openTxt.value(QStringLiteral("text")).toString().contains(QStringLiteral("x")));
    const QVariantMap openPng = FilePickerService::buildPreview(
        QStringLiteral("openFile"), pngPath);
    QVERIFY(openPng.value(QStringLiteral("ok")).toBool());
    QCOMPARE(openPng.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
    QCOMPARE(openPng.value(QStringLiteral("width")).toInt(), 20);
    const QVariantMap savePng = FilePickerService::buildPreview(
        QStringLiteral("saveFile"), pngPath);
    QVERIFY(savePng.value(QStringLiteral("ok")).toBool());
    QCOMPARE(savePng.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
    const QVariantMap openExe = FilePickerService::buildPreview(
        QStringLiteral("openFile"), d.filePath(QStringLiteral("tool.exe")));
    QVERIFY(openExe.value(QStringLiteral("ok")).toBool());
    QCOMPARE(openExe.value(QStringLiteral("kind")).toString(), QStringLiteral("other"));
    QVERIFY(!openExe.value(QStringLiteral("iconKind")).toString().isEmpty());
}

void TestCore::filePickerServiceSelectionAndAccept()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("sub")));
    auto writeFile = [&d](const QString &name) {
        QFile f(d.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
    };
    writeFile(QStringLiteral("tool.exe"));
    writeFile(QStringLiteral("icon.ico"));
    writeFile(QStringLiteral("note.txt"));

    const QString dir = FileManagerService::normalizeInputPath(dataDir.path());
    {
        Settings s;
        FilePickerService picker(&s);
        QSignalSpy pickedSpy(&picker, &FilePickerService::picked);
        QSignalSpy cancelSpy(&picker, &FilePickerService::cancelled);
        QVERIFY(!picker.previewVisible());
        picker.setPreviewVisible(true);
        QVERIFY(picker.previewVisible());
        QVERIFY(s.fileManagerPickerPreviewVisible());

        picker.open(QStringLiteral("pickIcon"), QString(), dir);
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        auto *model = qobject_cast<FileListModel *>(picker.model());
        QVERIFY(model);
        QCOMPARE(model->count(), 2); // sub + icon.ico (filtered)
        QVERIFY(!picker.confirmEnabled());
        int rowSub = -1;
        int rowIcon = -1;
        for (int r = 0; r < model->count(); ++r) {
            const QString n = model->index(r, 0).data(FileListModel::NameRole).toString();
            if (n == QStringLiteral("sub"))
                rowSub = r;
            if (n == QStringLiteral("icon.ico"))
                rowIcon = r;
        }
        QVERIFY(rowSub >= 0);
        QVERIFY(rowIcon >= 0);
        picker.selectRow(rowSub, false, false);
        QCOMPARE(picker.selectedCount(), 0);
        picker.selectRow(rowIcon, false, false);
        QVERIFY(picker.confirmEnabled());
        QCOMPARE(picker.selectedPath(), QDir::toNativeSeparators(d.filePath(QStringLiteral("icon.ico"))));
        QCOMPARE(picker.preview().value(QStringLiteral("path")).toString(),
                 QDir::toNativeSeparators(d.filePath(QStringLiteral("icon.ico"))));
        QVERIFY(picker.preview().value(QStringLiteral("url")).toString()
                    .startsWith(QStringLiteral("file:")));
        picker.accept();
        QCOMPARE(pickedSpy.count(), 1);
        QCOMPARE(pickedSpy.at(0).at(0).toString(), picker.selectedPath());

        picker.open(QStringLiteral("openExecutable"), QString(), dir);
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        QCOMPARE(model->count(), 2); // sub + tool.exe
        int rowExe = -1;
        for (int r = 0; r < model->count(); ++r) {
            if (model->index(r, 0).data(FileListModel::NameRole).toString()
                == QStringLiteral("tool.exe"))
                rowExe = r;
        }
        QVERIFY(rowExe >= 0);
        picker.activateRow(rowExe);
        QCOMPARE(pickedSpy.count(), 2);
        QCOMPARE(pickedSpy.at(1).at(0).toString(),
                 QDir::toNativeSeparators(d.filePath(QStringLiteral("tool.exe"))));

        picker.open(QStringLiteral("openFile"), QString(), dir);
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        QCOMPARE(model->count(), 4);
        QVERIFY(picker.filterPresets().size() >= 2);
        QCOMPARE(picker.filterHint(), QStringLiteral("所有文件 (*)"));
        int rowNote = -1;
        for (int r = 0; r < model->count(); ++r) {
            if (model->index(r, 0).data(FileListModel::NameRole).toString()
                == QStringLiteral("note.txt"))
                rowNote = r;
        }
        QVERIFY(rowNote >= 0);
        picker.selectRow(rowNote, false, false);
        QVERIFY(picker.preview().value(QStringLiteral("ok")).toBool());
        QCOMPARE(picker.preview().value(QStringLiteral("kind")).toString(),
                 QStringLiteral("text"));
        QVERIFY(picker.preview().value(QStringLiteral("text")).toString().contains(
            QStringLiteral("x")));
        picker.setFilter(QStringLiteral("txt"));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && model->count() == 2, 5000);
        QCOMPARE(picker.filter(), QStringLiteral("txt"));
        picker.setFilter(QStringLiteral("*"));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && model->count() == 4, 5000);
        picker.cancel();
        QCOMPARE(cancelSpy.count(), 1);
        QVERIFY(!picker.active());

        picker.open(QStringLiteral("openFile"), QString(), dir);
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        QVERIFY(picker.navigate(QDir::toNativeSeparators(d.filePath(QStringLiteral("sub")))));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading()
                                     && picker.path()
                                         == FileManagerService::normalizeInputPath(d.filePath(QStringLiteral("sub"))),
                                 5000);
        QVERIFY(picker.canBack());
        picker.back();
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);

        // saveFile mode: suggested name, validation, extension completion,
        // overwrite warning and picking an existing file as the file name.
        picker.open(QStringLiteral("saveFile"), QStringLiteral("png;jpg;jpeg"), dir,
                    QStringLiteral("Screenshot_1.png"));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        QCOMPARE(picker.fileName(), QStringLiteral("Screenshot_1.png"));
        QVERIFY(picker.confirmEnabled());
        QCOMPARE(picker.saveFilePath(),
                 QDir(dir).filePath(QStringLiteral("Screenshot_1.png")));
        picker.setFileName(QStringLiteral("custom"));
        QCOMPARE(picker.saveFilePath(), QDir(dir).filePath(QStringLiteral("custom.png")));
        picker.setFileName(QStringLiteral("bad|name.png"));
        QVERIFY(!picker.confirmEnabled());
        QVERIFY(!picker.statusText().isEmpty());
        picker.setFileName(QStringLiteral("custom.jpg"));
        QVERIFY(picker.confirmEnabled());
        writeFile(QStringLiteral("custom.jpg"));
        QVERIFY(picker.statusText().contains(QStringLiteral("覆盖")));
        picker.setFileName(QStringLiteral("fresh"));
        const int beforeSave = pickedSpy.count();
        picker.accept();
        QCOMPARE(pickedSpy.count(), beforeSave + 1);
        QCOMPARE(pickedSpy.last().at(0).toString(),
                 QDir(dir).filePath(QStringLiteral("fresh.png")));

        picker.open(QStringLiteral("saveFile"), QStringLiteral("png;jpg;jpeg"), dir,
                    QStringLiteral("x.png"));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir
                                     && model->count() >= 1,
                                 5000);
        int rowJpg = -1;
        for (int r = 0; r < model->count(); ++r) {
            if (model->index(r, 0).data(FileListModel::NameRole).toString()
                == QStringLiteral("custom.jpg"))
                rowJpg = r;
        }
        QVERIFY(rowJpg >= 0);
        picker.selectRow(rowJpg, false, false);
        QCOMPARE(picker.fileName(), QStringLiteral("custom.jpg"));
        picker.cancel();
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::pickerOpenWithHistory()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QDir d(dataDir.path());
    auto writeFile = [&d](const QString &name) {
        QFile f(d.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("MZ");
        f.close();
    };
    writeFile(QStringLiteral("exe1.exe"));
    writeFile(QStringLiteral("exe2.exe"));
    const QString dir = FileManagerService::normalizeInputPath(dataDir.path());
    const QString exe1 = QDir::toNativeSeparators(d.filePath(QStringLiteral("exe1.exe")));
    const QString exe2 = QDir::toNativeSeparators(d.filePath(QStringLiteral("exe2.exe")));

    {
        Settings s;
        FilePickerService picker(&s);
        QSignalSpy pickedSpy(&picker, &FilePickerService::picked);

        picker.setHistoryFirst(true);
        picker.open(QStringLiteral("openExecutable"), QString(), dir);
        QCOMPARE(picker.view(), QStringLiteral("history"));
        QCOMPARE(picker.title(), QStringLiteral("打开方式"));
        QVERIFY(picker.history().isEmpty());
        QVERIFY(picker.active());

        // 选择文件 → browse the exe picker → accept records the history entry.
        picker.showBrowser();
        QCOMPARE(picker.view(), QStringLiteral("browse"));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        auto *model = qobject_cast<FileListModel *>(picker.model());
        QVERIFY(model);
        int row1 = -1;
        int row2 = -1;
        for (int r = 0; r < model->count(); ++r) {
            const QString n = model->index(r, 0).data(FileListModel::NameRole).toString();
            if (n == QStringLiteral("exe1.exe"))
                row1 = r;
            if (n == QStringLiteral("exe2.exe"))
                row2 = r;
        }
        QVERIFY(row1 >= 0);
        QVERIFY(row2 >= 0);
        picker.selectRow(row1, false, false);
        picker.accept();
        QCOMPARE(pickedSpy.count(), 1);
        QCOMPARE(pickedSpy.at(0).at(0).toString(), exe1);
        QCOMPARE(s.fileManagerOpenWithHistory(),
                 QStringList({FileManagerService::normalizeInputPath(exe1)}));
        picker.open(QStringLiteral("openExecutable"), QString(), dir);
        QCOMPARE(picker.view(), QStringLiteral("history"));
        QCOMPARE(picker.history().size(), 1);
        QCOMPARE(picker.history().at(0).toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("exe1"));
        QCOMPARE(picker.history().at(0).toMap().value(QStringLiteral("path")).toString(), exe1);
        QVERIFY(picker.history().at(0).toMap().value(QStringLiteral("exists")).toBool());

        // History row activation picks directly.
        picker.activateHistory(0);
        QCOMPARE(pickedSpy.count(), 2);
        QCOMPARE(pickedSpy.at(1).at(0).toString(), exe1);

        // Pick another exe through the browser: newest first.
        picker.open(QStringLiteral("openExecutable"), QString(), dir);
        picker.showBrowser();
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        picker.selectRow(row2, false, false);
        picker.accept();
        QCOMPARE(pickedSpy.count(), 3);
        QCOMPARE(s.fileManagerOpenWithHistory().size(), 2);
        picker.open(QStringLiteral("openExecutable"), QString(), dir);
        QCOMPARE(picker.history().size(), 2);
        QCOMPARE(picker.history().at(0).toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("exe2"));

        // Right-click delete removes only that entry.
        picker.removeHistory(0);
        QCOMPARE(picker.history().size(), 1);
        QCOMPARE(picker.history().at(0).toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("exe1"));
        QCOMPARE(s.fileManagerOpenWithHistory().size(), 1);

        picker.showHistory();
        QCOMPARE(picker.view(), QStringLiteral("history"));
        picker.cancel();
        QVERIFY(!picker.active());
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::filePickerApiGeneralization()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const QString dir = FileManagerService::normalizeInputPath(dataDir.path());
    {
        Settings s;
        FilePickerService picker(&s);
        picker.setSortKey(QStringLiteral("name"));
        picker.setSortDescending(false);

        // Explicit wildcard in a multi-pattern filter means "all files".
        QVERIFY(FilePickerService::parseFilter(
                    QStringLiteral("*.html;*.htm;*.mht;*.*")).isEmpty());
        QVERIFY(FilePickerService::isAllowedByMode(
            QStringLiteral("openFile"), QStringLiteral("*.html;*.htm;*.mht;*.*"),
            QStringLiteral("photo.png"), false));
        QVERIFY(!FilePickerService::isAllowedByMode(
            QStringLiteral("openFile"), QStringLiteral("*.csv"),
            QStringLiteral("photo.png"), false));

        // Custom title overrides the mode-derived one; empty title falls back.
        picker.open(QStringLiteral("openFile"), QStringLiteral("*.csv"), dir, QString(),
                    QStringLiteral("导入密码 CSV"));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        QCOMPARE(picker.title(), QStringLiteral("导入密码 CSV"));
        picker.open(QStringLiteral("openFile"), QStringLiteral("*.csv"), dir);
        QCOMPARE(picker.title(), QStringLiteral("选择文件"));

        // Caller-selected save extensions and default extension.
        picker.open(QStringLiteral("saveFile"), QStringLiteral("*.txt;*.json"), dir,
                    QStringLiteral("note.txt"), QStringLiteral("另存为"),
                    QStringLiteral("txt"));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        QCOMPARE(picker.title(), QStringLiteral("另存为"));
        QCOMPARE(picker.saveFilePath(), QDir(dir).filePath(QStringLiteral("note.txt")));
        picker.setFileName(QStringLiteral("note.json"));
        QVERIFY(picker.confirmEnabled());
        QCOMPARE(picker.saveFilePath(), QDir(dir).filePath(QStringLiteral("note.json")));
        picker.setFileName(QStringLiteral("note.png"));
        QVERIFY(!picker.confirmEnabled());
        picker.setFileName(QStringLiteral("note"));
        QCOMPARE(picker.saveFilePath(), QDir(dir).filePath(QStringLiteral("note.txt")));
        picker.setFileName(QStringLiteral("a.foo"));
        QVERIFY(!picker.confirmEnabled());
        picker.setFileName(QStringLiteral("CON.txt"));
        QVERIFY(!picker.confirmEnabled());
        picker.cancel();

        // Any-extension mode: "*" filter with caller default extension.
        picker.open(QStringLiteral("saveFile"), QStringLiteral("*"), dir,
                    QStringLiteral("raw"), QStringLiteral("任意"), QStringLiteral("bin"));
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        QCOMPARE(picker.saveFilePath(), QDir(dir).filePath(QStringLiteral("raw.bin")));
        picker.setFileName(QStringLiteral("a.foo"));
        QVERIFY(picker.confirmEnabled());
        QCOMPARE(picker.saveFilePath(), QDir(dir).filePath(QStringLiteral("a.foo")));
        picker.setFileName(QStringLiteral("bad|name"));
        QVERIFY(!picker.confirmEnabled());
        picker.cancel();

        // Multi-select in open mode: Ctrl toggles, Shift selects a range from
        // the anchor, Ctrl+A selects every allowed file, and accept reports
        // the selected paths in display order via pickedMany().
        auto writeFile = [&dataDir](const QString &name) {
            QFile f(QDir(dataDir.path()).filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
            f.close();
        };
        writeFile(QStringLiteral("m1.txt"));
        writeFile(QStringLiteral("m2.txt"));
        writeFile(QStringLiteral("m3.txt"));
        writeFile(QStringLiteral("m4.png"));
        QSignalSpy manySpy(&picker, &FilePickerService::pickedMany);
        picker.open(QStringLiteral("openFile"), QStringLiteral("*.txt"), dir, QString(),
                    QString(), QString(), true);
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        auto *multiModel = qobject_cast<FileListModel *>(picker.model());
        QVERIFY(multiModel);
        QCOMPARE(multiModel->count(), 3);
        QVERIFY(picker.multi());
        auto rowFor = [multiModel](const QString &name) {
            for (int r = 0; r < multiModel->count(); ++r) {
                if (multiModel->index(r, 0).data(FileListModel::NameRole).toString() == name)
                    return r;
            }
            return -1;
        };
        const int mr1 = rowFor(QStringLiteral("m1.txt"));
        const int mr2 = rowFor(QStringLiteral("m2.txt"));
        const int mr3 = rowFor(QStringLiteral("m3.txt"));
        QVERIFY(mr1 >= 0 && mr2 >= 0 && mr3 >= 0);
        picker.selectRow(mr1, false, false);
        picker.selectRow(mr2, true, false);
        QCOMPARE(picker.selectedCount(), 2);
        picker.selectRow(mr3, false, true);
        QCOMPARE(picker.selectedPathsOrdered().size(), 3);
        QCOMPARE(picker.primaryText(), QStringLiteral("打开 3 项"));
        QVERIFY(picker.confirmEnabled());
        picker.accept();
        QCOMPARE(manySpy.count(), 1);
        const QStringList pickedPaths = manySpy.at(0).at(0).toStringList();
        QCOMPARE(pickedPaths.size(), 3);
        QCOMPARE(pickedPaths.at(0),
                 QDir::toNativeSeparators(QDir(dir).filePath(QStringLiteral("m1.txt"))));
        QCOMPARE(pickedPaths.at(1),
                 QDir::toNativeSeparators(QDir(dir).filePath(QStringLiteral("m2.txt"))));
        QCOMPARE(pickedPaths.at(2),
                 QDir::toNativeSeparators(QDir(dir).filePath(QStringLiteral("m3.txt"))));

        picker.open(QStringLiteral("openFile"), QStringLiteral("*.txt"), dir, QString(),
                    QString(), QString(), true);
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        picker.selectAll();
        QCOMPARE(picker.selectedPathsOrdered().size(), 3);
        picker.selectRow(mr2, true, false);
        QCOMPARE(picker.selectedPathsOrdered().size(), 2);
        picker.clearSelection();
        QVERIFY(!picker.confirmEnabled());
        picker.cancel();

        // Save / folder modes ignore multi (single selection semantics).
        picker.open(QStringLiteral("saveFile"), QStringLiteral("*.txt"), dir,
                    QStringLiteral("out.txt"), QString(), QString(), true);
        QVERIFY(!picker.multi());
        picker.cancel();
        picker.open(QStringLiteral("pickFolder"), QString(), dir, QString(), QString(),
                    QString(), true);
        QVERIFY(!picker.multi());
        picker.cancel();
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::pickerAutoRefreshSelectionSizeAndOps()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    const QByteArray prevConfig = qgetenv("TENDER_CONFIG_DIR");
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const QString dir = FileManagerService::normalizeInputPath(dataDir.path());
    QDir d(dataDir.path());
    QVERIFY(QDir().mkpath(d.filePath(QStringLiteral("sub"))));
    auto writeFile = [&d](const QString &name, const QByteArray &bytes) {
        QFile f(d.filePath(name));
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(bytes);
        f.close();
        return true;
    };
    QVERIFY(writeFile(QStringLiteral("a.txt"), QByteArray("hello")));
    QVERIFY(writeFile(QStringLiteral("b.txt"), QByteArray("xy")));
    {
        Settings s;
        FilePickerService picker(&s);
        picker.setSortKey(QStringLiteral("name"));
        picker.setSortDescending(false);
        picker.open(QStringLiteral("openFile"), QStringLiteral("*.txt"), dir);
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading() && picker.path() == dir, 5000);
        auto *model = qobject_cast<FileListModel *>(picker.model());
        QVERIFY(model);
        QTRY_COMPARE_WITH_TIMEOUT(model->count(), 3, 3000);
        auto rowFor = [model](const QString &name) {
            for (int r = 0; r < model->count(); ++r) {
                if (model->index(r, 0).data(FileListModel::NameRole).toString() == name)
                    return r;
            }
            return -1;
        };
        const int ra = rowFor(QStringLiteral("a.txt"));
        QVERIFY(ra >= 0);
        QVERIFY(picker.rowSelectable(ra));
        picker.selectRow(ra, false, false);
        QCOMPARE(picker.selectedRow(), ra);
        QCOMPARE(picker.selectedPaths().size(), 1);
        QCOMPARE(picker.selectedSizeText(), FileListModel::formatSize(5));
        QVERIFY(picker.statusText().contains(FileListModel::formatSize(5)));
        QCOMPARE(picker.rowName(ra), QStringLiteral("a.txt"));

        // Auto-refresh picks up new files and preserves the selection.
        QVERIFY(writeFile(QStringLiteral("c.txt"), QByteArray("z")));
        QTRY_VERIFY_WITH_TIMEOUT(model->count() == 4, 5000);
        QCOMPARE(picker.selectedPaths().size(), 1);
        QCOMPARE(picker.selectedPaths().first(),
                 FileManagerService::normalizeInputPath(d.filePath(QStringLiteral("a.txt"))));

        // setWatching(false) pauses refresh (rename editor); true resumes.
        picker.setWatching(false);
        QVERIFY(writeFile(QStringLiteral("d.txt"), QByteArray("z")));
        QTest::qWait(700);
        QCOMPARE(model->count(), 4);
        picker.setWatching(true);
        QTRY_VERIFY_WITH_TIMEOUT(model->count() == 5, 5000);

        // Menu items, name validation and op signals.
        QVERIFY(!picker.isValidNewName(QStringLiteral("bad|name")));
        QVERIFY(picker.isValidNewName(QStringLiteral("renamed.txt")));
        auto hasId = [](const QVariantList &items, const QString &id) {
            for (const QVariant &v : items) {
                if (v.toMap().value(QStringLiteral("id")).toString() == id)
                    return true;
            }
            return false;
        };
        const int raNow = rowFor(QStringLiteral("a.txt"));
        const QVariantList cardMenu = picker.contextMenuItems(picker.rowPath(raNow), false);
        QVERIFY(hasId(cardMenu, QStringLiteral("rename")));
        QVERIFY(hasId(cardMenu, QStringLiteral("copy")));
        QVERIFY(hasId(cardMenu, QStringLiteral("cut")));
        QVERIFY(hasId(cardMenu, QStringLiteral("delete")));
        QVERIFY(hasId(cardMenu, QStringLiteral("copyPath")));
        QVERIFY(hasId(cardMenu, QStringLiteral("openInExplorer")));
        const QVariantList bgMenu = picker.contextMenuItems(QString(), true);
        QVERIFY(hasId(bgMenu, QStringLiteral("newFolder")));
        QVERIFY(hasId(bgMenu, QStringLiteral("paste")));
        QVERIFY(hasId(bgMenu, QStringLiteral("refresh")));

        QSignalSpy renameSpy(&picker, &FilePickerService::renameRequested);
        QVERIFY(picker.requestRename(picker.rowPath(raNow), QStringLiteral("renamed.txt")));
        QCOMPARE(renameSpy.count(), 1);
        QCOMPARE(renameSpy.at(0).at(1).toString(), QStringLiteral("renamed.txt"));

        QSignalSpy folderSpy(&picker, &FilePickerService::newFolderRequested);
        picker.createNewFolder();
        QCOMPARE(folderSpy.count(), 1);
        QCOMPARE(folderSpy.at(0).at(0).toString(), dir);

        QSignalSpy transferSpy(&picker, &FilePickerService::transferRequested);
        picker.selectRow(rowFor(QStringLiteral("b.txt")), false, false);
        picker.deleteSelection(false);
        QCOMPARE(transferSpy.count(), 1);
        QCOMPARE(transferSpy.at(0).at(0).toString(), QStringLiteral("delete"));
        QCOMPARE(transferSpy.at(0).at(3).toBool(), false);

        transferSpy.clear();
        const QString subNormalized =
            FileManagerService::normalizeInputPath(d.filePath(QStringLiteral("sub")));
        picker.dropPaths(QVariantList{d.filePath(QStringLiteral("b.txt"))}, subNormalized,
                         QStringLiteral("copy"));
        QCOMPARE(transferSpy.count(), 1);
        QCOMPARE(transferSpy.at(0).at(0).toString(), QStringLiteral("copy"));
        QCOMPARE(transferSpy.at(0).at(2).toString(), subNormalized);

        // finishTransfer refreshes and selects the produced name.
        QVERIFY(QFile::rename(d.filePath(QStringLiteral("a.txt")),
                              d.filePath(QStringLiteral("renamed.txt"))));
        picker.finishTransfer(QStringList{QStringLiteral("renamed.txt")}, false, false);
        QTRY_VERIFY_WITH_TIMEOUT(!picker.loading(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(model->count() == 5, 3000);
        QCOMPARE(picker.selectedPaths().size(), 1);
        QCOMPARE(QFileInfo(picker.selectedPaths().first()).fileName(),
                 QStringLiteral("renamed.txt"));
        picker.cancel();
    }
    if (prevConfig.isEmpty())
        qunsetenv("TENDER_CONFIG_DIR");
    else
        qputenv("TENDER_CONFIG_DIR", prevConfig);
}

void TestCore::pickerIpcProtocolAndService()
{
    QJsonObject req;
    req.insert(QStringLiteral("v"), 1);
    req.insert(QStringLiteral("id"), QStringLiteral("req-1"));
    req.insert(QStringLiteral("mode"), QStringLiteral("open"));
    req.insert(QStringLiteral("title"), QStringLiteral("导入 Cookie 文件"));
    req.insert(QStringLiteral("filter"), QStringLiteral("*.txt;*.cookies"));
    req.insert(QStringLiteral("ownerHwnd"), QStringLiteral("12345"));
    req.insert(QStringLiteral("ownerRect"), QJsonArray({100, 200, 800, 600}));
    PickerIpcRequest parsed;
    QString err;
    QVERIFY2(PickerIpcService::parseRequest(req, &parsed, &err), qPrintable(err));
    QCOMPARE(parsed.id, QStringLiteral("req-1"));
    QCOMPARE(parsed.mode, QStringLiteral("open"));
    QCOMPARE(parsed.title, QStringLiteral("导入 Cookie 文件"));
    QCOMPARE(parsed.filter, QStringLiteral("*.txt;*.cookies"));
    QCOMPARE(parsed.ownerHwnd, quintptr(12345));
    QCOMPARE(parsed.ownerRect, QRect(100, 200, 800, 600));

    req.insert(QStringLiteral("mode"), QStringLiteral("pickFolder"));
    QVERIFY(PickerIpcService::parseRequest(req, &parsed, &err));
    QCOMPARE(parsed.mode, QStringLiteral("folder"));

    auto expectInvalid = [](QJsonObject o) {
        PickerIpcRequest r;
        QString e;
        return !PickerIpcService::parseRequest(o, &r, &e) && !e.isEmpty();
    };
    {
        QJsonObject bad = req;
        bad.insert(QStringLiteral("v"), 2);
        QVERIFY(expectInvalid(bad));
    }
    {
        QJsonObject bad = req;
        bad.insert(QStringLiteral("id"), QString());
        QVERIFY(expectInvalid(bad));
    }
    {
        QJsonObject bad = req;
        bad.insert(QStringLiteral("mode"), QStringLiteral("bogus"));
        QVERIFY(expectInvalid(bad));
    }
    {
        // multi is only valid for open mode (current req is pickFolder).
        QJsonObject bad = req;
        bad.insert(QStringLiteral("multi"), true);
        QVERIFY(expectInvalid(bad));
        QJsonObject saveMulti = req;
        saveMulti.insert(QStringLiteral("mode"), QStringLiteral("save"));
        saveMulti.insert(QStringLiteral("multi"), true);
        QVERIFY(expectInvalid(saveMulti));
        QJsonObject nonBool = req;
        nonBool.insert(QStringLiteral("mode"), QStringLiteral("open"));
        nonBool.insert(QStringLiteral("multi"), QStringLiteral("yes"));
        QVERIFY(expectInvalid(nonBool));
    }
    {
        QJsonObject multiReq = req;
        multiReq.insert(QStringLiteral("mode"), QStringLiteral("open"));
        multiReq.insert(QStringLiteral("multi"), true);
        PickerIpcRequest parsedMulti;
        QString multiErr;
        QVERIFY2(PickerIpcService::parseRequest(multiReq, &parsedMulti, &multiErr),
                 qPrintable(multiErr));
        QVERIFY(parsedMulti.multi);
        QCOMPARE(parsedMulti.mode, QStringLiteral("open"));
        multiReq.insert(QStringLiteral("multi"), false);
        QVERIFY(PickerIpcService::parseRequest(multiReq, &parsedMulti, &multiErr));
        QVERIFY(!parsedMulti.multi);
    }
    {
        QJsonObject bad = req;
        bad.insert(QStringLiteral("title"), QString(300, QLatin1Char('x')));
        QVERIFY(expectInvalid(bad));
    }

    const QJsonObject resp = PickerIpcService::makeResponse(
        QStringLiteral("req-1"), QStringLiteral("ok"),
        {QStringLiteral("C:/tmp/a.txt")}, QString());
    QCOMPARE(resp.value(QStringLiteral("result")).toString(), QStringLiteral("ok"));
    QCOMPARE(resp.value(QStringLiteral("paths")).toArray().size(), 1);
    QCOMPARE(resp.value(QStringLiteral("paths")).toArray().at(0).toString(),
             QDir::toNativeSeparators(QStringLiteral("C:/tmp/a.txt")));
    const QJsonObject multiResp = PickerIpcService::makeResponse(
        QStringLiteral("req-m"), QStringLiteral("ok"),
        {QStringLiteral("C:/tmp/a.txt"), QStringLiteral("C:/tmp/b.txt")}, QString());
    QCOMPARE(multiResp.value(QStringLiteral("paths")).toArray().size(), 2);
    QCOMPARE(multiResp.value(QStringLiteral("paths")).toArray().at(0).toString(),
             QDir::toNativeSeparators(QStringLiteral("C:/tmp/a.txt")));
    QCOMPARE(multiResp.value(QStringLiteral("paths")).toArray().at(1).toString(),
             QDir::toNativeSeparators(QStringLiteral("C:/tmp/b.txt")));

    // Live request/response over a local socket (unique name; never touches
    // the real Tender.Picker.v1 endpoint).
    PickerIpcService svc;
    const QString name = QStringLiteral("Tender.Picker.Test.%1")
                             .arg(QCoreApplication::applicationPid());
    QVERIFY2(svc.listen(name, &err), qPrintable(err));
    QSignalSpy reqSpy(&svc, &PickerIpcService::pickRequested);
    QSignalSpy discSpy(&svc, &PickerIpcService::clientDisconnected);

    auto readLine = [](QLocalSocket &sock, int timeoutMs, QByteArray *out) {
        QElapsedTimer t;
        t.start();
        QByteArray buf;
        while (t.elapsed() < timeoutMs) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            buf += sock.readAll();
            const int nl = buf.indexOf('\n');
            if (nl >= 0) {
                *out = buf.left(nl);
                return true;
            }
            QTest::qWait(5);
        }
        return false;
    };
    auto writeRequest = [](QLocalSocket &sock, const QJsonObject &obj) {
        sock.write(QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n');
        sock.flush();
    };

    QLocalSocket client;
    client.connectToServer(name);
    QVERIFY(client.waitForConnected(1000));
    writeRequest(client, req);
    QTRY_COMPARE_WITH_TIMEOUT(reqSpy.count(), 1, 2000);
    QVERIFY(svc.hasActiveRequest());

    // Second request while one is active gets an immediate busy response.
    QLocalSocket busyClient;
    busyClient.connectToServer(name);
    QVERIFY(busyClient.waitForConnected(1000));
    QJsonObject second = req;
    second.insert(QStringLiteral("id"), QStringLiteral("req-2"));
    writeRequest(busyClient, second);
    QByteArray busyLine;
    QVERIFY(readLine(busyClient, 2000, &busyLine));
    QCOMPARE(QJsonDocument::fromJson(busyLine).object()
                 .value(QStringLiteral("result")).toString(),
             QStringLiteral("busy"));

    svc.finish(QStringLiteral("ok"), {QStringLiteral("C:/tmp/picked.csv")}, QString());
    QByteArray line;
    QVERIFY(readLine(client, 2000, &line));
    const QJsonObject response = QJsonDocument::fromJson(line).object();
    QCOMPARE(response.value(QStringLiteral("id")).toString(), QStringLiteral("req-1"));
    QCOMPARE(response.value(QStringLiteral("result")).toString(), QStringLiteral("ok"));
    QCOMPARE(response.value(QStringLiteral("paths")).toArray().at(0).toString(),
             QDir::toNativeSeparators(QStringLiteral("C:/tmp/picked.csv")));
    QVERIFY(!svc.hasActiveRequest());

    // Client disconnect cancels the in-flight request.
    QLocalSocket discardClient;
    discardClient.connectToServer(name);
    QVERIFY(discardClient.waitForConnected(1000));
    QJsonObject third = req;
    third.insert(QStringLiteral("id"), QStringLiteral("req-3"));
    writeRequest(discardClient, third);
    QTRY_COMPARE_WITH_TIMEOUT(reqSpy.count(), 2, 2000);
    QVERIFY(svc.hasActiveRequest());
    discardClient.abort();
    QTRY_COMPARE_WITH_TIMEOUT(discSpy.count(), 1, 2000);
    QVERIFY(!svc.hasActiveRequest());

    // Malformed JSON gets an error response without crashing.
    QLocalSocket badClient;
    badClient.connectToServer(name);
    QVERIFY(badClient.waitForConnected(1000));
    badClient.write("not json\n");
    badClient.flush();
    QByteArray badLine;
    QVERIFY(readLine(badClient, 2000, &badLine));
    QCOMPARE(QJsonDocument::fromJson(badLine).object()
                 .value(QStringLiteral("result")).toString(),
             QStringLiteral("error"));

    svc.close();
}

void TestCore::transferRulesConflictAndNames()
{
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("move"), 32),
             QStringLiteral("unlock:move"));
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("delete"), 5),
             QStringLiteral("unlock:delete"));
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("rename"), 33),
             QStringLiteral("unlock:rename"));
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("copy"), 32),
             QStringLiteral("error"));
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("copy"), 80),
             QStringLiteral("conflict"));
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("move"), 183),
             QStringLiteral("conflict"));
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("rename"), 80),
             QStringLiteral("conflict"));
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("delete"), 80),
             QStringLiteral("error"));
    QCOMPARE(FileTransferService::classifyConflict(QStringLiteral("move"), 112),
             QStringLiteral("error"));
    QVERIFY(FileTransferService::isBusyError(5));
    QVERIFY(FileTransferService::isBusyError(32));
    QVERIFY(FileTransferService::isBusyError(33));
    QVERIFY(!FileTransferService::isBusyError(80));
    QVERIFY(FileTransferService::isNameConflictError(80));
    QVERIFY(FileTransferService::isNameConflictError(183));
    QCOMPARE(FileTransferService::unlockHintFor(QStringLiteral("move"), 32),
             QStringLiteral("move"));
    QCOMPARE(FileTransferService::unlockHintFor(QStringLiteral("copy"), 32), QString());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto touch = [&dir](const QString &name) {
        QFile f(QDir(dir.path()).filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
    };
    touch(QStringLiteral("a.txt"));
    QCOMPARE(FileTransferService::keepBothName(dir.path(), QStringLiteral("a.txt")),
             QStringLiteral("a (2).txt"));
    touch(QStringLiteral("a (2).txt"));
    QCOMPARE(FileTransferService::keepBothName(dir.path(), QStringLiteral("a.txt")),
             QStringLiteral("a (3).txt"));
    touch(QStringLiteral("archive.tar.gz"));
    QCOMPARE(FileTransferService::keepBothName(dir.path(), QStringLiteral("archive.tar.gz")),
             QStringLiteral("archive.tar (2).gz"));
    touch(QStringLiteral("readme"));
    QCOMPARE(FileTransferService::keepBothName(dir.path(), QStringLiteral("readme")),
             QStringLiteral("readme (2)"));
    touch(QStringLiteral("x (2).txt"));
    QCOMPARE(FileTransferService::keepBothName(dir.path(), QStringLiteral("x (2).txt")),
             QStringLiteral("x (3).txt"));
    QTemporaryDir caseDir;
    QVERIFY(caseDir.isValid());
    QFile upper(QDir(caseDir.path()).filePath(QStringLiteral("A.TXT")));
    QVERIFY(upper.open(QIODevice::WriteOnly));
    upper.write("x");
    upper.close();
    QCOMPARE(FileTransferService::keepBothName(caseDir.path(), QStringLiteral("a.txt")),
             QStringLiteral("a (2).txt"));

    QVERIFY(FileTransferService::isDescendantOrSelf(QStringLiteral("C:\\foo\\bar"),
                                                    QStringLiteral("C:\\foo")));
    QVERIFY(FileTransferService::isDescendantOrSelf(QStringLiteral("C:\\foo"),
                                                    QStringLiteral("C:\\foo")));
    QVERIFY(FileTransferService::isDescendantOrSelf(QStringLiteral("C:\\FOO\\bar"),
                                                    QStringLiteral("c:\\foo")));
    QVERIFY(!FileTransferService::isDescendantOrSelf(QStringLiteral("C:\\foobar"),
                                                     QStringLiteral("C:\\foo")));
    QVERIFY(!FileTransferService::isDescendantOrSelf(QStringLiteral("D:\\x"),
                                                     QStringLiteral("C:\\")));
    QVERIFY(FileTransferService::isDescendantOrSelf(QStringLiteral("C:\\Windows"),
                                                    QStringLiteral("C:\\")));

    QCOMPARE(FileTransferService::formatSpeed(0), QString());
    QVERIFY(FileTransferService::formatSpeed(512).contains(QStringLiteral("B/s")));
    QCOMPARE(FileTransferService::formatSpeed(1536), QStringLiteral("1.5 KB/s"));
    QCOMPARE(FileTransferService::formatEta(-1), QString());
    QCOMPARE(FileTransferService::formatEta(500), QStringLiteral("<1 秒"));
    QCOMPARE(FileTransferService::formatEta(65000), QStringLiteral("1 分 5 秒"));
    QCOMPARE(FileTransferService::actionLabel(QStringLiteral("copy")), QStringLiteral("复制"));

    QVariantMap c;
    c.insert(QStringLiteral("kind"), QStringLiteral("move"));
    c.insert(QStringLiteral("errorCode"), 32);
    const QVariantMap r = FileTransferService::classifyCase(c);
    QCOMPARE(r.value(QStringLiteral("dialog")).toString(), QStringLiteral("unlock"));
    QCOMPARE(r.value(QStringLiteral("unlockHint")).toString(), QStringLiteral("move"));
    QVERIFY(r.value(QStringLiteral("retry")).toBool());
    c.insert(QStringLiteral("kind"), QStringLiteral("rename"));
    c.insert(QStringLiteral("errorCode"), 80);
    const QVariantMap r2 = FileTransferService::classifyCase(c);
    QCOMPARE(r2.value(QStringLiteral("dialog")).toString(), QStringLiteral("conflictDialog"));
    const QStringList opts = r2.value(QStringLiteral("options")).toStringList();
    QVERIFY(opts.contains(QStringLiteral("replace")));
    QVERIFY(opts.contains(QStringLiteral("cancel")));
    QVERIFY(!opts.contains(QStringLiteral("keepBoth")));
}

void TestCore::transferConflictProbe()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile existing(QDir(dir.path()).filePath(QStringLiteral("a.txt")));
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.write("x");
    existing.close();

    QJsonArray cases;
    auto addCase = [&cases](const QString &kind, int code,
                            const QString &dirPath = QString(),
                            const QString &name = QString()) {
        QJsonObject o;
        o.insert(QStringLiteral("kind"), kind);
        o.insert(QStringLiteral("errorCode"), code);
        if (!dirPath.isEmpty())
            o.insert(QStringLiteral("dir"), dirPath);
        if (!name.isEmpty())
            o.insert(QStringLiteral("name"), name);
        cases.append(o);
    };
    addCase(QStringLiteral("move"), 32);
    addCase(QStringLiteral("delete"), 5);
    addCase(QStringLiteral("rename"), 33);
    addCase(QStringLiteral("copy"), 32);
    addCase(QStringLiteral("copy"), 80, dir.path(), QStringLiteral("a.txt"));
    addCase(QStringLiteral("rename"), 183);
    addCase(QStringLiteral("move"), 112);

    QJsonObject spec;
    spec.insert(QStringLiteral("cases"), cases);
    const QString specPath = QDir(dir.path()).filePath(QStringLiteral("cases.json"));
    const QString outPath = QDir(dir.path()).filePath(QStringLiteral("cases.out.json"));
    QFile specFile(specPath);
    QVERIFY(specFile.open(QIODevice::WriteOnly));
    specFile.write(QJsonDocument(spec).toJson());
    specFile.close();

    QVERIFY(FileTransferService::probeConflictToFile(specPath, outPath));
    QFile outFile(outPath);
    QVERIFY(outFile.open(QIODevice::ReadOnly));
    const QJsonArray results = QJsonDocument::fromJson(outFile.readAll())
                                   .object()
                                   .value(QStringLiteral("results"))
                                   .toArray();
    QCOMPARE(results.size(), 7);
    QCOMPARE(results.at(0).toObject().value(QStringLiteral("dialog")).toString(),
             QStringLiteral("unlock"));
    QCOMPARE(results.at(0).toObject().value(QStringLiteral("unlockHint")).toString(),
             QStringLiteral("move"));
    QCOMPARE(results.at(1).toObject().value(QStringLiteral("unlockHint")).toString(),
             QStringLiteral("delete"));
    QCOMPARE(results.at(2).toObject().value(QStringLiteral("unlockHint")).toString(),
             QStringLiteral("rename"));
    QCOMPARE(results.at(3).toObject().value(QStringLiteral("dialog")).toString(),
             QStringLiteral("errorDialog"));
    QCOMPARE(results.at(4).toObject().value(QStringLiteral("dialog")).toString(),
             QStringLiteral("conflictDialog"));
    QCOMPARE(results.at(4).toObject().value(QStringLiteral("keepBothName")).toString(),
             QStringLiteral("a (2).txt"));
    QCOMPARE(results.at(5).toObject().value(QStringLiteral("dialog")).toString(),
             QStringLiteral("conflictDialog"));
    QCOMPARE(results.at(6).toObject().value(QStringLiteral("dialog")).toString(),
             QStringLiteral("errorDialog"));
}

void TestCore::transferProbeScripted()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkdir(QStringLiteral("src")));
    QVERIFY(r.mkdir(QStringLiteral("dest")));
    QVERIFY(r.mkdir(QStringLiteral("src/sub")));
    QVERIFY(r.mkdir(QStringLiteral("src/sub/inner")));
    auto writeText = [](const QString &path, const QByteArray &data) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(data);
        return true;
    };
    auto readText = [](const QString &path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return QByteArray();
        return f.readAll();
    };
    const QString srcDir = QDir::toNativeSeparators(r.filePath(QStringLiteral("src")));
    const QString destDir = QDir::toNativeSeparators(r.filePath(QStringLiteral("dest")));
    const QString aTxt = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("a.txt")));
    const QString bTxt = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("b.txt")));
    const QString mvTxt = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("mv.txt")));
    const QString delTxt = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("del.txt")));
    const QString renTxt = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("ren.txt")));
    const QString subDir = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("sub")));
    const QString innerDir = QDir::toNativeSeparators(QDir(subDir).filePath(QStringLiteral("inner")));
    QVERIFY(writeText(aTxt, "new-a"));
    QVERIFY(writeText(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("a.txt"))), "old-a"));
    QVERIFY(writeText(bTxt, "bee"));
    QVERIFY(writeText(mvTxt, "move-me"));
    QVERIFY(writeText(delTxt, "delete-me"));
    QVERIFY(writeText(renTxt, "rename-me"));
    QVERIFY(writeText(QDir::toNativeSeparators(QDir(subDir).filePath(QStringLiteral("c.txt"))), "cee"));

    QJsonArray ops;
    auto op = [&ops](const QString &kind, const QStringList &sources, const QString &dest,
                     const QString &conflict = QString(), const QString &newName = QString(),
                     bool permanent = false) {
        QJsonObject o;
        o.insert(QStringLiteral("kind"), kind);
        o.insert(QStringLiteral("sources"), QJsonArray::fromStringList(sources));
        if (!dest.isEmpty()) {
            if (kind == QStringLiteral("rename") || kind == QStringLiteral("delete"))
                o.insert(QStringLiteral("dest"), dest); // ignored unless destDir
            o.insert(QStringLiteral("dest"), dest);
        }
        if (!conflict.isEmpty())
            o.insert(QStringLiteral("conflict"), conflict);
        if (!newName.isEmpty())
            o.insert(QStringLiteral("newName"), newName);
        if (permanent)
            o.insert(QStringLiteral("permanent"), true);
        ops.append(o);
    };
    op(QStringLiteral("copy"), {aTxt}, destDir, QStringLiteral("keepBoth"));
    op(QStringLiteral("copy"), {bTxt}, destDir, QStringLiteral("replace"));
    op(QStringLiteral("copy"), {bTxt}, destDir, QStringLiteral("replace"));
    op(QStringLiteral("copy"), {bTxt}, destDir, QStringLiteral("skip"));
    op(QStringLiteral("copy"), {subDir}, destDir, QStringLiteral("keepBoth"));
    op(QStringLiteral("move"), {mvTxt}, destDir);
    op(QStringLiteral("delete"), {delTxt}, QString(), QString(), QString(), true);
    op(QStringLiteral("rename"), {renTxt}, QString(), QString(), QStringLiteral("renamed.txt"));
    op(QStringLiteral("newFolder"), {destDir}, QString(), QString(), QStringLiteral("新建文件夹"));
    op(QStringLiteral("move"), {subDir}, innerDir);

    const QString outPath = r.filePath(QStringLiteral("probe.out.json"));
    QJsonObject spec;
    spec.insert(QStringLiteral("out"), outPath);
    spec.insert(QStringLiteral("ops"), ops);
    const QString specPath = r.filePath(QStringLiteral("probe.json"));
    QFile specFile(specPath);
    QVERIFY(specFile.open(QIODevice::WriteOnly));
    specFile.write(QJsonDocument(spec).toJson());
    specFile.close();

    QVERIFY(FileTransferService::probeTransferToFile(specPath));
    QFile outFile(outPath);
    QVERIFY(outFile.open(QIODevice::ReadOnly));
    const QJsonArray resultOps = QJsonDocument::fromJson(outFile.readAll())
                                     .object()
                                     .value(QStringLiteral("ops"))
                                     .toArray();
    QCOMPARE(resultOps.size(), 10);

    auto result = [&resultOps](int i) { return resultOps.at(i).toObject(); };
    auto producedNames = [&result](int i) {
        QStringList names;
        for (const QJsonValue &v : result(i).value(QStringLiteral("producedNames")).toArray())
            names.append(v.toString());
        return names;
    };

    QCOMPARE(result(0).value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QCOMPARE(producedNames(0), QStringList({QStringLiteral("a (2).txt")}));
    QCOMPARE(readText(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("a.txt")))),
             QByteArray("old-a"));
    QCOMPARE(readText(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("a (2).txt")))),
             QByteArray("new-a"));

    QCOMPARE(result(1).value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QCOMPARE(readText(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("b.txt")))),
             QByteArray("bee"));
    QCOMPARE(result(2).value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QVERIFY(producedNames(3).isEmpty());
    QCOMPARE(result(3).value(QStringLiteral("state")).toString(), QStringLiteral("done"));

    QCOMPARE(result(4).value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QCOMPARE(readText(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("sub/c.txt")))),
             QByteArray("cee"));

    QCOMPARE(result(5).value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QVERIFY(!QFileInfo::exists(mvTxt));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("mv.txt")))));
    QCOMPARE(result(5).value(QStringLiteral("sourceExists")).toArray().at(0).toBool(), false);

    QCOMPARE(result(6).value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QVERIFY(!QFileInfo::exists(delTxt));

    QCOMPARE(result(7).value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QVERIFY(!QFileInfo::exists(renTxt));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("renamed.txt")))));
    QCOMPARE(producedNames(7), QStringList({QStringLiteral("renamed.txt")}));

    QCOMPARE(result(8).value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QVERIFY(QDir(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("新建文件夹")))).exists());
    QCOMPARE(producedNames(8), QStringList({QStringLiteral("新建文件夹")}));

    QCOMPARE(result(9).value(QStringLiteral("state")).toString(), QStringLiteral("failed"));
    QVERIFY(result(9).value(QStringLiteral("error")).toString().contains(QStringLiteral("子文件夹")));
    QVERIFY(QFileInfo::exists(subDir));
}

void TestCore::transferServiceQueueConflictAndUnlock()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkdir(QStringLiteral("src")));
    QVERIFY(r.mkdir(QStringLiteral("dest")));
    auto writeText = [](const QString &path, const QByteArray &data) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(data);
        return true;
    };
    const QString srcDir = QDir::toNativeSeparators(r.filePath(QStringLiteral("src")));
    const QString destDir = QDir::toNativeSeparators(r.filePath(QStringLiteral("dest")));
    const QString aTxt = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("a.txt")));
    const QString bTxt = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("b.txt")));
    const QString locked = QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("locked.txt")));
    QVERIFY(writeText(aTxt, "aaa"));
    QVERIFY(writeText(bTxt, "bbb"));
    QVERIFY(writeText(locked, "locked"));
    QVERIFY(writeText(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("b.txt"))), "old-b"));

    {
        FileTransferService svc;
        QSignalSpy finished(&svc, &FileTransferService::taskFinished);
        QSignalSpy closeSpy(&svc, &FileTransferService::closeWindowRequested);

        const int id1 = svc.enqueueCopy({aTxt}, destDir);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 5000);
        QCOMPARE(svc.tasks().at(0).toMap().value(QStringLiteral("state")).toString(),
                 QStringLiteral("done"));
        QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("a.txt")))));

        const int id2 = svc.enqueueCopy({bTxt}, destDir);
        QTRY_VERIFY_WITH_TIMEOUT(!svc.conflictInfo().isEmpty(), 5000);
        QCOMPARE(svc.conflictInfo().value(QStringLiteral("type")).toString(),
                 QStringLiteral("nameConflict"));
        const QVariantList opts = svc.conflictInfo().value(QStringLiteral("options")).toList();
        QVERIFY(opts.contains(QStringLiteral("replace")));
        QVERIFY(opts.contains(QStringLiteral("keepBoth")));
        QVERIFY(opts.contains(QStringLiteral("allKeepBoth")));
        svc.resolveConflict(QStringLiteral("keepBoth"));
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 2, 5000);
        const QVariantMap task2 = svc.tasks().at(1).toMap();
        QCOMPARE(task2.value(QStringLiteral("id")).toInt(), id2);
        QCOMPARE(task2.value(QStringLiteral("state")).toString(), QStringLiteral("done"));
        QVERIFY(task2.value(QStringLiteral("producedNames")).toStringList()
                    .contains(QStringLiteral("b (2).txt")));
        QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("b (2).txt")))));

        HANDLE h = CreateFileW(locked.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(h != INVALID_HANDLE_VALUE);
        QSignalSpy unlockSpy(&svc, &FileTransferService::unlockRequested);
        QSignalSpy windowSpy(&svc, &FileTransferService::windowRequested);
        const int id3 = svc.enqueueMove({locked}, destDir);
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == 1, 5000);
        QCOMPARE(unlockSpy.at(0).at(0).toString(), locked);
        QCOMPARE(unlockSpy.at(0).at(1).toString(), QStringLiteral("move"));
        QCOMPARE(unlockSpy.at(0).at(2).toString(),
                 QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("locked.txt"))));
        QVERIFY(svc.conflictInfo().isEmpty());
        // Waiting for Unlock must not pop the transfer window after 1.2s.
        QTest::qWait(1350);
        QCOMPARE(windowSpy.count(), 0);
        svc.handleUnlockResult(locked, false);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 3, 5000);
        // Failed/cancelled tasks are discarded (not kept in the window).
        bool hasFailedTask = false;
        for (const QVariant &v : svc.tasks()) {
            if (v.toMap().value(QStringLiteral("id")).toInt() == id3)
                hasFailedTask = true;
        }
        QVERIFY(!hasFailedTask);
        QVERIFY(QFileInfo::exists(locked));
        QTRY_VERIFY_WITH_TIMEOUT(closeSpy.count() >= 1, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 3000);

        // Rename lock conflict also goes straight to Unlock, never the transfer window.
        const int unlockBefore = unlockSpy.count();
        svc.enqueueRename(locked, QStringLiteral("locked2.txt"));
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == unlockBefore + 1, 5000);
        QCOMPARE(unlockSpy.at(unlockBefore).at(1).toString(), QStringLiteral("rename"));
        QTest::qWait(1350);
        QCOMPARE(windowSpy.count(), 0);
        svc.handleUnlockResult(locked, false);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 4, 5000);
        QVERIFY(QFileInfo::exists(locked));
        QTRY_VERIFY_WITH_TIMEOUT(closeSpy.count() >= 2, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 3000);
        CloseHandle(h);

        const int id3b = svc.enqueueMove({locked}, destDir);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 5, 5000);
        QVERIFY(!QFileInfo::exists(locked));
        QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("locked.txt")))));
        QTRY_VERIFY_WITH_TIMEOUT(closeSpy.count() >= 3, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 3000);

        // Simulate Unlock completing the pending move (the file is already at
        // the task target): the retried item must finish successfully instead
        // of failing with "source missing".
        const QString lockedAgain =
            QDir::toNativeSeparators(QDir(srcDir).filePath(QStringLiteral("locked-again.txt")));
        QVERIFY(writeText(lockedAgain, "again"));
        HANDLE h2 = CreateFileW(lockedAgain.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(h2 != INVALID_HANDLE_VALUE);
        const int unlockBefore2 = unlockSpy.count();
        const int finishedBefore = finished.count();
        svc.enqueueMove({lockedAgain}, destDir);
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == unlockBefore2 + 1, 5000);
        const QString lockedAgainTarget = QDir::toNativeSeparators(
            QDir(destDir).filePath(QStringLiteral("locked-again.txt")));
        QCOMPARE(unlockSpy.at(unlockBefore2).at(2).toString(), lockedAgainTarget);
        CloseHandle(h2);
        QVERIFY(MoveFileExW(lockedAgain.toStdWString().c_str(),
                            lockedAgainTarget.toStdWString().c_str(), 0));
        svc.handleUnlockResult(lockedAgain, true);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == finishedBefore + 1, 5000);
        QCOMPARE(finished.at(finishedBefore).at(1).toBool(), true);
        QVERIFY(QFileInfo::exists(lockedAgainTarget));
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 3000);
        Q_UNUSED(id1);
        Q_UNUSED(id3b);
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::fileManagerF5Actions()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("sub")));
    QVERIFY(d.mkdir(QStringLiteral("sub/child")));
    const QString filePath = QDir::toNativeSeparators(d.filePath(QStringLiteral("a.txt")));
    QFile f(filePath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("a");
    f.close();
    const QString dirPath = FileManagerService::normalizeInputPath(dataDir.path());
    const QString subPath = FileManagerService::normalizeInputPath(d.filePath(QStringLiteral("sub")));
    const QString childPath =
        FileManagerService::normalizeInputPath(d.filePath(QStringLiteral("sub/child")));
    // Image files get a thumbnail source (iconFile = image path).
    const QString pngPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("pic.png")));
    {
        QImage img(4, 4, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(pngPath));
    }

    Settings settings;
    FileManagerService svc(nullptr, &settings);
    QVERIFY(svc.navigate(dirPath));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dirPath, 5000);
    auto *model = qobject_cast<FileListModel *>(svc.model());
    QVERIFY(model);

    // Status-bar selection size: file size immediate, folder size async.
    int aRow = -1;
    int subRow = -1;
    for (int r = 0; r < model->count(); ++r) {
        const QString n = QFileInfo(model->entryAt(r)->path).fileName();
        if (n == QStringLiteral("a.txt"))
            aRow = r;
        else if (n == QStringLiteral("sub"))
            subRow = r;
    }
    QVERIFY(aRow >= 0);
    QVERIFY(subRow >= 0);
    svc.selectRow(aRow, false, false);
    QCOMPARE(svc.selectedFullName(), filePath);
    QVERIFY(svc.statusText().contains(QStringLiteral("1 B")));
    // Ctrl+X toggles: first press cuts (dimmed), second press cancels cut.
    svc.cutSelection();
    QVERIFY(model->index(aRow, 0).data(FileListModel::CutRole).toBool());
    svc.cutSelection();
    QVERIFY(!model->index(aRow, 0).data(FileListModel::CutRole).toBool());
    svc.selectRow(subRow, false, false);
    QTRY_VERIFY_WITH_TIMEOUT(svc.statusText().contains(QStringLiteral("0 B")), 3000);
    svc.clearSelection();
    QVERIFY(!svc.statusText().contains(QStringLiteral("已选")));

    auto iconFileRoleOf = [model](const QString &fileName) {
        for (int r = 0; r < model->count(); ++r) {
            if (QFileInfo(model->entryAt(r)->path).fileName() == fileName)
                return model->index(r, 0).data(FileListModel::IconFileRole).toString();
        }
        return QString();
    };
    QCOMPARE(iconFileRoleOf(QStringLiteral("pic.png")),
             QUrl::fromLocalFile(pngPath).toString());
    QCOMPARE(iconFileRoleOf(QStringLiteral("a.txt")), QString());

    QVERIFY(svc.isValidNewName(QStringLiteral("renamed.txt")));
    QVERIFY(!svc.isValidNewName(QStringLiteral("bad/name")));
    QSignalSpy renameSpy(&svc, &FileManagerService::renameRequested);
    QVERIFY(!svc.requestRename(filePath, QStringLiteral("bad/name")));
    QCOMPARE(renameSpy.count(), 0);
    QVERIFY(svc.requestRename(filePath, QStringLiteral("renamed.txt")));
    QCOMPARE(renameSpy.count(), 1);
    QCOMPARE(renameSpy.at(0).at(0).toString(), filePath);
    QCOMPARE(renameSpy.at(0).at(1).toString(), QStringLiteral("renamed.txt"));
    QVERIFY(!svc.requestRename(filePath, QStringLiteral("a.txt")));

    QSignalSpy transferSpy(&svc, &FileManagerService::transferRequested);
    svc.dropPaths({filePath}, subPath, QStringLiteral("move"));
    QCOMPARE(transferSpy.count(), 1);
    {
        const QVariantList args = transferSpy.at(0);
        QCOMPARE(args.at(0).toString(), QStringLiteral("move"));
        QCOMPARE(args.at(1).toStringList(), QStringList{filePath});
        QCOMPARE(args.at(2).toString(), subPath);
    }
    svc.dropPaths({filePath}, dirPath, QStringLiteral("copy"));
    QCOMPARE(transferSpy.count(), 2);
    QCOMPARE(transferSpy.at(1).at(0).toString(), QStringLiteral("copy"));
    QCOMPARE(transferSpy.at(1).at(2).toString(), dirPath);
    svc.dropPaths({filePath}, QStringLiteral("shell:RecycleBinFolder"), QStringLiteral("move"));
    QCOMPARE(transferSpy.count(), 3);
    QCOMPARE(transferSpy.at(2).at(0).toString(), QStringLiteral("delete"));
    QCOMPARE(transferSpy.at(2).at(3).toBool(), false);
    // No-op / invalid drops: same-folder move, self/descendant copy or move.
    svc.dropPaths({filePath}, dirPath, QStringLiteral("move"));
    svc.dropPaths({subPath}, subPath, QStringLiteral("copy"));
    svc.dropPaths({subPath}, childPath, QStringLiteral("copy"));
    svc.dropPaths({subPath}, childPath, QStringLiteral("move"));
    QCOMPARE(transferSpy.count(), 3);

    // Alt-drop link action creates a .lnk shortcut in the target folder.
    svc.dropPaths({filePath}, subPath, QStringLiteral("link"));
    const QString lnkPath = QDir::toNativeSeparators(QDir(subPath).filePath(QStringLiteral("a.txt.lnk")));
    QVERIFY(GetFileAttributesW(lnkPath.toStdWString().c_str()) != INVALID_FILE_ATTRIBUTES);
    QCOMPARE(winutil::resolveShortcutTarget(lnkPath), filePath);
    QCOMPARE(transferSpy.count(), 3); // link drops don't enter the transfer queue

    QCOMPARE(svc.localPathFromUrl(svc.fileUrlForPath(filePath)), filePath);
    QVERIFY(svc.fileUrlForPath(filePath).startsWith(QStringLiteral("file:")));

    QSignalSpy folderSpy(&svc, &FileManagerService::newFolderRequested);
    svc.invokeContextMenu(QStringLiteral("newFolder"), QString());
    QCOMPARE(folderSpy.count(), 1);
    QCOMPARE(folderSpy.at(0).at(0).toString(), dirPath);

    bool hasRename = false;
    for (const QVariant &v : svc.contextMenuItems(filePath, false)) {
        if (v.toMap().value(QStringLiteral("id")).toString() == QStringLiteral("rename"))
            hasRename = true;
    }
    QVERIFY(hasRename);

    // Recycle view menu exposes restore / permanent delete.
    QVERIFY(svc.navigate(QStringLiteral("shell:RecycleBinFolder")));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.recycleView(), 5000);
    QStringList recIds;
    for (const QVariant &v : svc.contextMenuItems(QStringLiteral("x"), false))
        recIds.append(v.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(recIds.contains(QStringLiteral("restore")));
    QVERIFY(recIds.contains(QStringLiteral("deletePermanent")));
    if (model->count() > 0) {
        svc.selectRow(0, false, false);
        QSignalSpy restoreSpy(&svc, &FileManagerService::restoreRequested);
        svc.invokeContextMenu(QStringLiteral("restore"), QString());
        QCOMPARE(restoreSpy.count(), 1);
        QCOMPARE(restoreSpy.at(0).at(0).toStringList().size(), 1);
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::fileManagerAutoRefresh()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    QDir d(dataDir.path());
    const QString aPath = d.filePath(QStringLiteral("a.txt"));
    {
        QFile f(aPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("a");
    }
    const QString dirPath = FileManagerService::normalizeInputPath(dataDir.path());
    Settings settings;
    FileManagerService svc(nullptr, &settings);
    QVERIFY(svc.navigate(dirPath));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dirPath, 5000);
    auto *model = qobject_cast<FileListModel *>(svc.model());
    QVERIFY(model);
    QTRY_VERIFY_WITH_TIMEOUT(model->count() == 1, 3000);

    const QString bPath = d.filePath(QStringLiteral("b.txt"));
    {
        QFile f(bPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("b");
    }
    QTRY_VERIFY_WITH_TIMEOUT(model->count() == 2, 5000);
    QVERIFY(QFile::remove(aPath));
    QTRY_VERIFY_WITH_TIMEOUT(model->count() == 1, 5000);

    svc.setWatching(false);
    const QString cPath = d.filePath(QStringLiteral("c.txt"));
    {
        QFile f(cPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("c");
    }
    QTest::qWait(350);
    QCOMPARE(model->count(), 1);
    svc.setWatching(true);
    QTRY_VERIFY_WITH_TIMEOUT(model->count() == 2, 5000);
}

void TestCore::fileManagerPathPrefixHelpers()
{
    using FMS = FileManagerService;
    QVERIFY(FMS::pathIsUnder(QStringLiteral("C:\\A\\B"), QStringLiteral("C:\\A")));
    QVERIFY(FMS::pathIsUnder(QStringLiteral("c:\\a\\b"), QStringLiteral("C:\\A\\")));
    QVERIFY(FMS::pathIsUnder(QStringLiteral("C:\\A"), QStringLiteral("C:\\A")));
    QVERIFY(!FMS::pathIsUnder(QStringLiteral("C:\\AB"), QStringLiteral("C:\\A")));
    QVERIFY(!FMS::pathIsUnder(QStringLiteral("D:\\A"), QStringLiteral("C:\\A")));
    QCOMPARE(FMS::rewritePathPrefix(QStringLiteral("C:\\A\\B\\c.txt"),
                                    QStringLiteral("C:\\A"), QStringLiteral("D:\\X")),
             QStringLiteral("D:\\X\\B\\c.txt"));
    QCOMPARE(FMS::rewritePathPrefix(QStringLiteral("C:\\A"), QStringLiteral("C:\\A"),
                                    QStringLiteral("C:\\A2")),
             QStringLiteral("C:\\A2"));
    QCOMPARE(FMS::rewritePathPrefix(QStringLiteral("C:\\AB\\x"), QStringLiteral("C:\\A"),
                                    QStringLiteral("D:\\X")),
             QStringLiteral("C:\\AB\\x"));
    QCOMPARE(FMS::rewritePathPrefix(QStringLiteral("C:\\Win\\x"), QStringLiteral("C:\\"),
                                    QStringLiteral("D:\\")),
             QStringLiteral("D:\\Win\\x"));
}

void TestCore::fileManagerPathFollowingAndNoHandleLock()
{
    QTemporaryDir configDir;
    QTemporaryDir rootDir;
    QVERIFY(configDir.isValid());
    QVERIFY(rootDir.isValid());
    const QByteArray prevConfig = qgetenv("TENDER_CONFIG_DIR");
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());

    auto norm = [](const QString &p) {
        return QDir::toNativeSeparators(QDir::cleanPath(QDir::fromNativeSeparators(p)));
    };
    const QString root = FileManagerService::normalizeInputPath(rootDir.path());
    const QString parent = QDir(root).filePath(QStringLiteral("parent"));
    const QString child = QDir(parent).filePath(QStringLiteral("child"));
    QVERIFY(QDir().mkpath(child));
    {
        QFile f(QDir(child).filePath(QStringLiteral("x.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
    }

    Settings settings;
    FileManagerService svc(nullptr, &settings);
    QVERIFY(svc.navigate(child));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(child), 5000);

    // No persistent directory handle: the ancestor scan must not list our pid.
    const QVariantMap scan = UnlockService::scanSync(parent, 6000);
    QVERIFY(scan.value(QStringLiteral("ok")).toBool());
    for (const QVariant &v : scan.value(QStringLiteral("holders")).toList()) {
        const QVariantMap m = v.toMap();
        QVERIFY2(m.value(QStringLiteral("pid")).toInt() != int(QCoreApplication::applicationPid()),
                 qPrintable(QStringLiteral("self holder on %1")
                                .arg(m.value(QStringLiteral("heldPath")).toString())));
    }

    // External rename of an ancestor: follow it in place.
    QSignalSpy movedSpy(&svc, &FileManagerService::directoryMoved);
    QVERIFY(QDir(root).rename(QStringLiteral("parent"), QStringLiteral("parent2")));
    const QString parent2 = QDir(root).filePath(QStringLiteral("parent2"));
    const QString child2 = QDir(parent2).filePath(QStringLiteral("child"));
    QTRY_VERIFY_WITH_TIMEOUT(norm(svc.path()) == norm(child2), 6000);
    QTRY_VERIFY_WITH_TIMEOUT(movedSpy.count() >= 1, 2000);
    QVERIFY(svc.windowTitle().contains(QStringLiteral("child")));

    // Tender-internal move/rename (taskCompleted path): prefix rewrite of path + history.
    const QString a = QDir(root).filePath(QStringLiteral("a"));
    const QString b = QDir(a).filePath(QStringLiteral("b"));
    QVERIFY(QDir().mkpath(b));
    QVERIFY(svc.navigate(a));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(a), 5000);
    QVERIFY(svc.navigate(b));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(b), 5000);
    const QString a2 = QDir(root).filePath(QStringLiteral("a2"));
    QVERIFY(svc.applyMovedPath(a, a2));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(QDir(a2).filePath("b")), 5000);
    svc.back();
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(a2), 5000);

    // Deleting the open folder relocates to a valid fallback.
    QVERIFY(QDir(b).removeRecursively());
    QVERIFY(QDir(a2).removeRecursively());
    QTRY_VERIFY_WITH_TIMEOUT(norm(svc.path()) != norm(a2), 6000);
    QVERIFY(QFileInfo(svc.path()).isDir());

    // Same-name delete + recreate is a different directory (creation time), not a rename.
    const QString same = QDir(root).filePath(QStringLiteral("same"));
    QVERIFY(QDir().mkpath(same));
    QVERIFY(svc.navigate(same));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(same), 5000);
    QVERIFY(QDir(same).removeRecursively());
    QTest::qWait(60);
    QVERIFY(QDir().mkpath(same));
    QTRY_VERIFY_WITH_TIMEOUT(norm(svc.path()) != norm(same), 6000);
    QVERIFY(QFileInfo(svc.path()).isDir());

    svc.setWatching(false);
    if (prevConfig.isEmpty())
        qunsetenv("TENDER_CONFIG_DIR");
    else
        qputenv("TENDER_CONFIG_DIR", prevConfig);
}

void TestCore::fileManagerUpRevealsChildAndWinRarNaming()
{
    QTemporaryDir configDir;
    QTemporaryDir rootDir;
    QVERIFY(configDir.isValid());
    QVERIFY(rootDir.isValid());
    const QByteArray prevConfig = qgetenv("TENDER_CONFIG_DIR");
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());

    auto norm = [](const QString &p) {
        return QDir::toNativeSeparators(QDir::cleanPath(QDir::fromNativeSeparators(p)));
    };
    const QString root = FileManagerService::normalizeInputPath(rootDir.path());
    const QString parent = QDir(root).filePath(QStringLiteral("parentDir"));
    const QString child = QDir(parent).filePath(QStringLiteral("childDir"));
    QVERIFY(QDir().mkpath(child));
    for (int i = 0; i < 8; ++i) {
        QFile f(QDir(parent).filePath(QStringLiteral("file%1.txt").arg(i)));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
    }

    Settings settings;
    FileManagerService svc(nullptr, &settings);
    QVERIFY(svc.navigate(child));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(child), 5000);
    QSignalSpy revealSpy(&svc, &FileManagerService::revealRequested);
    svc.up();
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(parent), 5000);
    QCOMPARE(svc.selectedCount(), 1);
    QCOMPARE(norm(svc.firstSelectedPath()), norm(child));
    QTRY_VERIFY_WITH_TIMEOUT(revealSpy.count() >= 1, 1000);
    QVERIFY(revealSpy.last().at(0).toInt() >= 0);

    // Back/向上一级同样重新定位并选中刚离开的子目录（面包屑点击走 navigateSelect）。
    QVERIFY(svc.navigate(child));
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(child), 5000);
    revealSpy.clear();
    svc.back();
    QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && norm(svc.path()) == norm(parent), 5000);
    QCOMPARE(svc.selectedCount(), 1);
    QCOMPARE(norm(svc.firstSelectedPath()), norm(child));
    QTRY_VERIFY_WITH_TIMEOUT(revealSpy.count() >= 1, 1000);
    QVERIFY(revealSpy.last().at(0).toInt() >= 0);

    // 普通文件/文件夹右键也有「置顶到启动页 / 固定到任务栏」。
    auto hasPinMenu = [](const QVariantList &items) {
        bool pinStart = false;
        bool pinTaskbar = false;
        auto scan = [&](auto &&self, const QVariantList &list) -> void {
            for (const QVariant &v : list) {
                const QVariantMap item = v.toMap();
                const QString id = item.value(QStringLiteral("id")).toString();
                if (id == QStringLiteral("pinStart"))
                    pinStart = true;
                else if (id == QStringLiteral("pinTaskbar"))
                    pinTaskbar = true;
                const QVariantList sub = item.value(QStringLiteral("submenu")).toList();
                if (!sub.isEmpty())
                    self(self, sub);
            }
        };
        scan(scan, items);
        return pinStart && pinTaskbar;
    };
    const QString plainFile = QDir(parent).filePath(QStringLiteral("file0.txt"));
    QVERIFY(hasPinMenu(svc.contextMenuItems(norm(plainFile), false)));
    QVERIFY(hasPinMenu(svc.contextMenuItems(norm(child), false)));
    {
        DesktopIconService desk(&settings, nullptr, nullptr, QStringList{norm(parent)});
        desk.refresh();
        QString deskPlain;
        QString deskChild;
        for (const QVariant &v : desk.items()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("name")).toString() == QStringLiteral("file0.txt"))
                deskPlain = m.value(QStringLiteral("path")).toString();
            else if (m.value(QStringLiteral("name")).toString() == QStringLiteral("childDir"))
                deskChild = m.value(QStringLiteral("path")).toString();
        }
        QVERIFY(!deskPlain.isEmpty());
        QVERIFY(!deskChild.isEmpty());
        QVERIFY(hasPinMenu(desk.contextMenuItems(deskPlain, false)));
        QVERIFY(hasPinMenu(desk.contextMenuItems(deskChild, false)));
    }
    svc.setWatching(false);

    // WinRAR archive naming: single folder/file + unique suffix on collision.
    const QString rar = FileManagerService::defaultArchiveName({norm(child)}, QStringLiteral("rar"));
    QCOMPARE(QFileInfo(rar).fileName(), QStringLiteral("childDir.rar"));
    QFile existing(rar);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.write("x");
    existing.close();
    const QString rar2 = FileManagerService::defaultArchiveName({norm(child)}, QStringLiteral("rar"));
    QCOMPARE(QFileInfo(rar2).fileName(), QStringLiteral("childDir (2).rar"));
    const QString zip = FileManagerService::defaultArchiveName({norm(child)}, QStringLiteral("zip"));
    QCOMPARE(QFileInfo(zip).fileName(), QStringLiteral("childDir.zip"));
    QVERIFY(!FileManagerService::winRarExecutable().isEmpty());
    bool hasWinRarMenu = false;
    for (const QVariant &v : svc.contextMenuItems(norm(child), false)) {
        const QVariantMap item = v.toMap();
        if (item.value(QStringLiteral("id")).toString() == QStringLiteral("winrarCompress")
            && item.value(QStringLiteral("submenu")).toList().size() == 2) {
            hasWinRarMenu = true;
        }
    }
    QVERIFY(hasWinRarMenu);

    if (prevConfig.isEmpty())
        qunsetenv("TENDER_CONFIG_DIR");
    else
        qputenv("TENDER_CONFIG_DIR", prevConfig);
}

void TestCore::shellChangeWatcherNotificationParsing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString oldDir = QDir::toNativeSeparators(QDir(dir.path()).filePath(QStringLiteral("old")));
    const QString newDir = QDir::toNativeSeparators(QDir(dir.path()).filePath(QStringLiteral("new")));
    QVERIFY(QDir().mkpath(oldDir));
    QVERIFY(QDir().mkpath(newDir));
    PIDLIST_ABSOLUTE p1 = ILCreateFromPathW(oldDir.toStdWString().c_str());
    PIDLIST_ABSOLUTE p2 = ILCreateFromPathW(newDir.toStdWString().c_str());
    QVERIFY(p1);
    QVERIFY(p2);
    const void *pairs[2] = {p1, p2};
    QString oldPath;
    QString newPath;
    bool removed = false;
    ShellChangeWatcher::parseNotification(SHCNE_RENAMEFOLDER, pairs,
                                          &oldPath, &newPath, &removed);
    QCOMPARE(QDir::cleanPath(oldPath).toLower(), QDir::cleanPath(oldDir).toLower());
    QCOMPARE(QDir::cleanPath(newPath).toLower(), QDir::cleanPath(newDir).toLower());
    QVERIFY(!removed);
    oldPath.clear();
    newPath.clear();
    const void *single[2] = {p2, nullptr};
    ShellChangeWatcher::parseNotification(SHCNE_RMDIR, single, &oldPath, &newPath, &removed);
    QVERIFY(removed);
    QCOMPARE(QDir::cleanPath(oldPath).toLower(), QDir::cleanPath(newDir).toLower());
    CoTaskMemFree(p1);
    CoTaskMemFree(p2);

    // Runtime registration: a shell rename broadcast must reach the watcher.
    ShellChangeWatcher watcher;
    QSignalSpy renamedSpy(&watcher, &ShellChangeWatcher::pathRenamed);
    watcher.start();
    QVERIFY(watcher.isActive());
    const QString liveOld = QDir::toNativeSeparators(QDir(dir.path()).filePath(QStringLiteral("live-old")));
    const QString liveNew = QDir::toNativeSeparators(QDir(dir.path()).filePath(QStringLiteral("live-new")));
    QVERIFY(QDir().mkpath(liveOld));
    const std::wstring wOld = liveOld.toStdWString();
    const std::wstring wNew = liveNew.toStdWString();
    auto hasMatch = [&renamedSpy, liveOld, liveNew]() {
        for (const QList<QVariant> &args : renamedSpy) {
            if (args.size() >= 2
                && QDir::cleanPath(args.at(0).toString()).compare(QDir::cleanPath(liveOld),
                                                                 Qt::CaseInsensitive) == 0
                && QDir::cleanPath(args.at(1).toString()).compare(QDir::cleanPath(liveNew),
                                                                 Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
        return false;
    };
    for (int attempt = 0; attempt < 25 && !hasMatch(); ++attempt) {
        SHChangeNotify(SHCNE_RENAMEFOLDER, SHCNF_PATHW | SHCNF_FLUSH, wOld.c_str(), wNew.c_str());
        QTest::qWait(100);
    }
    QVERIFY2(hasMatch(), qPrintable(QStringLiteral("rename notification not received (spy=%1)")
                                        .arg(renamedSpy.count())));
    watcher.stop();
}

void TestCore::transferCopySameDirAndRestoreTask()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkdir(QStringLiteral("folder")));
    auto writeText = [](const QString &path, const QByteArray &data) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(data);
        return true;
    };
    const QString dir = QDir::toNativeSeparators(root.path());
    const QString aTxt = QDir::toNativeSeparators(r.filePath(QStringLiteral("a.txt")));
    const QString folder = QDir::toNativeSeparators(r.filePath(QStringLiteral("folder")));
    QVERIFY(writeText(aTxt, "aaa"));
    QVERIFY(writeText(QDir::toNativeSeparators(r.filePath(QStringLiteral("folder/x.txt"))), "x"));
    QCOMPARE(FileTransferService::duplicateName(dir, QStringLiteral("a.txt"), false),
             QStringLiteral("a - 副本.txt"));
    QCOMPARE(FileTransferService::duplicateName(dir, QStringLiteral("folder"), true),
             QStringLiteral("folder - 副本"));

    FileTransferService svc;
    QSignalSpy finished(&svc, &FileTransferService::taskFinished);
    auto waitFinished = [&](int expected) {
        return QTest::qWaitFor([&]() { return finished.count() >= expected; }, 5000);
    };
    const int id1 = svc.enqueueCopy({aTxt}, dir);
    QVERIFY(waitFinished(1));
    QCOMPARE(svc.tasks().at(0).toMap().value(QStringLiteral("state")).toString(),
             QStringLiteral("done"));
    QCOMPARE(svc.tasks().at(0).toMap().value(QStringLiteral("producedNames")).toStringList(),
             QStringList{QStringLiteral("a - 副本.txt")});
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(
        r.filePath(QStringLiteral("a - 副本.txt")))));

    svc.enqueueCopy({aTxt}, dir);
    QVERIFY(waitFinished(2));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(
        r.filePath(QStringLiteral("a - 副本 (2).txt")))));

    svc.enqueueCopy({folder}, dir);
    QVERIFY(waitFinished(3));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(
        r.filePath(QStringLiteral("folder - 副本/x.txt")))));

    svc.enqueueNewFolder(dir, QString());
    QVERIFY(waitFinished(4));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(r.filePath(QStringLiteral("新建文件夹")))));
    svc.enqueueNewFolder(dir, QString());
    QVERIFY(waitFinished(5));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(r.filePath(QStringLiteral("新建文件夹 (2)")))));

    svc.enqueueRename(aTxt, QStringLiteral("b.txt"));
    QVERIFY(waitFinished(6));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(r.filePath(QStringLiteral("b.txt")))));
    QVERIFY(!QFileInfo::exists(aTxt));

    // Restore rejects non-recycle paths; the failed task is discarded.
    svc.enqueueRestore({aTxt});
    QVERIFY(waitFinished(7));
    for (const QVariant &v : svc.tasks()) {
        const QVariantMap t = v.toMap();
        QVERIFY(t.value(QStringLiteral("kind")).toString() != QStringLiteral("restore"));
    }
    Q_UNUSED(id1);
}

void TestCore::recycleBinRestorePermanentDeleteAndDrop()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());

    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("target")));
    const QString targetDir = QDir::toNativeSeparators(d.filePath(QStringLiteral("target")));
    const QString name = QStringLiteral("tender-rb-test-%1.txt").arg(QCoreApplication::applicationPid());
    const QString orig = QDir::toNativeSeparators(d.filePath(name));

    // 1. Recycle the file, then restore it via FileManagerService drop signal
    //    and FileTransferService::enqueueRestore (menu "还原").
    QVERIFY(writeTestFile(orig, "rb-1"));
    QVERIFY(sendToRecycleBin(orig));
    QVERIFY(!QFileInfo::exists(orig));
    const QString rpath1 = findRecyclePathByName(name);
    QVERIFY(!rpath1.isEmpty());

    {
        Settings settings;
        FileManagerService mgr(nullptr, &settings);
        QVERIFY(mgr.navigate(QStringLiteral("shell:RecycleBinFolder")));
        QTRY_VERIFY_WITH_TIMEOUT(!mgr.loading() && mgr.recycleView(), 5000);
        QSignalSpy spy(&mgr, &FileManagerService::transferRequested);
        mgr.dropPaths({rpath1}, targetDir, QStringLiteral("move"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("restore"));
        QCOMPARE(spy.at(0).at(1).toStringList(), QStringList{rpath1});
        QCOMPARE(spy.at(0).at(2).toString(), targetDir);

        // Dropping a normal file back into the recycle-bin view still recycles
        // it; dropping a recycle item onto the recycle bin is a no-op.
        const QString backFile =
            QDir::toNativeSeparators(d.filePath(QStringLiteral("back-to-recycle.txt")));
        QVERIFY(writeTestFile(backFile, QByteArrayLiteral("back")));
        mgr.dropPaths({backFile}, QStringLiteral("shell:RecycleBinFolder"),
                      QStringLiteral("move"));
        QCOMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toString(), QStringLiteral("delete"));
        QCOMPARE(spy.at(1).at(1).toStringList(), QStringList{backFile});
        QCOMPARE(spy.at(1).at(3).toBool(), false);
        mgr.dropPaths({rpath1}, QStringLiteral("shell:RecycleBinFolder"),
                      QStringLiteral("move"));
        QCOMPARE(spy.count(), 2);
    }

    FileTransferService svc;
    QSignalSpy finished(&svc, &FileTransferService::taskFinished);
    auto waitFinished = [&](int expected) {
        return QTest::qWaitFor([&]() { return finished.count() >= expected; }, 8000);
    };

    svc.enqueueRestore({rpath1});
    QVERIFY(waitFinished(1));
    QVERIFY(QFileInfo::exists(orig));
    QFile restored(orig);
    QVERIFY(restored.open(QIODevice::ReadOnly));
    QCOMPARE(restored.readAll(), QByteArray("rb-1"));
    restored.close();
    QTRY_VERIFY_WITH_TIMEOUT(findRecyclePathByName(name).isEmpty(), 3000);

    // 2. Recycle again and restore to a different target folder (drag-out to
    //    the desktop layer). The desktop drop must route through restore, not
    //    move the internal $R item, so the original name is kept.
    QVERIFY(sendToRecycleBin(orig));
    const QString rpath2 = findRecyclePathByName(name);
    QVERIFY(!rpath2.isEmpty());
    {
        Settings settings;
        DesktopIconService desk(&settings, nullptr, nullptr, QStringList{targetDir});
        desk.refresh();
        QSignalSpy deskSpy(&desk, &DesktopIconService::transferRequested);
        desk.dropPaths({rpath2}, QString(), QStringLiteral("move"));
        QCOMPARE(deskSpy.count(), 1);
        QCOMPARE(deskSpy.at(0).at(0).toString(), QStringLiteral("restore"));
        QCOMPARE(deskSpy.at(0).at(1).toStringList(), QStringList{rpath2});
        QCOMPARE(deskSpy.at(0).at(2).toString(), targetDir);
        svc.enqueueFromFileManager(deskSpy.at(0).at(0).toString(),
                                   deskSpy.at(0).at(1).toStringList(),
                                   deskSpy.at(0).at(2).toString(), false, {}, false);
    }
    QVERIFY(waitFinished(2));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(QDir(targetDir).filePath(name))));
    QVERIFY(!QFileInfo::exists(orig));
    QTRY_VERIFY_WITH_TIMEOUT(findRecyclePathByName(name).isEmpty(), 3000);

    // 2b. A directory dragged out of the recycle bin also keeps its name.
    const QString dirName =
        QStringLiteral("tender-rb-dir-%1").arg(QCoreApplication::applicationPid());
    const QString origDirPath = QDir::toNativeSeparators(d.filePath(dirName));
    QVERIFY(QDir().mkpath(origDirPath));
    QVERIFY(writeTestFile(QDir::toNativeSeparators(
                              QDir(origDirPath).filePath(QStringLiteral("child.txt"))),
                          QByteArrayLiteral("rb-dir")));
    QVERIFY(sendToRecycleBin(origDirPath));
    QVERIFY(!QFileInfo::exists(origDirPath));
    const QString rdir = findRecyclePathByName(dirName);
    QVERIFY(!rdir.isEmpty());
    {
        Settings settings;
        DesktopIconService desk(&settings, nullptr, nullptr, QStringList{targetDir});
        desk.refresh();
        QSignalSpy deskSpy(&desk, &DesktopIconService::transferRequested);
        desk.dropPaths({rdir}, QString(), QStringLiteral("move"));
        QCOMPARE(deskSpy.count(), 1);
        QCOMPARE(deskSpy.at(0).at(0).toString(), QStringLiteral("restore"));
        svc.enqueueFromFileManager(deskSpy.at(0).at(0).toString(),
                                   deskSpy.at(0).at(1).toStringList(),
                                   deskSpy.at(0).at(2).toString(), false, {}, false);
    }
    QVERIFY(waitFinished(3));
    const QString restoredDir = QDir::toNativeSeparators(QDir(targetDir).filePath(dirName));
    QVERIFY(QFileInfo::exists(restoredDir));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(
        QDir(restoredDir).filePath(QStringLiteral("child.txt")))));
    QVERIFY(!QFileInfo::exists(origDirPath));
    QTRY_VERIFY_WITH_TIMEOUT(findRecyclePathByName(dirName).isEmpty(), 3000);

    // 3. Recycle again and permanently delete from the recycle bin.
    QVERIFY(writeTestFile(orig, "rb-3"));
    QVERIFY(sendToRecycleBin(orig));
    const QString rpath3 = findRecyclePathByName(name);
    QVERIFY(!rpath3.isEmpty());
    svc.enqueueDelete({rpath3}, true);
    QVERIFY(waitFinished(4));
    QVERIFY(!QFileInfo::exists(orig));
    QVERIFY(QFileInfo::exists(QDir::toNativeSeparators(QDir(targetDir).filePath(name))));
    QTRY_VERIFY_WITH_TIMEOUT(findRecyclePathByName(name).isEmpty(), 3000);
    QVERIFY(GetFileAttributesW(rpath3.toStdWString().c_str()) == INVALID_FILE_ATTRIBUTES);

    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::fileContextMenuClientParsingAndFallback()
{
    // 1. JSON Lines parsing: nested Shell tree flattened to one submenu
    //    level, properties verb filtered, separators trimmed, ids prefixed.
    const QByteArray output =
        "{\"type\":\"item\",\"separator\":true,\"id\":\"\",\"label\":\"\"}\n"
        "{\"type\":\"item\",\"id\":\"verb:open\",\"label\":\"Open\",\"enabled\":true,"
        "\"checked\":false,\"separator\":false,\"submenu\":[]}\n"
        "{\"type\":\"item\",\"separator\":true,\"id\":\"\",\"label\":\"\"}\n"
        "{\"type\":\"item\",\"id\":\"\",\"label\":\"Send to\",\"enabled\":true,\"checked\":false,"
        "\"separator\":false,\"submenu\":["
        "{\"id\":\"verb:sendto.desktop\",\"label\":\"Desktop\",\"enabled\":true,"
        "\"separator\":false,\"submenu\":[]},"
        "{\"id\":\"\",\"label\":\"More\",\"enabled\":true,\"checked\":false,\"separator\":false,"
        "\"submenu\":[{\"id\":\"verb:deep.leaf\",\"label\":\"Leaf\",\"enabled\":true,"
        "\"separator\":false,\"submenu\":[]}]}]}\n"
        "{\"type\":\"item\",\"id\":\"verb:properties\",\"label\":\"Properties\",\"enabled\":true,"
        "\"separator\":false,\"submenu\":[]}\n"
        "{\"type\":\"item\",\"id\":\"verb:delete\",\"label\":\"Delete\",\"enabled\":false,"
        "\"checked\":true,\"separator\":false,\"submenu\":[]}\n"
        "{\"type\":\"item\",\"separator\":true,\"id\":\"\",\"label\":\"\"}\n"
        "{\"type\":\"done\",\"ok\":true,\"needFallback\":true,\"error\":\"\"}\n";
    bool ok = false;
    bool needFallback = false;
    QString error;
    const QVariantList items = FileContextMenuClient::parseHostLines(output, &ok, &needFallback,
                                                                     &error);
    QVERIFY(ok);
    QVERIFY(needFallback);
    QVERIFY(error.isEmpty());
    QCOMPARE(items.size(), 4);
    QVERIFY(!items.at(0).toMap().value(QStringLiteral("separator")).toBool());
    QCOMPARE(items.at(0).toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("shell:verb:open"));
    QVERIFY(items.at(1).toMap().value(QStringLiteral("separator")).toBool());
    const QVariantMap sendTo = items.at(2).toMap();
    QCOMPARE(sendTo.value(QStringLiteral("label")).toString(), QStringLiteral("Send to"));
    const QVariantList sub = sendTo.value(QStringLiteral("submenu")).toList();
    QCOMPARE(sub.size(), 2);
    QCOMPARE(sub.at(0).toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("shell:verb:sendto.desktop"));
    QCOMPARE(sub.at(1).toMap().value(QStringLiteral("label")).toString(),
             QStringLiteral("More › Leaf"));
    QCOMPARE(sub.at(1).toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("shell:verb:deep.leaf"));
    const QVariantMap del = items.at(3).toMap();
    QCOMPARE(del.value(QStringLiteral("id")).toString(), QStringLiteral("shell:verb:delete"));
    QCOMPARE(del.value(QStringLiteral("enabled")).toBool(), false);
    QCOMPARE(del.value(QStringLiteral("checked")).toBool(), true);
    for (const QVariant &v : items)
        QVERIFY(!v.toMap().value(QStringLiteral("id")).toString().contains(
            QStringLiteral("properties")));

    // 2. Missing done line / garbage output is a failure that requests fallback.
    const QVariantList bad = FileContextMenuClient::parseHostLines("not json\n", &ok,
                                                                   &needFallback, &error);
    QVERIFY(!ok);
    QVERIFY(needFallback);
    QVERIFY(!error.isEmpty());
    QVERIFY(bad.isEmpty());

    // 3. Request shape for the helper subprocess.
    const QJsonObject req = FileContextMenuClient::buildRequest(
        QStringLiteral("invoke"), QStringLiteral("C:/tmp"),
        {QStringLiteral("C:/tmp/a.txt")}, false, QStringLiteral("verb:open"), 10, 20);
    QCOMPARE(req.value(QStringLiteral("mode")).toString(), QStringLiteral("invoke"));
    QCOMPARE(req.value(QStringLiteral("folder")).toString(), QStringLiteral("C:/tmp"));
    QCOMPARE(req.value(QStringLiteral("paths")).toArray().size(), 1);
    QCOMPARE(req.value(QStringLiteral("background")).toBool(), false);
    QCOMPARE(req.value(QStringLiteral("id")).toString(), QStringLiteral("verb:open"));
    QCOMPARE(req.value(QStringLiteral("x")).toInt(), 10);
    QCOMPARE(req.value(QStringLiteral("y")).toInt(), 20);

    // 4. Helper crash/non-zero exit never propagates: ok=false + fallback.
    FileContextMenuClient client;
    ok = true;
    needFallback = false;
    error.clear();
    const QVariantList fellBack = client.enumerateItems(
        QDir::tempPath(), {}, true, &ok, &needFallback, &error, 1500,
        QStringLiteral("C:\\Windows\\System32\\where.exe"));
    QVERIFY(!ok);
    QVERIFY(needFallback);
    QVERIFY(!error.isEmpty());
    QVERIFY(fellBack.isEmpty());
}

void TestCore::hotkeyWinArrowSnapForFileWindow()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);
    st.setWindowSnapEnabled(true);
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyLeft, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("winSnapLeft"));
    QVERIFY(r.inject.isEmpty());
    // Auto-repeat must not fire the snap action again.
    r = st.onKey(HotkeyState::KeyLeft, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    r = st.onKey(HotkeyState::KeyLeft, false, false);
    QVERIFY(r.swallow);
    r = st.onKey(HotkeyState::KeyRight, true, false);
    QCOMPARE(r.action, QStringLiteral("winSnapRight"));
    st.onKey(HotkeyState::KeyRight, false, false);
    r = st.onKey(HotkeyState::KeyUp, true, false);
    QCOMPARE(r.action, QStringLiteral("winSnapUp"));
    st.onKey(HotkeyState::KeyUp, false, false);
    r = st.onKey(HotkeyState::KeyDown, true, false);
    QCOMPARE(r.action, QStringLiteral("winSnapDown"));
    st.onKey(HotkeyState::KeyDown, false, false);
    QVERIFY(st.onKey(HotkeyState::KeyLWin, false, false).swallow);

    // While the file window is not active, Win+Arrow keeps native OS forwarding.
    st.setWindowSnapEnabled(false);
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = st.onKey(HotkeyState::KeyLeft, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QCOMPARE(r.inject[1].vk, HotkeyState::KeyLeft);
}

void TestCore::folderAssociationApplyReconcileRestore()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeFolderRegistry reg;
    const QString commandKey = FolderAssociation::commandSubKey();
    const QString openKey = FolderAssociation::openSubKey();
    // Merged HKLM view on Windows 11: Explorer + DelegateExecute.
    reg.hklm[commandKey][QString()] = {QStringLiteral("%SystemRoot%\\Explorer.exe"), true};
    reg.hklm[commandKey][QStringLiteral("DelegateExecute")] = {
        QStringLiteral("{11dbb47c-a525-400b-9e80-a54615a090c0}"), false};

    const QString exe = QStringLiteral("C:\\Program Files\\Tender\\Tender.exe");
    FolderAssociation assoc(&reg, exe,
                            QDir(dir.path()).filePath(QStringLiteral("folder-association.json")));
    QCOMPARE(FolderAssociation::expectedCommand(exe),
             QStringLiteral("\"C:\\Program Files\\Tender\\Tender.exe\" --open-folder \"%1\""));

    const FolderAssociationResult initial = assoc.probe(false);
    QVERIFY(!initial.ok);
    QCOMPARE(initial.status, QStringLiteral("disabled"));

    const FolderAssociationResult applied = assoc.apply();
    QVERIFY(applied.ok);
    QVERIFY(applied.changed);
    QCOMPARE(applied.status, QStringLiteral("ok"));
    QString value;
    bool expand = true;
    QVERIFY(reg.readString(commandKey, QString(), &value, &expand));
    QCOMPARE(value, FolderAssociation::expectedCommand(exe));
    QVERIFY(!expand);
    QVERIFY(reg.readString(commandKey, QStringLiteral("DelegateExecute"), &value, &expand));
    QVERIFY(value.isEmpty());
    QString merged;
    QVERIFY(reg.readMergedString(commandKey, QString(), &merged));
    QCOMPARE(merged, FolderAssociation::expectedCommand(exe));
    QVERIFY(reg.readMergedString(commandKey, QStringLiteral("DelegateExecute"), &merged));
    QVERIFY(merged.isEmpty());
    QVERIFY(QFileInfo::exists(assoc.backupFile()));

    const FolderAssociationResult healthy = assoc.reconcile(true);
    QVERIFY(healthy.ok);
    QCOMPARE(healthy.status, QStringLiteral("ok"));
    QVERIFY(!healthy.changed);

    // Tampered verb: read-only reconcile reports failure; repair rewrites it.
    reg.writeString(commandKey, QString(), QStringLiteral("tampered"));
    const FolderAssociationResult readonly = assoc.reconcile(false);
    QVERIFY(!readonly.ok);
    QCOMPARE(readonly.status, QStringLiteral("failed"));
    const FolderAssociationResult repaired = assoc.reconcile(true);
    QVERIFY(repaired.ok);
    QCOMPARE(repaired.status, QStringLiteral("repaired"));
    QVERIFY(repaired.changed);
    QVERIFY(reg.readString(commandKey, QString(), &value));
    QCOMPARE(value, FolderAssociation::expectedCommand(exe));

    // Removing the empty DelegateExecute shadow re-exposes HKLM's delegate.
    reg.deleteValue(commandKey, QStringLiteral("DelegateExecute"));
    QVERIFY(!assoc.probe(false).ok);
    QVERIFY(assoc.reconcile(true).ok);

    // Restore returns HKCU to the pre-apply snapshot (no keys at all).
    const FolderAssociationResult restored = assoc.restore();
    QVERIFY(restored.ok);
    QCOMPARE(restored.status, QStringLiteral("disabled"));
    QVERIFY(!reg.keyExists(openKey));
    QVERIFY(!QFileInfo::exists(assoc.backupFile()));
    QVERIFY(reg.readMergedString(commandKey, QString(), &merged));
    QCOMPARE(merged, QStringLiteral("%SystemRoot%\\Explorer.exe"));
    QVERIFY(reg.readMergedString(commandKey, QStringLiteral("DelegateExecute"), &merged));
    QCOMPARE(merged, QStringLiteral("{11dbb47c-a525-400b-9e80-a54615a090c0}"));

    // Exit restores the tree; the next start re-applies it and snapshots again.
    const FolderAssociationResult reapplied = assoc.apply();
    QVERIFY(reapplied.ok);
    QVERIFY(reg.readString(commandKey, QString(), &value));
    QCOMPARE(value, FolderAssociation::expectedCommand(exe));
    QVERIFY(QFileInfo::exists(assoc.backupFile()));
    QVERIFY(assoc.restore().ok);
    QVERIFY(!reg.keyExists(openKey));
    QVERIFY(!QFileInfo::exists(assoc.backupFile()));

    // A pre-existing HKCU customization is snapshotted and restored verbatim.
    reg.hkcu[openKey];
    reg.hkcu[commandKey][QString()] = {
        QStringLiteral("\"C:\\Custom\\Handler.exe\" \"%1\""), false};
    FolderAssociation assoc2(&reg, exe,
                             QDir(dir.path()).filePath(QStringLiteral("folder-association-2.json")));
    QVERIFY(assoc2.apply().ok);
    QCOMPARE(reg.hkcu.value(commandKey).value(QString()).data,
             FolderAssociation::expectedCommand(exe));
    QVERIFY(assoc2.restore().ok);
    QCOMPARE(reg.hkcu.value(commandKey).value(QString()).data,
             QStringLiteral("\"C:\\Custom\\Handler.exe\" \"%1\""));
    QVERIFY(!reg.hkcu.value(commandKey).contains(QStringLiteral("DelegateExecute")));

    // Write failure yields failed status + error.
    reg.failWrites = true;
    FolderAssociation assoc3(&reg, exe,
                             QDir(dir.path()).filePath(QStringLiteral("folder-association-3.json")));
    const FolderAssociationResult failed = assoc3.apply();
    QVERIFY(!failed.ok);
    QCOMPARE(failed.status, QStringLiteral("failed"));
    QVERIFY(!failed.error.isEmpty());
}

void TestCore::fileDialogWatcherHelpers()
{
    QCOMPARE(FileDialogWatcher::parseFilterSpec(QStringLiteral("文本文件 (*.txt)")),
             QStringLiteral("*.txt"));
    QCOMPARE(FileDialogWatcher::parseFilterSpec(QStringLiteral("图片 (*.png;*.jpg)")),
             QStringLiteral("*.png;*.jpg"));
    QCOMPARE(FileDialogWatcher::parseFilterSpec(QStringLiteral("所有文件 (*.*)")), QString());
    QCOMPARE(FileDialogWatcher::parseFilterSpec(QStringLiteral("All Files (*.*)")), QString());
    QCOMPARE(FileDialogWatcher::parseFilterSpec(QString()), QString());
    QCOMPARE(FileDialogWatcher::parseFilterSpec(QStringLiteral("无括号")), QString());
    QCOMPARE(FilePickerService::parseFilter(
                 FileDialogWatcher::parseFilterSpec(QStringLiteral("文本文件 (*.txt)"))),
             QStringList{QStringLiteral("txt")});

    FileDialogWatcher watcher;
    QVERIFY(!watcher.isActive());
    watcher.start();
    QVERIFY(watcher.isActive());
    watcher.stop();
    QVERIFY(!watcher.isActive());
}

void TestCore::fileShellWatcherHelpersAndSuppression()
{
    QVERIFY(FileShellWatcher::isExplorerWindowClass(QStringLiteral("CabinetWClass")));
    QVERIFY(FileShellWatcher::isExplorerWindowClass(QStringLiteral("ExploreWClass")));
    QVERIFY(FileShellWatcher::isExplorerWindowClass(QStringLiteral("cabinetwclass")));
    QVERIFY(!FileShellWatcher::isExplorerWindowClass(QStringLiteral("Notepad")));
    QCOMPARE(FileShellWatcher::recycleBinPath(), QStringLiteral("shell:RecycleBinFolder"));
    QCOMPARE(FileShellWatcher::normalizePathKey(QStringLiteral("C:\\Temp\\Dir\\")),
             QStringLiteral("c:/temp/dir"));
    QCOMPARE(FileShellWatcher::normalizePathKey(QStringLiteral("shell:RecycleBinFolder")),
             QStringLiteral("shell:recyclebinfolder"));

    FileShellWatcher watcher;
    watcher.suppressPath(QStringLiteral("C:\\Temp\\Escape"), 200);
    QVERIFY(watcher.isSuppressed(QStringLiteral("c:\\temp\\escape\\")));
    QVERIFY(!watcher.isSuppressed(QStringLiteral("C:\\Temp\\Other")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filePath = QDir(dir.path()).filePath(QStringLiteral("a.txt"));
    watcher.suppressPath(filePath, 200);
    QVERIFY(watcher.isSuppressed(dir.path()));
    watcher.suppressPath(QStringLiteral("C:\\Temp\\Short"), 10);
    QTest::qWait(30);
    QVERIFY(!watcher.isSuppressed(QStringLiteral("C:\\Temp\\Short")));

    // The drag cursor is rendered from the system arrow HICON: it must keep
    // visible (non-transparent) pixels, unlike the old all-blank pixmap.
    HCURSOR arrow = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    const QImage cursorImage = winutil::imageFromHIcon(arrow);
    QVERIFY(!cursorImage.isNull());
    int visiblePixels = 0;
    for (int y = 0; y < cursorImage.height(); ++y) {
        for (int x = 0; x < cursorImage.width(); ++x) {
            if (qAlpha(cursorImage.pixel(x, y)) > 0)
                ++visiblePixels;
        }
    }
    QVERIFY(visiblePixels > 20);
}

void TestCore::fileContextMenuDuplicateFilter()
{
    auto item = [](const QString &id, const QString &label, bool sep = false) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), id);
        m.insert(QStringLiteral("label"), label);
        m.insert(QStringLiteral("shortcut"), QString());
        m.insert(QStringLiteral("enabled"), true);
        m.insert(QStringLiteral("checked"), false);
        m.insert(QStringLiteral("separator"), sep);
        m.insert(QStringLiteral("submenu"), QVariantList());
        return m;
    };
    QVariantList fileItems;
    fileItems << item(QString(), QString(), true);
    fileItems << item(QStringLiteral("shell:verb:open"), QStringLiteral("打开"));
    fileItems << item(QStringLiteral("shell:verb:openas"), QStringLiteral("打开方式"));
    fileItems << item(QStringLiteral("shell:verb:openwithcode"), QStringLiteral("Open with Code"));
    fileItems << item(QStringLiteral("shell:verb:notepadpp"), QStringLiteral("使用 Notepad++ 打开"));
    fileItems << item(QStringLiteral("shell:verb:rename"), QStringLiteral("重命名"));
    fileItems << item(QStringLiteral("shell:verb:copyaspath"), QStringLiteral("复制文件地址"));
    fileItems << item(QStringLiteral("shell:verb:Unlock"), QStringLiteral("Unlock(&U)"));
    fileItems << item(QStringLiteral("shell:verb:sendto"), QStringLiteral("发送到"));
    fileItems << item(QString(), QString(), true);
    const QVariantList filtered = FileContextMenuClient::filterDuplicateShellItems(fileItems, false);
    QStringList labels;
    for (const QVariant &v : filtered)
        labels.append(v.toMap().value(QStringLiteral("label")).toString());
    QCOMPARE(labels, QStringList({QStringLiteral("Open with Code"),
                                  QStringLiteral("使用 Notepad++ 打开"),
                                  QStringLiteral("发送到")}));
    QVERIFY(!FileContextMenuClient::isDuplicateShellItem(
        item(QStringLiteral("shell:verb:openwithcode"), QStringLiteral("Open with Code")), false));
    QVERIFY(FileContextMenuClient::isDuplicateShellItem(
        item(QStringLiteral("shell:verb:open"), QStringLiteral("打开")), false));
    QVERIFY(FileContextMenuClient::isDuplicateShellItem(
        item(QStringLiteral("shell:verb:openas"), QStringLiteral("Open with…")), false));
    QVERIFY(FileContextMenuClient::isDuplicateShellItem(
        item(QStringLiteral("shell:verb:rename"), QStringLiteral("Rename")), false));
    QVERIFY(FileContextMenuClient::isDuplicateShellItem(
        item(QStringLiteral("shell:verb:Unlock"), QStringLiteral("Unlock(&U)")), false));

    QVariantList backdropItems;
    backdropItems << item(QStringLiteral("shell:verb:new"), QStringLiteral("新建"));
    backdropItems << item(QStringLiteral("shell:verb:refresh"), QStringLiteral("刷新"));
    backdropItems << item(QStringLiteral("shell:verb:openterminal"),
                          QStringLiteral("在终端中打开(Open in Terminal)"));
    backdropItems << item(QStringLiteral("shell:verb:sortby"), QStringLiteral("排序方式"));
    backdropItems << item(QStringLiteral("shell:verb:view"), QStringLiteral("查看"));
    const QVariantList bgFiltered = FileContextMenuClient::filterDuplicateShellItems(backdropItems, true);
    QStringList bgLabels;
    for (const QVariant &v : bgFiltered)
        bgLabels.append(v.toMap().value(QStringLiteral("label")).toString());
    QCOMPARE(bgLabels, QStringList({QStringLiteral("在终端中打开(Open in Terminal)"),
                                    QStringLiteral("排序方式"), QStringLiteral("查看")}));
    QVERIFY(!FileContextMenuClient::isDuplicateShellItem(
        item(QStringLiteral("shell:verb:open"), QStringLiteral("打开")), true));
}

void TestCore::fileManagerStatusSidebarAndVideo()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("subdir")));
    {
        QFile f(d.filePath(QStringLiteral("a.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(100, 'a'));
    }
    {
        QFile f(d.filePath(QStringLiteral("b.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(23, 'b'));
    }
    const QString dirPath = FileManagerService::normalizeInputPath(dataDir.path());
    {
        Settings s;
        IconStore icons;
        FileManagerService svc(&icons, &s);
        QVERIFY(svc.navigate(dirPath));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dirPath, 5000);
        auto *model = qobject_cast<FileListModel *>(svc.model());
        QVERIFY(model);
        QCOMPARE(svc.viewPathText(), QDir::toNativeSeparators(dirPath));
        // Status bar: total directory size when nothing is selected.
        QTRY_VERIFY_WITH_TIMEOUT(svc.statusText().contains(QStringLiteral("大小")), 3000);
        QVERIFY(svc.statusText().contains(QStringLiteral("123 B")));
        QVERIFY(svc.statusText().contains(QStringLiteral("3 项")));

        // §23.6 deselect a selected row without clearing the others.
        const int rowA = [&]() {
            for (int r = 0; r < model->count(); ++r)
                if (model->entryAt(r)->name == QStringLiteral("a.txt"))
                    return r;
            return -1;
        }();
        const int rowB = [&]() {
            for (int r = 0; r < model->count(); ++r)
                if (model->entryAt(r)->name == QStringLiteral("b.txt"))
                    return r;
            return -1;
        }();
        QVERIFY(rowA >= 0 && rowB >= 0);
        svc.selectRow(rowA, false, false);
        svc.selectRow(rowB, true, false);
        QCOMPARE(svc.selectedCount(), 2);
        // Bottom-right path stays the view directory even with a file selected.
        QCOMPARE(svc.viewPathText(), QDir::toNativeSeparators(dirPath));
        svc.deselectRow(rowA);
        QCOMPARE(svc.selectedCount(), 1);
        QCOMPARE(svc.viewPathText(), QDir::toNativeSeparators(dirPath));
        QVERIFY(!svc.isPathSelected(model->entryAt(rowA)->path));
        QVERIFY(svc.isPathSelected(model->entryAt(rowB)->path));
        svc.clearSelection();

        // Operation errors are transient: they clear automatically.
        QVERIFY(!svc.navigate(QDir::toNativeSeparators(QDir(dirPath).filePath(QStringLiteral("missing-dir")))));
        QVERIFY(!svc.error().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(svc.error().isEmpty(), 6000);

        // Async video thumbnails update the row in place (no directory rescan).
        const QString modelPathA = model->entryAt(rowA)->path;
        QSignalSpy dataSpy(model, &QAbstractItemModel::dataChanged);
        QVERIFY(model->setIconKeyForPath(modelPathA, QStringLiteral("vthumb:testkey")));
        QCOMPARE(model->index(rowA, 0).data(FileListModel::IconKeyRole).toString(),
                 QStringLiteral("vthumb:testkey"));
        QVERIFY(!dataSpy.isEmpty());
        QVERIFY(!model->setIconKeyForPath(QStringLiteral("C:\\no\\such\\file"), QStringLiteral("k")));

        // §23.5 sidebar: removeFrequent drops only that entry from the config.
        QTemporaryDir freqDir;
        QVERIFY(freqDir.isValid());
        const QString freqPath = FileManagerService::normalizeInputPath(freqDir.path());
        s.setFileManagerFrequent({QStringLiteral("5\t") + dirPath,
                                  QStringLiteral("2\t") + freqPath});
        // rebuildFrequent runs on buildLocations / recordVisit; reload via constructor.
    }
    {
        QTemporaryDir freqDir;
        QVERIFY(freqDir.isValid());
        const QString freqPath = FileManagerService::normalizeInputPath(freqDir.path());
        Settings s2;
        s2.setFileManagerFrequent({QStringLiteral("5\t") + dirPath,
                                   QStringLiteral("2\t") + freqPath});
        FileManagerService svc2(nullptr, &s2);
        QCOMPARE(svc2.frequent().size(), 2);
        svc2.removeFrequent(dirPath);
        QCOMPARE(svc2.frequent().size(), 1);
        QCOMPARE(svc2.frequent().at(0).toMap().value(QStringLiteral("path")).toString(), freqPath);
        QVERIFY(!s2.fileManagerFrequent().join(QLatin1Char('\n')).contains(dirPath));
    }

    // §23.4 video helpers (pure) + graceful failure on a missing video.
    QVERIFY(FileManagerService::isVideoExtension(QStringLiteral("mp4")));
    QVERIFY(FileManagerService::isVideoExtension(QStringLiteral(".MKV")));
    QVERIFY(!FileManagerService::isVideoExtension(QStringLiteral("txt")));
    const QString keyA = FileManagerService::videoThumbnailKey(QStringLiteral("C:\\v\\a.mp4"), 10, 20);
    QCOMPARE(keyA, FileManagerService::videoThumbnailKey(QStringLiteral("c:/V/A.mp4"), 10, 20));
    QVERIFY(keyA.startsWith(QStringLiteral("vthumb2:")));
    QVERIFY(keyA != FileManagerService::videoThumbnailKey(QStringLiteral("C:\\v\\a.mp4"), 11, 20));
    QVERIFY(FileManagerService::shellThumbnail(QStringLiteral("C:\\does\\not\\exist.mp4"), 64).isNull());
    // A real image gets a Shell thumbnail via IShellItemImageFactory.
    const QString pngPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("pic.png")));
    {
        QImage img(32, 32, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(pngPath));
    }
    const QImage pngThumb = FileManagerService::shellThumbnail(pngPath, 64);
    QVERIFY(!pngThumb.isNull());

    // Bounded size scan: exact on a small tree, truncated when the entry
    // budget is hit, and drive roots never recurse the whole disk.
    QVERIFY(FileManagerService::isDriveRootPath(QStringLiteral("C:\\")));
    QVERIFY(FileManagerService::isDriveRootPath(QStringLiteral("C:/")));
    QVERIFY(FileManagerService::isDriveRootPath(QStringLiteral("d:")));
    QVERIFY(!FileManagerService::isDriveRootPath(QStringLiteral("C:\\Windows")));
    QVERIFY(!FileManagerService::isDriveRootPath(dirPath));
    QTemporaryDir sizeDir;
    QVERIFY(sizeDir.isValid());
    QVERIFY(QDir(sizeDir.path()).mkdir(QStringLiteral("sub")));
    {
        QFile f1(QDir(sizeDir.path()).filePath(QStringLiteral("x.bin")));
        QVERIFY(f1.open(QIODevice::WriteOnly));
        f1.write(QByteArray(100, 'x'));
    }
    {
        QFile f2(QDir(sizeDir.path()).filePath(QStringLiteral("sub/y.bin")));
        QVERIFY(f2.open(QIODevice::WriteOnly));
        f2.write(QByteArray(23, 'y'));
    }
    bool sizeTruncated = true;
    const qint64 exactSize = FileManagerService::boundedDirectorySize(
        FileManagerService::normalizeInputPath(sizeDir.path()), 5000, 1000, &sizeTruncated);
    QCOMPARE(exactSize, qint64(123));
    QVERIFY(!sizeTruncated);
    sizeTruncated = false;
    QVERIFY(FileManagerService::boundedDirectorySize(
                FileManagerService::normalizeInputPath(sizeDir.path()), 5000, 1,
                &sizeTruncated)
            <= 123);
    QVERIFY(sizeTruncated);
    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::fileManagerPreviewSidebar()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("sub")));
    const QString pngPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("pic.png")));
    {
        QImage img(40, 20, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(pngPath));
    }
    const QString txtPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("note.txt")));
    {
        QFile f(txtPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello preview\nsecond line");
    }
    const QString binPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("data.bin")));
    {
        QFile f(binPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(10, '\0'));
    }
    const QString subPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("sub")));

    const QVariantMap image = FileManagerService::buildFilePreview(pngPath);
    QVERIFY(image.value(QStringLiteral("ok")).toBool());
    QCOMPARE(image.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
    QCOMPARE(image.value(QStringLiteral("width")).toInt(), 40);
    QCOMPARE(image.value(QStringLiteral("height")).toInt(), 20);
    QCOMPARE(image.value(QStringLiteral("frames")).toInt(), 1);
    QCOMPARE(image.value(QStringLiteral("format")).toString(), QStringLiteral("PNG"));
    QVERIFY(image.value(QStringLiteral("url")).toString().startsWith(QStringLiteral("file:")));

    const QVariantMap textPreview = FileManagerService::buildFilePreview(txtPath);
    QVERIFY(textPreview.value(QStringLiteral("ok")).toBool());
    QCOMPARE(textPreview.value(QStringLiteral("kind")).toString(), QStringLiteral("text"));
    QVERIFY(textPreview.value(QStringLiteral("text")).toString()
                .contains(QStringLiteral("hello preview")));

    const QVariantMap dirPreview = FileManagerService::buildFilePreview(subPath);
    QVERIFY(dirPreview.value(QStringLiteral("ok")).toBool());
    QCOMPARE(dirPreview.value(QStringLiteral("kind")).toString(), QStringLiteral("dir"));
    QCOMPARE(dirPreview.value(QStringLiteral("iconKind")).toString(), QStringLiteral("folder"));

    const QVariantMap missing = FileManagerService::buildFilePreview(
        QDir::toNativeSeparators(d.filePath(QStringLiteral("missing.png"))));
    QVERIFY(!missing.value(QStringLiteral("ok")).toBool());
    QVERIFY(!missing.value(QStringLiteral("error")).toString().isEmpty());

    const QVariantMap other = FileManagerService::buildFilePreview(binPath);
    QVERIFY(other.value(QStringLiteral("ok")).toBool());
    QCOMPARE(other.value(QStringLiteral("kind")).toString(), QStringLiteral("other"));

    const QString dirPath = FileManagerService::normalizeInputPath(dataDir.path());
    {
        Settings s;
        QVERIFY(!s.fileManagerPreviewVisible());
        IconStore icons;
        FileManagerService svc(&icons, &s);
        QVERIFY(!svc.previewVisible());
        QVERIFY(svc.navigate(dirPath));
        QTRY_VERIFY_WITH_TIMEOUT(!svc.loading() && svc.path() == dirPath, 5000);
        auto *model = qobject_cast<FileListModel *>(svc.model());
        QVERIFY(model);
        auto rowOf = [model](const QString &name) {
            for (int r = 0; r < model->count(); ++r) {
                if (model->entryAt(r)->name == name)
                    return r;
            }
            return -1;
        };
        const int rowPng = rowOf(QStringLiteral("pic.png"));
        const int rowTxt = rowOf(QStringLiteral("note.txt"));
        const int rowSub = rowOf(QStringLiteral("sub"));
        QVERIFY(rowPng >= 0 && rowTxt >= 0 && rowSub >= 0);

        // Collapsed by default: selecting does not build a preview.
        svc.selectRow(rowPng, false, false);
        QVERIFY(svc.preview().isEmpty());
        svc.setPreviewVisible(true);
        QVERIFY(svc.previewVisible());
        QVERIFY(s.fileManagerPreviewVisible());
        QCOMPARE(svc.preview().value(QStringLiteral("kind")).toString(),
                 QStringLiteral("image"));
        QCOMPARE(svc.preview().value(QStringLiteral("width")).toInt(), 40);

        svc.selectRow(rowTxt, false, false);
        QCOMPARE(svc.preview().value(QStringLiteral("kind")).toString(),
                 QStringLiteral("text"));
        QVERIFY(svc.preview().value(QStringLiteral("text")).toString()
                    .contains(QStringLiteral("hello preview")));

        svc.selectRow(rowPng, true, false);
        QCOMPARE(svc.selectedCount(), 2);
        QVERIFY(svc.preview().value(QStringLiteral("multi")).toBool());
        QCOMPARE(svc.preview().value(QStringLiteral("count")).toInt(), 2);

        svc.clearSelection();
        QVERIFY(svc.preview().isEmpty());

        svc.selectRow(rowSub, false, false);
        QCOMPARE(svc.preview().value(QStringLiteral("kind")).toString(),
                 QStringLiteral("dir"));
        QCOMPARE(svc.preview().value(QStringLiteral("typeName")).toString(),
                 QStringLiteral("文件夹"));

        svc.setPreviewVisible(false);
        QVERIFY(svc.preview().isEmpty());
        QVERIFY(!s.fileManagerPreviewVisible());

        // Re-expanding recomputes for the current selection.
        svc.setPreviewVisible(true);
        QCOMPARE(svc.preview().value(QStringLiteral("kind")).toString(),
                 QStringLiteral("dir"));
        QVERIFY(s.fileManagerPreviewVisible());
    }
    {
        Settings s2;
        QVERIFY(s2.fileManagerPreviewVisible());
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::fileManagerUndoStackAndPlan()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());
    Settings s;
    FileManagerService svc(nullptr, &s);
    QVERIFY(!svc.canUndo());
    QVERIFY(!svc.undoLastAction());
    QSignalSpy spy(&svc, &FileManagerService::undoActionRequested);

    const QString oldPath = QDir::toNativeSeparators(QDir(dataDir.path()).filePath(QStringLiteral("old.txt")));
    const QString newPath = QDir::toNativeSeparators(QDir(dataDir.path()).filePath(QStringLiteral("new.txt")));
    svc.recordUndoFromTask(QStringLiteral("rename"), {oldPath}, QString(), QStringLiteral("new.txt"),
                           false, {QStringLiteral("new.txt")}, {newPath});
    QVERIFY(svc.canUndo());
    QVERIFY(svc.undoLastAction());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("rename"));
    QCOMPARE(spy.at(0).at(1).toStringList(), QStringList{newPath});
    QCOMPARE(spy.at(0).at(3).toString(), QStringLiteral("old.txt"));
    QVERIFY(!svc.canUndo());

    // copy -> undo deletes the produced copies (to the recycle bin)
    spy.clear();
    const QString src = QDir::toNativeSeparators(QDir(dataDir.path()).filePath(QStringLiteral("a.txt")));
    const QString destDir = QDir::toNativeSeparators(QDir(dataDir.path()).absolutePath());
    const QString copied = QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("a (2).txt")));
    svc.recordUndoFromTask(QStringLiteral("copy"), {src}, destDir, QString(), false,
                           {QStringLiteral("a (2).txt")}, {copied});
    QVERIFY(svc.undoLastAction());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("delete"));
    QCOMPARE(spy.at(0).at(1).toStringList(), QStringList{copied});
    QCOMPARE(spy.at(0).at(4).toBool(), false);

    // move of two files from the same dir -> one move back op
    spy.clear();
    const QString p1 = QDir::toNativeSeparators(QDir(dataDir.path()).filePath(QStringLiteral("p1.txt")));
    const QString p2 = QDir::toNativeSeparators(QDir(dataDir.path()).filePath(QStringLiteral("p2.txt")));
    const QString d1 = QDir::toNativeSeparators(QDir(dataDir.path()).filePath(QStringLiteral("moved/p1.txt")));
    const QString d2 = QDir::toNativeSeparators(QDir(dataDir.path()).filePath(QStringLiteral("moved/p2.txt")));
    QVariantMap moveEntry;
    moveEntry.insert(QStringLiteral("kind"), QStringLiteral("move"));
    moveEntry.insert(QStringLiteral("sources"), QStringList{p1, p2});
    moveEntry.insert(QStringLiteral("producedPaths"), QStringList{d1, d2});
    const QVariantList moveOps = FileManagerService::buildUndoPlan(moveEntry);
    QCOMPARE(moveOps.size(), 1);
    QCOMPARE(moveOps.at(0).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("move"));
    QCOMPARE(moveOps.at(0).toMap().value(QStringLiteral("sources")).toStringList(),
             QStringList({d1, d2}));
    QCOMPARE(moveOps.at(0).toMap().value(QStringLiteral("destDir")).toString(),
             QDir::toNativeSeparators(QDir(dataDir.path()).absolutePath()));
    svc.recordUndoFromTask(QStringLiteral("move"), {p1, p2}, QStringLiteral("C:\\dest"), QString(),
                           false, {QStringLiteral("p1.txt"), QStringLiteral("p2.txt")}, {d1, d2});
    QVERIFY(svc.undoLastAction());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("move"));
    QCOMPARE(spy.at(0).at(2).toString(),
             QDir::toNativeSeparators(QDir(dataDir.path()).absolutePath()));

    // newFolder -> undo deletes the created folder
    spy.clear();
    const QString newFolder = QDir::toNativeSeparators(QDir(dataDir.path()).filePath(QStringLiteral("新建文件夹")));
    svc.recordUndoFromTask(QStringLiteral("newFolder"), {destDir}, QString(), QString(), false,
                           {QStringLiteral("新建文件夹")}, {newFolder});
    QVERIFY(svc.undoLastAction());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("delete"));
    QCOMPARE(spy.at(0).at(1).toStringList(), QStringList{newFolder});

    // permanent deletes are not undoable.
    svc.recordUndoFromTask(QStringLiteral("delete"), {p1}, QString(), QString(), true, {}, {});
    QVERIFY(!svc.canUndo());
    QVERIFY(FileManagerService::buildUndoPlan(moveEntry).size() == 1);
    QVariantMap bad;
    bad.insert(QStringLiteral("kind"), QStringLiteral("delete"));
    QVERIFY(FileManagerService::buildUndoPlan(bad).isEmpty());

    // Stack cap = 30.
    for (int i = 0; i < 35; ++i)
        svc.recordUndoFromTask(QStringLiteral("copy"), {src}, destDir, QString(), false,
                               {QStringLiteral("c.txt")},
                               {QDir::toNativeSeparators(QDir(destDir).filePath(QStringLiteral("c.txt")))});
    spy.clear();
    int undone = 0;
    while (svc.undoLastAction())
        ++undone;
    QCOMPARE(undone, 30);
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::fileTransferUndoCompletion()
{
    QTemporaryDir dataDir;
    QVERIFY(dataDir.isValid());
    QDir d(dataDir.path());
    const QString filePath = QDir::toNativeSeparators(d.filePath(QStringLiteral("a.txt")));
    {
        QFile f(filePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello");
    }
    FileTransferService svc;
    QSignalSpy completed(&svc, &FileTransferService::taskCompleted);
    svc.enqueueRename(filePath, QStringLiteral("b.txt"));
    QTRY_VERIFY_WITH_TIMEOUT(completed.count() == 1, 5000);
    {
        const QVariantList args = completed.at(0);
        QVERIFY(args.at(1).toBool());
        QCOMPARE(args.at(2).toString(), QStringLiteral("rename"));
        QCOMPARE(args.at(3).toStringList(), QStringList{filePath});
        QCOMPARE(args.at(5).toString(), QStringLiteral("b.txt"));
        QCOMPARE(args.at(8).toStringList(),
                 QStringList{QDir::toNativeSeparators(d.filePath(QStringLiteral("b.txt")))});
        QCOMPARE(args.at(9).toBool(), false);
    }
    const QString bPath = QDir::toNativeSeparators(d.filePath(QStringLiteral("b.txt")));
    QVERIFY(QFileInfo::exists(bPath));
    svc.enqueueUndo(QStringLiteral("rename"), {bPath}, QString(), QStringLiteral("a.txt"), false);
    QTRY_VERIFY_WITH_TIMEOUT(completed.count() == 2, 5000);
    {
        const QVariantList args = completed.at(1);
        QVERIFY(args.at(1).toBool());
        QVERIFY(args.at(9).toBool());
        QCOMPARE(args.at(8).toStringList(),
                 QStringList{QDir::toNativeSeparators(d.filePath(QStringLiteral("a.txt")))});
    }
    QVERIFY(QFileInfo::exists(filePath));
    QVERIFY(!QFileInfo::exists(bPath));
}

void TestCore::transferCancelFeedbackAndRollback()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());

    QDir d(dataDir.path());
    QVERIFY(d.mkdir(QStringLiteral("dest")));
    const QString destDir = QDir::toNativeSeparators(d.filePath(QStringLiteral("dest")));
    const QString tag = QString::number(QCoreApplication::applicationPid());

    QCOMPARE(FileTransferService::actionLabel(QStringLiteral("restore")), QStringLiteral("还原"));
    QCOMPARE(FileTransferService::actionLabel(QStringLiteral("delete")), QStringLiteral("删除"));

    FileTransferService svc;
    QSignalSpy finished(&svc, &FileTransferService::taskFinished);
    QSignalSpy unlockSpy(&svc, &FileTransferService::unlockRequested);
    auto waitFinished = [&](int expected) {
        return QTest::qWaitFor([&]() { return finished.count() >= expected; }, 8000);
    };

    // 1. Cancel while waiting on Unlock: immediate in-task feedback, task
    //    cancelled, source untouched.
    const QString locked = QDir::toNativeSeparators(
        d.filePath(QStringLiteral("tender-cancel-lock-%1.txt").arg(tag)));
    QVERIFY(writeTestFile(locked, "locked"));
    HANDLE h = CreateFileW(locked.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(h != INVALID_HANDLE_VALUE);
    const int moveId = svc.enqueueMove({locked}, destDir);
    QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() >= 1, 5000);
    QCOMPARE(svc.tasks().at(0).toMap().value(QStringLiteral("state")).toString(),
             QStringLiteral("waitingUnlock"));
    svc.cancelTask(moveId);
    {
        const QVariantMap during = svc.tasks().at(0).toMap();
        QVERIFY(during.value(QStringLiteral("cancelRequested")).toBool());
        QCOMPARE(during.value(QStringLiteral("stateText")).toString(),
                 QStringLiteral("正在取消…"));
    }
    QVERIFY(waitFinished(1));
    QCOMPARE(finished.at(0).at(1).toBool(), false);
    QVERIFY(QFileInfo::exists(locked));
    QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 3000);
    CloseHandle(h);

    // 2. Delete-to-recycle waiting on Unlock also cancels cleanly.
    const QString delPath = QDir::toNativeSeparators(
        d.filePath(QStringLiteral("tender-cancel-del-%1.txt").arg(tag)));
    QVERIFY(writeTestFile(delPath, "locked-delete"));
    HANDLE h2 = CreateFileW(delPath.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(h2 != INVALID_HANDLE_VALUE);
    const int delId = svc.enqueueDelete({delPath}, false);
    QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() >= 2, 5000);
    svc.cancelTask(delId);
    QVERIFY(waitFinished(2));
    QCOMPARE(finished.at(1).at(1).toBool(), false);
    QVERIFY(QFileInfo::exists(delPath));
    QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 3000);
    CloseHandle(h2);
    QFile::remove(delPath);

    // 3. Restore task cancelled right away leaves the recycled items in the bin
    //    (even if the shell already restored the in-flight item, it is rolled
    //    back into the recycle bin).
    const QString rnA = QStringLiteral("tender-cancel-rb-a-%1.txt").arg(tag);
    const QString rnB = QStringLiteral("tender-cancel-rb-b-%1.txt").arg(tag);
    const QString origA = QDir::toNativeSeparators(d.filePath(rnA));
    const QString origB = QDir::toNativeSeparators(d.filePath(rnB));
    QVERIFY(writeTestFile(origA, "rb-a"));
    QVERIFY(writeTestFile(origB, "rb-b"));
    QVERIFY(sendToRecycleBin(origA));
    QVERIFY(sendToRecycleBin(origB));
    const QString rA = findRecyclePathByName(rnA);
    const QString rB = findRecyclePathByName(rnB);
    QVERIFY(!rA.isEmpty());
    QVERIFY(!rB.isEmpty());
    const int restoreId = svc.enqueueRestore({rA, rB});
    svc.cancelTask(restoreId);
    QVERIFY(waitFinished(3));
    QCOMPARE(finished.at(2).at(1).toBool(), false);
    QVERIFY(!QFileInfo::exists(origA));
    QVERIFY(!QFileInfo::exists(origB));
    QVERIFY(!findRecyclePathByName(rnA).isEmpty());
    QVERIFY(!findRecyclePathByName(rnB).isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 3000);

    // Clean up the recycle-bin test items.
    svc.enqueueRestore({findRecyclePathByName(rnA), findRecyclePathByName(rnB)});
    QVERIFY(waitFinished(4));
    QVERIFY(QFileInfo::exists(origA));
    QVERIFY(QFileInfo::exists(origB));
    QFile::remove(origA);
    QFile::remove(origB);
    QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 3000);

    qunsetenv("TENDER_CONFIG_DIR");
    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::fileManagerUndoRecycleDelete()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());

    QDir d(dataDir.path());
    const QString name = QStringLiteral("tender-undo-rb-%1.txt").arg(QCoreApplication::applicationPid());
    const QString orig = QDir::toNativeSeparators(d.filePath(name));
    QVERIFY(writeTestFile(orig, "undo-rb"));
    QVERIFY(sendToRecycleBin(orig));
    QVERIFY(!QFileInfo::exists(orig));
    const QString rpath = findRecyclePathByName(name);
    QVERIFY(!rpath.isEmpty());

    {
        Settings settings;
        FileManagerService svc(nullptr, &settings);
        QSignalSpy spy(&svc, &FileManagerService::undoActionRequested);
        svc.recordUndoFromTask(QStringLiteral("delete"), {orig}, QString(), QString(), false,
                               {name}, {});
        QVERIFY(svc.undoLastAction());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("restore"));
        QCOMPARE(spy.at(0).at(1).toStringList(), QStringList{rpath});

        // Restore copy via the transfer queue so the recycle bin is left clean.
        FileTransferService transfer;
        QSignalSpy finished(&transfer, &FileTransferService::taskFinished);
        transfer.enqueueRestore({rpath});
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1, 8000);
        QVERIFY(QFileInfo::exists(orig));
        QFile::remove(orig);
    }
    qunsetenv("TENDER_CONFIG_DIR");
    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::desktopIconLayoutAndPersistence()
{
    QTemporaryDir configDir;
    QVERIFY(configDir.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());

    // Settings defaults.
    {
        Settings s;
        QVERIFY(s.desktopIconsEnabled());
        QVERIFY(!s.desktopIconsAutoArrange());
        QVERIFY(s.desktopIconsPagingEnabled());
        QVERIFY(s.desktopIconsShowRecycleBin());
        QCOMPARE(s.desktopIconsStatus(), QStringLiteral("disabled"));
        s.setDesktopIconsShowRecycleBin(false);
        QVERIFY(!s.desktopIconsShowRecycleBin());
        s.setDesktopIconsPagingEnabled(true);
        QVERIFY(s.desktopIconsPagingEnabled());
        s.setDesktopIconsStatus(QStringLiteral("ok"));
        QCOMPARE(s.desktopIconsStatus(), QStringLiteral("ok"));
    }

    // Column math.
    QCOMPARE(DesktopIconService::computeColumns(1493), 15);
    QCOMPARE(DesktopIconService::computeColumns(100), 1);

    // Round 12 extension tables (dyn wallpaper menu / desktop thumbnails).
    QVERIFY(FileManagerService::supportsDynWallpaper(QStringLiteral("gif")));
    QVERIFY(FileManagerService::supportsDynWallpaper(QStringLiteral(".PNG")));
    QVERIFY(!FileManagerService::supportsDynWallpaper(QStringLiteral("txt")));
    QVERIFY(FileManagerService::isImageExtension(QStringLiteral("webp")));
    QVERIFY(FileManagerService::isVideoExtension(QStringLiteral("mp4")));

    // autoArrange compacts row-major.
    const QStringList keys = {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"),
                              QStringLiteral("D"), QStringLiteral("E")};
    const QVariantList compact = DesktopIconService::computeLayout(keys, {}, 3, true);
    QCOMPARE(compact.size(), 5);
    auto posOf = [&](const QVariantList &layout, const QString &key) {
        for (const QVariant &v : layout) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("path")).toString() == key)
                return QPoint(m.value(QStringLiteral("col")).toInt(),
                              m.value(QStringLiteral("row")).toInt());
        }
        return QPoint(-1, -1);
    };
    QCOMPARE(posOf(compact, QStringLiteral("A")), QPoint(0, 0));
    QCOMPARE(posOf(compact, QStringLiteral("C")), QPoint(2, 0));
    QCOMPARE(posOf(compact, QStringLiteral("D")), QPoint(0, 1));
    QCOMPARE(posOf(compact, QStringLiteral("E")), QPoint(1, 1));

    // Saved positions are preserved; new items fill the first free slots.
    QVariantMap saved;
    saved.insert(QStringLiteral("a"), QVariantList{2, 1});
    saved.insert(QStringLiteral("b"), QVariantList{0, 0});
    saved.insert(QStringLiteral("x"), QVariantList{9, 9}); // out of range -> ignored
    const QVariantList laid = DesktopIconService::computeLayout(
        {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("D")},
        saved, 3, false);
    QCOMPARE(posOf(laid, QStringLiteral("A")), QPoint(2, 1));
    QCOMPARE(posOf(laid, QStringLiteral("B")), QPoint(0, 0));
    QCOMPARE(posOf(laid, QStringLiteral("C")), QPoint(1, 0));
    QCOMPARE(posOf(laid, QStringLiteral("D")), QPoint(2, 0));

    // Duplicate saved slot: the later key gets the next free slot.
    QVariantMap dup;
    dup.insert(QStringLiteral("a"), QVariantList{1, 0});
    dup.insert(QStringLiteral("b"), QVariantList{1, 0});
    const QVariantList dupLayout = DesktopIconService::computeLayout(
        {QStringLiteral("A"), QStringLiteral("B")}, dup, 3, false);
    QCOMPARE(posOf(dupLayout, QStringLiteral("A")), QPoint(1, 0));
    QCOMPARE(posOf(dupLayout, QStringLiteral("B")), QPoint(0, 0));

    // JSON persistence round-trip.
    const QString file = QDir(configDir.path()).filePath(QStringLiteral("desktop-icons.json"));
    QVariantMap positions;
    positions.insert(QStringLiteral("C:\\Users\\Test\\Desktop\\a.txt"), QVariantList{3, 2});
    positions.insert(QStringLiteral("shell:RecycleBinFolder"), QVariantList{0, 0});
    QVERIFY(DesktopIconService::savePositions(file, positions, 7));
    const QVariantMap loaded = DesktopIconService::loadPositions(file);
    QCOMPARE(loaded.value(QStringLiteral("c:\\users\\test\\desktop\\a.txt")).toList(),
             QVariantList({3, 2}));
    QCOMPARE(loaded.value(QStringLiteral("shell:recyclebinfolder")).toList(),
             QVariantList({0, 0}));
    QFile f(file);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    QCOMPARE(root.value(QStringLiteral("version")).toInt(), 2);
    QCOMPARE(root.value(QStringLiteral("grid")).toObject().value(QStringLiteral("cols")).toInt(), 7);
    f.close();

    // Paging layout: current page fills first, capacity splits pages.
    const QStringList pkeys = {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"),
                               QStringLiteral("D"), QStringLiteral("E"), QStringLiteral("F"),
                               QStringLiteral("G"), QStringLiteral("H")};
    int pc = 0;
    int cp = 0;
    const QVariantList paged = DesktopIconService::computeLayout(
        pkeys, {}, 3, false, true, 0, 2, &pc, &cp);
    QCOMPARE(paged.size(), 8);
    QCOMPARE(pc, 2);
    QCOMPARE(cp, 0);
    auto pageOf = [&](const QVariantList &layout, const QString &key) {
        for (const QVariant &v : layout) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("path")).toString() == key)
                return m.value(QStringLiteral("page")).toInt();
        }
        return -1;
    };
    QCOMPARE(pageOf(paged, QStringLiteral("F")), 0);
    QCOMPARE(pageOf(paged, QStringLiteral("G")), 1);
    QCOMPARE(pageOf(paged, QStringLiteral("H")), 1);

    // Saved page placements preserved; new items prefer currentPage.
    QVariantMap savedPages;
    savedPages.insert(QStringLiteral("a"), QVariantList{0, 0, 0});
    savedPages.insert(QStringLiteral("b"), QVariantList{0, 0, 1});
    int pc2 = 0;
    int cp2 = 0;
    const QVariantList paged2 = DesktopIconService::computeLayout(
        {QStringLiteral("A"), QStringLiteral("NEW"), QStringLiteral("B")},
        savedPages, 3, false, true, 1, 2, &pc2, &cp2);
    QCOMPARE(pageOf(paged2, QStringLiteral("A")), 0);
    QCOMPARE(pageOf(paged2, QStringLiteral("B")), 1);
    QCOMPARE(pageOf(paged2, QStringLiteral("NEW")), 1);
    QCOMPARE(cp2, 1);
    QCOMPARE(pc2, 2);

    // v2 paging state round-trip.
    QVariantMap ppos;
    ppos.insert(QStringLiteral("a"), QVariantList{1, 2, 3});
    QVariantMap ppages;
    ppages.insert(QStringLiteral("a"), 3);
    QVERIFY(DesktopIconService::savePositions(file, ppos, 5, 4, 2, ppages, true));
    const QVariantMap pstate = DesktopIconService::loadPagingState(file);
    QCOMPARE(pstate.value(QStringLiteral("pageCount")).toInt(), 4);
    QCOMPARE(pstate.value(QStringLiteral("currentPage")).toInt(), 2);
    QCOMPARE(DesktopIconService::loadPages(file).value(QStringLiteral("a")).toInt(), 3);

    // DesktopShellHost probe shape (DefView present in an interactive session).
    const QJsonObject probe = DesktopShellHost::probeJson();
    QVERIFY(probe.contains(QStringLiteral("found")));
    QVERIFY(probe.contains(QStringLiteral("hidden")));

    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::desktopPagingNewItemDoesNotStealSlot()
{
    const QByteArray prevConfigDir = qgetenv("TENDER_CONFIG_DIR");
    QTemporaryDir configDir;
    QTemporaryDir deskRoot;
    QVERIFY(configDir.isValid());
    QVERIFY(deskRoot.isValid());
    qputenv("TENDER_CONFIG_DIR", configDir.path().toUtf8());

    const QString deskDir = QDir::toNativeSeparators(deskRoot.path());
    QDir desk(deskDir);
    QVERIFY(desk.mkdir(QStringLiteral("Zeta")));
    QVERIFY(desk.mkdir(QStringLiteral("Beta")));
    const QString zeta = QDir::toNativeSeparators(desk.filePath(QStringLiteral("Zeta")));
    const QString beta = QDir::toNativeSeparators(desk.filePath(QStringLiteral("Beta")));

    // Saved layout: Zeta occupies page 0's first slot; Beta occupies page 1's
    // first slot; the user is currently on page 1 (the second page).
    {
        Settings settings;
        settings.setDesktopIconsPagingEnabled(true);
        QVariantMap positions;
        QVariantMap pages;
        positions.insert(zeta.toLower(), QVariantList{0, 0, 0});
        positions.insert(beta.toLower(), QVariantList{0, 0, 1});
        pages.insert(zeta.toLower(), 0);
        pages.insert(beta.toLower(), 1);
        const QString file = QDir(configDir.path()).filePath(QStringLiteral("desktop-icons.json"));
        QVERIFY(DesktopIconService::savePositions(file, positions, 15, 2, 1, pages, true));
    }

    {
        Settings settings;
        DesktopIconService svc(&settings, nullptr, nullptr, QStringList{deskDir});
        svc.start();
        // A new directory is dropped onto the desktop while page 1 is showing.
        QVERIFY(desk.mkdir(QStringLiteral("Alpha")));
        svc.refresh();
        auto slotOf = [&](const QString &path, int *col, int *row, int *page) {
            for (const QVariant &v : svc.items()) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("path")).toString().compare(path, Qt::CaseInsensitive) != 0)
                    continue;
                *col = m.value(QStringLiteral("col")).toInt();
                *row = m.value(QStringLiteral("row")).toInt();
                *page = m.value(QStringLiteral("page")).toInt();
                return true;
            }
            return false;
        };
        int zc = -1, zr = -1, zp = -1;
        int bc = -1, br = -1, bp = -1;
        int ac = -1, ar = -1, ap = -1;
        QVERIFY(slotOf(zeta, &zc, &zr, &zp));
        QVERIFY(slotOf(beta, &bc, &br, &bp));
        const QString alpha = QDir::toNativeSeparators(desk.filePath(QStringLiteral("Alpha")));
        QVERIFY(slotOf(alpha, &ac, &ar, &ap));
        // Existing icons keep their saved slots; the new item takes the first
        // free slot on the current page instead of hijacking Zeta's page-0 slot.
        QCOMPARE(zp, 0);
        QCOMPARE(zc, 0);
        QCOMPARE(zr, 0);
        QCOMPARE(bp, 1);
        QCOMPARE(bc, 0);
        QCOMPARE(br, 0);
        QCOMPARE(ap, 1);
        QCOMPARE(ac, 1);
        QCOMPARE(ar, 0);
        svc.stop();
    }

    if (prevConfigDir.isEmpty())
        qunsetenv("TENDER_CONFIG_DIR");
    else
        qputenv("TENDER_CONFIG_DIR", prevConfigDir);
}

void TestCore::trayProbeHelpers()
{
    QCOMPARE(TrayProbe::displayLabel(QStringLiteral(" Clash Verge 2.6.0\n系统代理: on")),
             QStringLiteral("Clash Verge 2.6.0"));
    QCOMPARE(TrayProbe::displayLabel(QStringLiteral("   ")), QStringLiteral("托盘项"));
    QCOMPARE(TrayProbe::displayLabel(QStringLiteral(" 微信")), QStringLiteral("微信"));

    auto item = [](const QString &name, const QString &aid, const QString &cls, bool invokable,
                   int x = 0, int y = 0) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), name);
        m.insert(QStringLiteral("automationId"), aid);
        m.insert(QStringLiteral("className"), cls);
        m.insert(QStringLiteral("invokable"), invokable);
        m.insert(QStringLiteral("x"), x);
        m.insert(QStringLiteral("y"), y);
        return m;
    };
    QVariantList raw;
    raw << item(QStringLiteral("A"), QStringLiteral("NotifyItemIcon"), QStringLiteral("SystemTray.NormalButton"), true)
        << item(QStringLiteral("A"), QStringLiteral("NotifyItemIcon"), QStringLiteral("SystemTray.NormalButton"), true)
        << item(QString(), QStringLiteral("NotifyItemIcon"), QStringLiteral("SystemTray.NormalButton"), true)
        << item(QStringLiteral("B"), QStringLiteral("NotifyItemIcon"), QStringLiteral("SystemTray.NormalButton"), false, 10, 0)
        << item(QStringLiteral("A"), QStringLiteral("NotifyItemIcon"), QStringLiteral("SystemTray.NormalButton"), true, 10, 0);
    const QVariantList deduped = TrayProbe::dedupeItems(raw);
    QCOMPARE(deduped.size(), 3);

    const QVariantList empty;
    const QVariantList invokable = {item(QStringLiteral("A"), QStringLiteral("SystemTrayIcon"), QStringLiteral("SystemTray.NormalButton"), true)};
    const QVariantList nonInvokable = {item(QStringLiteral("A"), QStringLiteral("SystemTrayIcon"), QStringLiteral("SystemTray.NormalButton"), false)};
    QCOMPARE(TrayProbe::capabilityFor(empty, empty), QStringLiteral("native-fallback"));
    QCOMPARE(TrayProbe::capabilityFor(nonInvokable, empty), QStringLiteral("degraded"));
    QCOMPARE(TrayProbe::capabilityFor(invokable, empty), QStringLiteral("ok"));
    QCOMPARE(TrayProbe::capabilityFor(empty, invokable), QStringLiteral("ok"));

    const QString sig1 = TrayProbe::signature(QStringLiteral("0.2.0"), QStringLiteral("26300.10251"), invokable);
    QCOMPARE(sig1, TrayProbe::signature(QStringLiteral("0.2.0"), QStringLiteral("26300.10251"), invokable));
    QVERIFY(sig1 != TrayProbe::signature(QStringLiteral("0.2.1"), QStringLiteral("26300.10251"), invokable));
    QVERIFY(sig1 != TrayProbe::signature(QStringLiteral("0.2.0"), QStringLiteral("26300.10252"), invokable));
    QVERIFY(sig1 != TrayProbe::signature(QStringLiteral("0.2.0"), QStringLiteral("26300.10251"), nonInvokable));
}


void TestCore::hotkeyWinComboConsumedByWheel()
{
    HotkeyState state;
    state.setEnabled(true, true, true, true, true, true, true, true, true, true);
    HotkeyState::Result r = state.onKey(HotkeyState::KeyLWin, true, false);
    QVERIFY(r.swallow);
    QVERIFY(state.winDown());
    state.markWinCombo();
    r = state.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!state.winDown());

    // Plain Win tap still opens Start.
    state.onKey(HotkeyState::KeyLWin, true, false);
    r = state.onKey(HotkeyState::KeyLWin, false, false);
    QCOMPARE(r.action, QStringLiteral("start"));
}

void TestCore::transferLaneClassificationAndReordering()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QVERIFY(FileTransferService::isLightKind(QStringLiteral("rename")));
    QVERIFY(FileTransferService::isLightKind(QStringLiteral("newFolder")));
    QVERIFY(!FileTransferService::isLightKind(QStringLiteral("copy")));
    QVERIFY(!FileTransferService::isLightKind(QStringLiteral("move")));
    QVERIFY(!FileTransferService::isLightKind(QStringLiteral("delete")));
    QVERIFY(!FileTransferService::isLightKind(QStringLiteral("restore")));
    QVERIFY(!FileTransferService::isLightKind(QStringLiteral("emptyRecycle")));
    QVERIFY(!FileTransferService::isLightKind(QStringLiteral("unknownKind")));

    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkdir(QStringLiteral("src")));
    QVERIFY(r.mkdir(QStringLiteral("dest")));
    QVERIFY(r.mkdir(QStringLiteral("light")));
    QVERIFY(r.mkdir(QStringLiteral("lightDest")));
    auto p = [&](const QString &rel) { return QDir::toNativeSeparators(r.filePath(rel)); };
    const QString blocker = p(QStringLiteral("src/block.txt"));
    const QString f1 = p(QStringLiteral("src/f1.txt"));
    const QString f2 = p(QStringLiteral("src/f2.txt"));
    const QString f3 = p(QStringLiteral("src/f3.txt"));
    const QString lightLocked = p(QStringLiteral("light/l.txt"));
    QVERIFY(writeTestFile(blocker, "block"));
    QVERIFY(writeTestFile(f1, "1"));
    QVERIFY(writeTestFile(f2, "2"));
    QVERIFY(writeTestFile(f3, "3"));
    QVERIFY(writeTestFile(lightLocked, "light-lock"));
    const QString destDir = p(QStringLiteral("dest"));
    const QString lightDest = p(QStringLiteral("lightDest"));
    HANDLE hb = CreateFileW(blocker.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(hb != INVALID_HANDLE_VALUE);
    HANDLE hl = CreateFileW(lightLocked.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(hl != INVALID_HANDLE_VALUE);

    {
        FileTransferService svc;
        QSignalSpy finished(&svc, &FileTransferService::taskFinished);
        QSignalSpy unlockSpy(&svc, &FileTransferService::unlockRequested);
        auto taskById = [&](int id) {
            for (const QVariant &v : svc.tasks()) {
                if (v.toMap().value(QStringLiteral("id")).toInt() == id)
                    return v.toMap();
            }
            return QVariantMap();
        };
        auto heavyQueuedIds = [&]() {
            QList<int> ids;
            for (const QVariant &v : svc.tasks()) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("state")).toString() == QStringLiteral("queued")
                    && !FileTransferService::isLightKind(
                        m.value(QStringLiteral("kind")).toString()))
                    ids.append(m.value(QStringLiteral("id")).toInt());
            }
            return ids;
        };

        const int h0 = svc.enqueueMove({blocker}, destDir);
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == 1, 5000);
        const int h1 = svc.enqueueCopy({f1}, destDir);
        const int h2 = svc.enqueueCopy({f2}, destDir);
        const int h3 = svc.enqueueCopy({f3}, destDir);
        QCOMPARE(heavyQueuedIds(), (QList<int>{h1, h2, h3}));
        QCOMPARE(taskById(h1).value(QStringLiteral("light")).toBool(), false);
        QCOMPARE(taskById(h1).value(QStringLiteral("canPin")).toBool(), false);
        QCOMPARE(taskById(h1).value(QStringLiteral("canMoveUp")).toBool(), false);
        QCOMPARE(taskById(h1).value(QStringLiteral("canMoveDown")).toBool(), true);
        QCOMPARE(taskById(h2).value(QStringLiteral("canPin")).toBool(), true);
        QCOMPARE(taskById(h3).value(QStringLiteral("canMoveDown")).toBool(), false);

        QSignalSpy changed(&svc, &FileTransferService::tasksChanged);
        QVERIFY(svc.pinTransferTask(h3));
        QVERIFY(changed.count() > 0);
        QCOMPARE(heavyQueuedIds(), (QList<int>{h3, h1, h2}));
        QVERIFY(!svc.pinTransferTask(h3));
        QVERIFY(svc.moveTransferTask(h3, 1));
        QCOMPARE(heavyQueuedIds(), (QList<int>{h1, h3, h2}));
        QVERIFY(svc.moveTransferTask(h3, -1));
        QCOMPARE(heavyQueuedIds(), (QList<int>{h3, h1, h2}));
        QVERIFY(!svc.moveTransferTask(h3, -1));
        QVERIFY(!svc.moveTransferTask(h2, 1));
        QVERIFY(!svc.moveTransferTask(h2, 2));
        QVERIFY(!svc.moveTransferTask(h0, -1));
        QVERIFY(!svc.moveTransferTask(9999, 1));

        // Light lane: the locked rename stays active (its Unlock prompt is
        // deferred behind h0's single prompt), so the newFolder behind it is queued.
        const int lr = svc.enqueueRename(lightLocked, QStringLiteral("l2.txt"));
        QTest::qWait(900);
        QCOMPARE(unlockSpy.count(), 1); // single prompt instance: h0 still owns it
        QCOMPARE(taskById(lr).value(QStringLiteral("state")).toString(),
                 QStringLiteral("running"));
        const int lf = svc.enqueueNewFolder(lightDest, QStringLiteral("sub"));
        QCOMPARE(taskById(lf).value(QStringLiteral("state")).toString(),
                 QStringLiteral("queued"));
        QCOMPARE(taskById(lf).value(QStringLiteral("light")).toBool(), true);
        QVERIFY(!svc.moveTransferTask(lf, -1));
        QVERIFY(!svc.pinTransferTask(lf));
        QVERIFY(!svc.moveTransferTask(lr, 1));
        QCOMPARE(heavyQueuedIds(), (QList<int>{h3, h1, h2}));

        svc.cancelAll();
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 2, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 5000);
    }
    CloseHandle(hb);
    CloseHandle(hl);
    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::transferDualLaneParallelAndOverlap()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkdir(QStringLiteral("d1")));
    QVERIFY(r.mkdir(QStringLiteral("d2")));
    QVERIFY(r.mkdir(QStringLiteral("d3")));
    QVERIFY(r.mkdir(QStringLiteral("d4")));
    auto p = [&](const QString &rel) { return QDir::toNativeSeparators(r.filePath(rel)); };
    const QString d1 = p(QStringLiteral("d1"));
    const QString d2 = p(QStringLiteral("d2"));
    const QString d3 = p(QStringLiteral("d3"));
    const QString d4 = p(QStringLiteral("d4"));
    const QString lockedA = p(QStringLiteral("d1/lockedA.txt"));
    const QString lockedB = p(QStringLiteral("d1/lockedB.txt"));
    const QString other = p(QStringLiteral("d3/other.txt"));
    QVERIFY(writeTestFile(lockedA, "a"));
    QVERIFY(writeTestFile(lockedB, "b"));
    QVERIFY(writeTestFile(other, "other"));
    HANDLE hA = CreateFileW(lockedA.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(hA != INVALID_HANDLE_VALUE);
    HANDLE hB = CreateFileW(lockedB.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(hB != INVALID_HANDLE_VALUE);

    {
        FileTransferService svc;
        QSignalSpy finished(&svc, &FileTransferService::taskFinished);
        QSignalSpy unlockSpy(&svc, &FileTransferService::unlockRequested);
        auto taskState = [&](int id) {
            for (const QVariant &v : svc.tasks()) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("id")).toInt() == id)
                    return m.value(QStringLiteral("state")).toString();
            }
            return QString();
        };

        const int heavyMove = svc.enqueueMove({lockedA}, d2);
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == 1, 5000);
        QCOMPARE(taskState(heavyMove), QStringLiteral("waitingUnlock"));

        // Non-overlapping light task finishes while heavy is still waiting.
        const int ren = svc.enqueueRename(other, QStringLiteral("renamed.txt"));
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 5000);
        QCOMPARE(finished.at(0).at(0).toInt(), ren);
        QVERIFY(finished.at(0).at(1).toBool());
        QVERIFY(QFileInfo::exists(p(QStringLiteral("d3/renamed.txt"))));
        QCOMPARE(taskState(heavyMove), QStringLiteral("waitingUnlock"));

        // Sibling work in the same destDir is NOT overlapping: heavyMove only
        // writes d2\lockedA.txt, so creating d2\siblingSub must run immediately
        // (regression: destDir itself was previously treated as affected, which
        // deferred a Desktop rename behind a copy into Desktop\Vibe Coding).
        const int siblingFolder = svc.enqueueNewFolder(d2, QStringLiteral("siblingSub"));
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 2, 5000);
        QCOMPARE(finished.at(1).at(0).toInt(), siblingFolder);
        QVERIFY(finished.at(1).at(1).toBool());
        QVERIFY(QFileInfo::exists(p(QStringLiteral("d2/siblingSub"))));
        QCOMPARE(taskState(heavyMove), QStringLiteral("waitingUnlock"));

        // Same target path as the active heavy task is deferred.
        const int blockedFolder = svc.enqueueNewFolder(d2, QStringLiteral("lockedA.txt"));
        QTest::qWait(300);
        QCOMPARE(taskState(blockedFolder), QStringLiteral("queued"));
        QVERIFY(!QFileInfo::exists(p(QStringLiteral("d2/lockedA.txt"))));
        QCOMPARE(finished.count(), 2);

        svc.handleUnlockResult(lockedA, false);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 4, 8000);
        bool sawHeavy = false;
        bool sawFolder = false;
        for (int i = 2; i < finished.count(); ++i) {
            const int id = finished.at(i).at(0).toInt();
            const bool ok = finished.at(i).at(1).toBool();
            if (id == heavyMove) {
                sawHeavy = true;
                QVERIFY(!ok);
            } else if (id == blockedFolder) {
                sawFolder = true;
                QVERIFY(ok);
            }
        }
        QVERIFY(sawHeavy);
        QVERIFY(sawFolder);
        QVERIFY(QFileInfo::exists(p(QStringLiteral("d2/lockedA.txt"))));
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 4000);

        // Reverse direction: active light waits on Unlock; overlapping heavy defers.
        const int lr = svc.enqueueRename(lockedB, QStringLiteral("lockedB2.txt"));
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == 2, 8000);
        QCOMPARE(unlockSpy.at(1).at(0).toString(), lockedB);
        const int heavyCopy = svc.enqueueCopy({d1}, d4);
        QTest::qWait(300);
        QCOMPARE(taskState(heavyCopy), QStringLiteral("queued"));
        QVERIFY(!QFileInfo::exists(p(QStringLiteral("d4/d1/lockedA.txt"))));
        const int before = finished.count();
        svc.handleUnlockResult(lockedB, false);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= before + 2, 8000);
        bool sawLight = false;
        bool sawCopy = false;
        for (int i = before; i < finished.count(); ++i) {
            const int id = finished.at(i).at(0).toInt();
            const bool ok = finished.at(i).at(1).toBool();
            if (id == lr) {
                sawLight = true;
                QVERIFY(!ok);
            } else if (id == heavyCopy) {
                sawCopy = true;
                QVERIFY(ok);
            }
        }
        QVERIFY(sawLight);
        QVERIFY(sawCopy);
        QVERIFY(QFileInfo::exists(p(QStringLiteral("d4/d1/lockedA.txt"))));
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 4000);
    }
    CloseHandle(hA);
    CloseHandle(hB);
    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::transferLongPathCopy()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkdir(QStringLiteral("src")));
    QVERIFY(r.mkdir(QStringLiteral("dst")));
    const QString src = QDir::toNativeSeparators(r.filePath(QStringLiteral("src")));
    const QString dst = QDir::toNativeSeparators(r.filePath(QStringLiteral("dst")));
    QString deep = src;
    while (deep.size() < 280) {
        deep += QStringLiteral("\\segment0123456789abcdefghij");
        const std::wstring w = testLongWinPath(deep);
        if (!CreateDirectoryW(w.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            QFAIL("cannot create long path fixture");
    }
    const QString deepFile = deep + QStringLiteral("\\payload.txt");
    QVERIFY(deepFile.size() > 260);
    HANDLE h = CreateFileW(testLongWinPath(deepFile).c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(h != INVALID_HANDLE_VALUE);
    const char payload[] = "long-path-ok";
    DWORD written = 0;
    QVERIFY(WriteFile(h, payload, sizeof(payload) - 1, &written, nullptr));
    QCOMPARE(written, DWORD(sizeof(payload) - 1));
    CloseHandle(h);

    {
        FileTransferService svc;
        QSignalSpy finished(&svc, &FileTransferService::taskFinished);
        const int id = svc.enqueueCopy({src}, dst);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 20000);
        QCOMPARE(finished.at(0).at(0).toInt(), id);
        const QString message =
            svc.tasks().isEmpty() ? QString() : svc.tasks().first().toMap().value(QStringLiteral("message")).toString();
        QVERIFY2(finished.at(0).at(1).toBool(), qPrintable(message));
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 4000);
    }

    const QString copied =
        dst + QStringLiteral("\\src") + deep.mid(src.size()) + QStringLiteral("\\payload.txt");
    HANDLE rh = CreateFileW(testLongWinPath(copied).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(rh != INVALID_HANDLE_VALUE);
    char buf[32]{};
    DWORD got = 0;
    QVERIFY(ReadFile(rh, buf, sizeof(buf) - 1, &got, nullptr));
    CloseHandle(rh);
    QCOMPARE(QByteArray(buf, int(got)), QByteArray(payload, sizeof(payload) - 1));
    removeTestLongTree(dst + QStringLiteral("\\src"));
    removeTestLongTree(src);
}

void TestCore::transferPromptSerializationAndCancelAll()
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    for (const char *d : {"dA", "dB", "dC", "dD", "destA"})
        QVERIFY(r.mkdir(QString::fromLatin1(d)));
    auto p = [&](const QString &rel) { return QDir::toNativeSeparators(r.filePath(rel)); };
    const QString dA = p(QStringLiteral("dA"));
    const QString dB = p(QStringLiteral("dB"));
    const QString dC = p(QStringLiteral("dC"));
    const QString dD = p(QStringLiteral("dD"));
    const QString destA = p(QStringLiteral("destA"));
    const QString lockedA = QDir::toNativeSeparators(QDir(dA).filePath(QStringLiteral("a.txt")));
    const QString lockedB = p(QStringLiteral("dB/b.txt"));
    const QString lockedC = p(QStringLiteral("dC/c.txt"));
    const QString lockedD = p(QStringLiteral("dD/d.txt"));
    QVERIFY(writeTestFile(lockedA, "a"));
    QVERIFY(writeTestFile(lockedB, "b"));
    QVERIFY(writeTestFile(lockedC, "c"));
    QVERIFY(writeTestFile(lockedD, "d"));
    HANDLE hA = CreateFileW(lockedA.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(hA != INVALID_HANDLE_VALUE);
    HANDLE hB = CreateFileW(lockedB.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(hB != INVALID_HANDLE_VALUE);
    HANDLE hC = CreateFileW(lockedC.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(hC != INVALID_HANDLE_VALUE);
    HANDLE hD = CreateFileW(lockedD.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(hD != INVALID_HANDLE_VALUE);

    {
        FileTransferService svc;
        QSignalSpy finished(&svc, &FileTransferService::taskFinished);
        QSignalSpy unlockSpy(&svc, &FileTransferService::unlockRequested);
        auto taskState = [&](int id) {
            for (const QVariant &v : svc.tasks()) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("id")).toInt() == id)
                    return m.value(QStringLiteral("state")).toString();
            }
            return QString();
        };

        // Heavy prompt owns the single Unlock window; light prompt waits.
        const int heavyA = svc.enqueueMove({lockedA}, destA);
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == 1, 5000);
        QCOMPARE(unlockSpy.at(0).at(0).toString(), lockedA);
        const int lightB = svc.enqueueRename(lockedB, QStringLiteral("b2.txt"));
        QTest::qWait(800);
        QCOMPARE(unlockSpy.count(), 1);
        QCOMPARE(taskState(lightB), QStringLiteral("running"));
        QCOMPARE(taskState(heavyA), QStringLiteral("waitingUnlock"));

        svc.handleUnlockResult(lockedA, false);
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == 2, 5000);
        QCOMPARE(unlockSpy.at(1).at(0).toString(), lockedB);
        QTRY_COMPARE_WITH_TIMEOUT(taskState(lightB), QStringLiteral("waitingUnlock"), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(taskState(heavyA).isEmpty(), 3000);
        svc.handleUnlockResult(lockedB, false);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 2, 5000);
        for (int i = 0; i < finished.count(); ++i)
            QVERIFY(!finished.at(i).at(1).toBool());
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 4000);

        // cancelAll cancels both active lanes and never surfaces the queued prompt.
        const int heavyC = svc.enqueueDelete({lockedC}, false);
        QTRY_VERIFY_WITH_TIMEOUT(unlockSpy.count() == 3, 5000);
        QCOMPARE(unlockSpy.at(2).at(0).toString(), lockedC);
        const int lightD = svc.enqueueRename(lockedD, QStringLiteral("d2.txt"));
        QTest::qWait(800);
        QCOMPARE(unlockSpy.count(), 3);
        QCOMPARE(taskState(lightD), QStringLiteral("running"));
        const int beforeCancel = finished.count();
        svc.cancelAll();
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= beforeCancel + 2, 8000);
        QCOMPARE(unlockSpy.count(), 3);
        QVERIFY(!QFileInfo::exists(p(QStringLiteral("dD/d2.txt"))));
        QVERIFY(QFileInfo::exists(lockedC));
        QVERIFY(QFileInfo::exists(lockedD));
        bool sawC = false;
        bool sawD = false;
        for (int i = beforeCancel; i < finished.count(); ++i) {
            const int id = finished.at(i).at(0).toInt();
            const bool ok = finished.at(i).at(1).toBool();
            if (id == heavyC) {
                sawC = true;
                QVERIFY(!ok);
            } else if (id == lightD) {
                sawD = true;
                QVERIFY(!ok);
            }
        }
        QVERIFY(sawC);
        QVERIFY(sawD);
        QTRY_VERIFY_WITH_TIMEOUT(svc.tasks().isEmpty(), 4000);
    }
    CloseHandle(hA);
    CloseHandle(hB);
    CloseHandle(hC);
    CloseHandle(hD);
    if (SUCCEEDED(comHr))
        CoUninitialize();
}

void TestCore::hotkeyCapturePrtsc()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    auto r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("capture"));
    QVERIFY(r.inject.isEmpty());
    // Auto-repeat while held: swallow but do not re-fire.
    r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    r = st.onKey(HotkeyState::KeySnapshot, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Alt+PrtSc -> window capture mode.
    st.onKey(HotkeyState::KeyLMenu, true, false);
    r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("captureWindow"));
    st.onKey(HotkeyState::KeySnapshot, false, false);
    st.onKey(HotkeyState::KeyLMenu, false, false);

    // Shift/Ctrl combos pass through untouched.
    st.onKey(HotkeyState::KeyLShift, true, false);
    r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
    st.onKey(HotkeyState::KeySnapshot, false, false);
    st.onKey(HotkeyState::KeyLShift, false, false);

    st.onKey(HotkeyState::KeyLControl, true, false);
    r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
    st.onKey(HotkeyState::KeySnapshot, false, false);
    st.onKey(HotkeyState::KeyLControl, false, false);

    // Win+PrtSc is forwarded, not turned into a Tender capture action.
    st.onKey(HotkeyState::KeyLWin, true, false);
    r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.swallow);
    QVERIFY(!r.inject.isEmpty());
    st.onKey(HotkeyState::KeySnapshot, false, false);
    st.onKey(HotkeyState::KeyLWin, false, false);

    // Disabled capture lets the key reach Windows.
    HotkeyState off;
    off.setEnabled(true, true, true, true, false, false, false, false, true, false, false);
    r = off.onKey(HotkeyState::KeySnapshot, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());

    // Injected events never trigger.
    r = st.onKey(HotkeyState::KeySnapshot, true, true);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());

    // reset() clears the latch so the next press fires again.
    st.onKey(HotkeyState::KeySnapshot, true, false);
    st.reset();
    r = st.onKey(HotkeyState::KeySnapshot, true, false);
    QCOMPARE(r.action, QStringLiteral("capture"));
}

void TestCore::settingsCaptureDefaultsAndPersistence()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    {
        Settings s;
        QCOMPARE(s.capturePrtsc(), true);
        QCOMPARE(s.captureLastMode(), QStringLiteral("screenshot"));
        QCOMPARE(s.captureLastSelect(), QStringLiteral("rect"));
        QCOMPARE(s.captureScreenshotDir(), QString());
        QCOMPARE(s.captureRecordDir(),
                 QDir::toNativeSeparators(
                     QDir(QDir::homePath()).filePath(QStringLiteral("Videos/屏幕录制"))));
        QCOMPARE(s.captureRecordFps(), 30);
        QCOMPARE(s.captureRecordSystemAudio(), true);
        QCOMPARE(s.captureRecordMic(), true);
        QCOMPARE(s.captureOcrLanguage(), QStringLiteral("auto"));
        QCOMPARE(s.captureColor(QStringLiteral("text")), QStringLiteral("#ff5a5f"));
        QCOMPARE(s.captureColor(QStringLiteral("arrow")), QStringLiteral("#ff5a5f"));
        QCOMPARE(s.captureColor(QStringLiteral("pen")), QStringLiteral("#ff5a5f"));
        QVERIFY(s.captureRecBarPos().x() < -90000);
        QVERIFY(s.captureTopBarPos().x() < -90000);

        s.setCapturePrtsc(false);
        s.setCaptureLastMode(QStringLiteral("record"));
        s.setCaptureLastSelect(QStringLiteral("window"));
        s.setCaptureScreenshotDir(QStringLiteral("C:/Shots"));
        s.setCaptureRecordDir(QStringLiteral("C:/Vids"));
        s.setCaptureRecordFps(60);
        s.setCaptureRecordFps(45); // normalized to 30/60
        s.setCaptureRecordFps(60);
        s.setCaptureRecordSystemAudio(false);
        s.setCaptureRecordMic(true);
        s.setCaptureOcrLanguage(QStringLiteral("zh-Hans-CN"));
        s.setCaptureColor(QStringLiteral("text"), QStringLiteral("#123456"));
        s.setCaptureRecBarPos(QPoint(320, 48));
        s.setCaptureTopBarPos(QPoint(140, 260));
    }
    {
        Settings s;
        QCOMPARE(s.capturePrtsc(), false);
        QCOMPARE(s.captureLastMode(), QStringLiteral("record"));
        QCOMPARE(s.captureLastSelect(), QStringLiteral("window"));
        QCOMPARE(s.captureScreenshotDir(), QStringLiteral("C:/Shots"));
        QCOMPARE(s.captureRecordDir(), QStringLiteral("C:/Vids"));
        QCOMPARE(s.captureRecordFps(), 60);
        QCOMPARE(s.captureRecordSystemAudio(), false);
        QCOMPARE(s.captureRecordMic(), true);
        QCOMPARE(s.captureOcrLanguage(), QStringLiteral("zh-Hans-CN"));
        QCOMPARE(s.captureColor(QStringLiteral("text")), QStringLiteral("#123456"));
        QCOMPARE(s.captureColor(QStringLiteral("pen")), QStringLiteral("#ff5a5f"));
        QCOMPARE(s.captureRecBarPos(), QPoint(320, 48));
        QCOMPARE(s.captureTopBarPos(), QPoint(140, 260));
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::captureModelUndoEraseAndRender()
{
    CaptureModel model;
    QVERIFY(!model.canUndo());
    QVERIFY(!model.undo());
    QVERIFY(!model.redo());

    model.addText(QPointF(20, 20), QStringLiteral("Hi"), QColor("#FF0000"), 24);
    model.addPenStroke({QPointF(10, 60), QPointF(60, 60)}, QColor("#00FF00"), 6);
    model.addArrow(QPointF(100, 100), QPointF(200, 100), QColor("#0000FF"), 6);
    model.addShape(false, QPointF(250, 40), QPointF(330, 120), QColor("#FFFF00"), 4);
    model.addShape(true, QPointF(350, 40), QPointF(430, 120), QColor("#FF00FF"), 4);
    QCOMPARE(model.count(), 5);
    QVERIFY(model.canUndo());
    QVERIFY(!model.canRedo());

    // Object eraser removes the topmost hit item (arrow shaft).
    QCOMPARE(model.eraseAt(QPointF(150, 100)), 1);
    QCOMPARE(model.count(), 4);
    QVERIFY(model.undo());
    QCOMPARE(model.count(), 5);
    QVERIFY(model.redo());
    QCOMPARE(model.count(), 4);

    // A new annotation clears the redo stack.
    model.addText(QPointF(10, 200), QStringLiteral("new"), QColor("#FFFFFF"), 18);
    QVERIFY(!model.canRedo());
    QCOMPARE(model.count(), 5);

    // Segment eraser sweeps multiple intersecting objects.
    const int swept = model.eraseAlong(QPointF(0, 60), QPointF(320, 60));
    QVERIFY(swept >= 2);

    while (model.undo()) {}
    QCOMPARE(model.count(), 0);
    QVERIFY(!model.canUndo());

    // Render output size matches selection and paints item colors.
    model.addPenStroke({QPointF(10, 10), QPointF(120, 10)}, QColor("#FF0000"), 8);
    model.addText(QPointF(20, 60), QStringLiteral("AB"), QColor("#00FF00"), 30);
    QImage base(400, 300, QImage::Format_ARGB32_Premultiplied);
    base.fill(Qt::black);
    const QImage img = model.render(QRect(0, 0, 400, 300), base);
    QCOMPARE(img.size(), QSize(400, 300));
    QVERIFY(qRed(img.pixel(60, 10)) > 180);
    bool sawGreen = false;
    for (int y = 60; y < 100 && !sawGreen; ++y) {
        for (int x = 20; x < 80; ++x) {
            const QRgb c = img.pixel(x, y);
            if (qGreen(c) > 150 && qRed(c) < 100) {
                sawGreen = true;
                break;
            }
        }
    }
    QVERIFY(sawGreen);

    // Cropped selection offset translates items.
    const QImage crop = model.render(QRect(0, 0, 80, 80));
    QCOMPARE(crop.size(), QSize(80, 80));

    // History cap keeps at most 200 undo steps.
    CaptureModel capped;
    for (int i = 0; i < 230; ++i)
        capped.addText(QPointF(i % 100, i % 100), QStringLiteral("x"), Qt::white, 12);
    int undos = 0;
    while (capped.undo()) {
        if (++undos > 250)
            break;
    }
    QVERIFY(undos >= 199 && undos <= 200);
}

void TestCore::captureWindowFilterPredicate()
{
    using W = CaptureWindowList;
    // Normal visible app window.
    QVERIFY(W::isCandidate(true, false, false, false, false, 800, 600,
                           QStringLiteral("Notepad"), QStringLiteral("note.txt"), false));
    // Hidden, cloaked, minimized, own process, zero size.
    QVERIFY(!W::isCandidate(false, false, false, false, false, 800, 600,
                            QStringLiteral("Notepad"), QStringLiteral("x"), false));
    QVERIFY(!W::isCandidate(true, true, false, false, false, 800, 600,
                            QStringLiteral("Notepad"), QStringLiteral("x"), false));
    QVERIFY(!W::isCandidate(true, false, true, false, false, 800, 600,
                            QStringLiteral("Notepad"), QStringLiteral("x"), false));
    QVERIFY(!W::isCandidate(true, false, false, true, false, 800, 600,
                            QStringLiteral("Notepad"), QStringLiteral("x"), false));
    QVERIFY(!W::isCandidate(true, false, false, false, false, 0, 600,
                            QStringLiteral("Notepad"), QStringLiteral("x"), false));
    // Shell desktop classes are never capturable.
    QVERIFY(!W::isCandidate(true, false, false, false, false, 1920, 1080,
                            QStringLiteral("Progman"), QString(), false));
    QVERIFY(!W::isCandidate(true, false, false, false, false, 1920, 40,
                            QStringLiteral("Shell_TrayWnd"), QString(), false));
    // Untitled tool windows are skipped; owned dialogs are allowed.
    QVERIFY(!W::isCandidate(true, false, false, false, true, 300, 200,
                            QStringLiteral("ToolClass"), QString(), false));
    QVERIFY(W::isCandidate(true, false, false, false, false, 420, 240,
                           QStringLiteral("#32770"), QStringLiteral("另存为"), true));
    // Untitled non-tool window allowed (title falls back to process name).
    QVERIFY(W::isCandidate(true, false, false, false, false, 640, 480,
                           QStringLiteral("CustomClass"), QString(), false));
}

void TestCore::screenSnapshotMapping()
{
    const QVector<ScreenInfo> screens = ScreenSnapshot::screens();
    QVERIFY(!screens.isEmpty());
    const QRect virt = ScreenSnapshot::virtualPhysicalRect();
    QVERIFY(virt.width() > 0 && virt.height() > 0);
    for (const ScreenInfo &info : screens) {
        QVERIFY(info.dpr > 0.0);
        QVERIFY(info.logicalRect.width() > 0 && info.logicalRect.height() > 0);
        QVERIFY(info.physicalRect.width() > 0 && info.physicalRect.height() > 0);
        // The logical->physical mapping of the screen's logical rect equals
        // its native monitor rect (within a pixel for rounding).
        const QRect mapped = ScreenSnapshot::physicalRectFromLogical(info.logicalRect);
        QVERIFY(qAbs(mapped.x() - info.physicalRect.x()) <= 1);
        QVERIFY(qAbs(mapped.y() - info.physicalRect.y()) <= 1);
        const QPoint center = ScreenSnapshot::physicalFromLogical(
            info.logicalRect.x() + info.logicalRect.width() / 2.0,
            info.logicalRect.y() + info.logicalRect.height() / 2.0);
        QVERIFY(info.physicalRect.contains(center));
    }
    const QPoint p = ScreenSnapshot::physicalFromLogical(screens.first().logicalRect.x() + 10,
                                                         screens.first().logicalRect.y() + 10);
    QVERIFY(screens.first().physicalRect.contains(p));
}

void TestCore::ocrJoinLines()
{
    QCOMPARE(OcrService::joinLines({QStringLiteral("Hello"), QStringLiteral("World")}),
             QStringLiteral("Hello\nWorld"));
    QCOMPARE(OcrService::joinLines({QStringLiteral("a"), QStringLiteral("  "),
                                    QStringLiteral("b")}),
             QStringLiteral("a\nb"));
    QCOMPARE(OcrService::joinLines({}), QString());
}

void TestCore::selectionGeometryMoveResize()
{
    using namespace SelectionGeometry;
    const QRect bounds(0, 0, 1000, 800);
    const QRect base(100, 100, 200, 150);

    // Move clamps to desktop bounds, free move keeps size.
    QCOMPARE(moveBy(base, QPointF(-500, -500), bounds), QRect(0, 0, 200, 150));
    QCOMPARE(moveBy(base, QPointF(50, 25), bounds), QRect(150, 125, 200, 150));
    QCOMPARE(moveBy(QRect(900, 750, 200, 150), QPointF(500, 500), bounds),
             QRect(800, 650, 200, 150));

    // Edge / corner handles.
    QCOMPARE(hitTest(base, QPointF(102, 101)), int(TopLeft));
    QCOMPARE(hitTest(base, QPointF(299, 249)), int(BottomRight));
    QCOMPARE(hitTest(base, QPointF(200, 100)), int(Top));
    QCOMPARE(hitTest(base, QPointF(100, 175)), int(Left));
    QCOMPARE(hitTest(base, QPointF(200, 175)), int(Move));
    QCOMPARE(hitTest(base, QPointF(500, 500)), int(None));

    // Resize right edge, min size, flip past the opposite edge.
    QCOMPARE(resize(base, Right, QPointF(400, 175), false, bounds), QRect(100, 100, 300, 150));
    QCOMPARE(resize(base, Right, QPointF(110, 175), false, bounds).width(), MinSize);
    const QRect flipped = resize(base, Left, QPointF(320, 175), false, bounds);
    QCOMPARE(flipped.left(), 300);
    QVERIFY(flipped.width() >= MinSize);

    // Aspect lock on a corner handle.
    const QRect aspect = resize(QRect(0, 0, 200, 100), BottomRight, QPointF(400, 150),
                                true, bounds);
    QCOMPARE(aspect.size(), QSize(400, 200));

    // New-drag normalization + reverse drag.
    QCOMPARE(rectFromPoints(QPointF(300, 250), QPointF(120, 90)), QRect(120, 90, 180, 160));
    const QRect square = rectFromPoints(QPointF(100, 100), QPointF(300, 180), true);
    QCOMPARE(square.width(), square.height());

    // Point clamp.
    QCOMPARE(clampPoint(base, QPointF(-10, 400)), QPointF(100, 250));
    QVERIFY(contains(base, QPointF(100, 100)));
    QVERIFY(!contains(base, QPointF(99, 100)));
    QCOMPARE(handleFromName(handleName(TopRight)), int(TopRight));
    QCOMPARE(handleFromName(QStringLiteral("move")), int(Move));
}

void TestCore::captureModelTextEditMoveAndBatch()
{
    CaptureModel model;
    model.addText(QPointF(20, 20), QStringLiteral("Single"), QColor("#FFFFFF"), 24);
    const int first = 0;
    const QRectF oneLine = CaptureModel::textBounds(model.itemAt(first));
    model.addText(QPointF(20, 20), QStringLiteral("第一行\n第二行"), QColor("#FF0000"), 24);
    const int second = 1;
    const QRectF twoLines = CaptureModel::textBounds(model.itemAt(second));
    QVERIFY(oneLine.height() > 24.0);
    QVERIFY(twoLines.height() > oneLine.height() * 1.5);
    QVERIFY(twoLines.width() > 0.0);

    // Multi-line text hit test, top-most wins.
    QCOMPARE(model.hitTestTextIndex(QPointF(30, 30)), second);
    QCOMPARE(model.hitTestIndex(QPointF(30, 30)), second);

    // updateText / moveItem are undoable.
    QVERIFY(model.updateText(second, QStringLiteral("改色\n改字号"), QColor("#FF9F0A"), 36));
    QCOMPARE(model.itemAt(second).text, QStringLiteral("改色\n改字号"));
    QCOMPARE(model.itemAt(second).fontSize, 36.0);
    QCOMPARE(model.itemAt(second).color, QColor("#FF9F0A"));
    QVERIFY(model.moveItem(second, QPointF(80, 90)));
    QCOMPARE(model.itemAt(second).points.at(0), QPointF(80, 90));
    QVERIFY(model.undo()); // undo move
    QCOMPARE(model.itemAt(second).points.at(0), QPointF(20, 20));
    QVERIFY(model.undo()); // undo update
    QCOMPARE(model.itemAt(second).text, QStringLiteral("第一行\n第二行"));
    QVERIFY(model.redo());
    QVERIFY(model.redo());
    QCOMPARE(model.itemAt(second).points.at(0), QPointF(80, 90));
    QVERIFY(model.hitTestTextIndex(QPointF(30, 30)) != second); // moved text no longer there

    // Batch erase -> a single undo restores every removed object.
    CaptureModel batch;
    batch.addPenStroke({QPointF(10, 20), QPointF(100, 20)}, QColor("#FFFFFF"), 6);
    batch.addPenStroke({QPointF(10, 40), QPointF(100, 40)}, QColor("#FFFFFF"), 6);
    batch.addPenStroke({QPointF(10, 60), QPointF(100, 60)}, QColor("#FFFFFF"), 6);
    QCOMPARE(batch.count(), 3);
    batch.beginBatch();
    QCOMPARE(batch.eraseAt(QPointF(50, 20)), 1);
    QCOMPARE(batch.eraseAlong(QPointF(50, 35), QPointF(50, 65)), 2);
    QCOMPARE(batch.count(), 0);
    batch.endBatch();
    QVERIFY(batch.canUndo());
    QVERIFY(batch.undo());
    QCOMPARE(batch.count(), 3);

    // cancelBatch restores items without altering history.
    CaptureModel cancel;
    cancel.addText(QPointF(10, 10), QStringLiteral("keep"), QColor("#FFFFFF"), 20);
    cancel.beginBatch();
    QCOMPARE(cancel.eraseAt(QPointF(15, 15)), 1);
    QCOMPARE(cancel.count(), 0);
    cancel.cancelBatch();
    QCOMPARE(cancel.count(), 1);
    QCOMPARE(cancel.itemAt(0).text, QStringLiteral("keep"));
}

void TestCore::captureEscapeLayering()
{
    using namespace CaptureEscape;
    LayerState s;
    QCOMPARE(resolve(s), Action::None);

    s.textEditing = true;
    QCOMPARE(resolve(s), Action::CancelTextEdit);
    s.textEditing = false;
    s.dragging = true;
    QCOMPARE(resolve(s), Action::CancelDrag);
    s.dragging = false;
    s.popoverOpen = true;
    QCOMPARE(resolve(s), Action::ClosePopover);
    s.popoverOpen = false;

    s.state = QStringLiteral("selecting");
    s.hasSelection = true;
    QCOMPARE(resolve(s), Action::CloseOverlay);
    s.hasSelection = false;
    QCOMPARE(resolve(s), Action::CloseOverlay);

    s.state = QStringLiteral("recording");
    QCOMPARE(resolve(s), Action::DiscardRecording);
    s.state = QStringLiteral("countdown");
    QCOMPARE(resolve(s), Action::CancelCountdown);
    s.state = QStringLiteral("ocrRunning");
    QCOMPARE(resolve(s), Action::CancelOcr);
    s.state = QStringLiteral("ocrResult");
    QCOMPARE(resolve(s), Action::CloseOcrResult);
    s.state = QStringLiteral("editing");
    s.toolActive = true;
    QCOMPARE(resolve(s), Action::ExitTool);
    s.toolActive = false;
    QCOMPARE(resolve(s), Action::DiscardEditing);
}

void TestCore::recordingRecoveryOrphans()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.path();

    const auto box = [](const char *type, const QByteArray &payload) {
        QByteArray b;
        const quint32 size = static_cast<quint32>(payload.size() + 8);
        b.append(static_cast<char>((size >> 24) & 0xFF));
        b.append(static_cast<char>((size >> 16) & 0xFF));
        b.append(static_cast<char>((size >> 8) & 0xFF));
        b.append(static_cast<char>(size & 0xFF));
        b.append(type, 4);
        b.append(payload);
        return b;
    };
    const QByteArray ftyp = box("ftyp", QByteArray("isom\x00\x00\x02\x00", 8));
    const QByteArray moov = box("moov", QByteArray(64, '\0'));
    const QByteArray mdat = box("mdat", QByteArray(64, 'x'));
    const auto writeBytes = [](const QString &path, const QByteArray &data) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        return f.write(data) == data.size();
    };

    // Fragmented-MP4 leftover (ftyp + moov + fragments) -> recovered.
    const QString partA = root + QStringLiteral("/Tender_Recording_a.mp4.part.mp4");
    QVERIFY(writeBytes(partA, ftyp + moov + mdat));
    // Legacy non-fragmented leftover (no moov) -> left untouched.
    const QString partB = root + QStringLiteral("/Tender_Recording_b.mp4.part.mp4");
    QVERIFY(writeBytes(partB, ftyp + mdat));
    // Recovery target name already taken -> unique name.
    const QString finalC = root + QStringLiteral("/Tender_Recording_c.mp4");
    QVERIFY(writeBytes(finalC, QByteArray("existing")));
    const QString partC = root + QStringLiteral("/Tender_Recording_c.mp4.part.mp4");
    QVERIFY(writeBytes(partC, ftyp + moov + mdat));
    // Active writer holds the file (share mode 0) -> skipped.
    const QString partD = root + QStringLiteral("/Tender_Recording_d.mp4.part.mp4");
    QVERIFY(writeBytes(partD, ftyp + moov + mdat));
    HANDLE lock = CreateFileW(partD.toStdWString().c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(lock != INVALID_HANDLE_VALUE);

    const RecordingRecovery::Result res = RecordingRecovery::recoverInDirectory(root);

    QVERIFY2(res.recovered.contains(root + QStringLiteral("/Tender_Recording_a.mp4")),
             qPrintable(res.recovered.join(QLatin1Char(','))));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/Tender_Recording_a.mp4")));
    QVERIFY(!QFileInfo::exists(partA));

    QVERIFY(res.unrecoverable.contains(partB));
    QVERIFY(QFileInfo::exists(partB));

    QVERIFY2(res.recovered.contains(root + QStringLiteral("/Tender_Recording_c_2.mp4")),
             qPrintable(res.recovered.join(QLatin1Char(','))));
    QCOMPARE(QFileInfo(finalC).size(), qint64(8));

    QVERIFY(res.skipped.contains(partD));
    QVERIFY(QFileInfo::exists(partD));
    CloseHandle(lock);

    // Once the lock is gone the previously skipped part is recovered; the
    // moov-less legacy leftover is still left untouched.
    const RecordingRecovery::Result again = RecordingRecovery::recoverInDirectory(root);
    QVERIFY(again.recovered.contains(root + QStringLiteral("/Tender_Recording_d.mp4")));
    QVERIFY(again.unrecoverable.contains(partB));
    QVERIFY(!QFileInfo::exists(partD));
    QVERIFY(!RecordingRecovery::hasMoovInitSegment(partB));
    QVERIFY(RecordingRecovery::hasMoovInitSegment(root + QStringLiteral("/Tender_Recording_a.mp4")));
    QVERIFY(RecordingRecovery::recoverInDirectory(root).recovered.isEmpty());
}

void TestCore::scrollCaptureStitchAndBands()
{
    const int W = 320;
    const int VIEW = 300;
    // Deterministic non-periodic tall "document" (row colour + bright blocks).
    QImage doc(W, 1600, QImage::Format_RGB32);
    for (int y = 0; y < doc.height(); ++y) {
        quint32 s = static_cast<quint32>(y) * 2654435761u + 17u;
        auto next = [&s]() {
            s = s * 1664525u + 1013904223u;
            return (s >> 16) & 0xFF;
        };
        const QRgb base = qRgb(40 + next() / 3, 40 + next() / 3, 40 + next() / 3);
        for (int x = 0; x < W; ++x)
            doc.setPixel(x, y, base);
        const int blocks = 2 + static_cast<int>(next() % 3);
        for (int k = 0; k < blocks; ++k) {
            const int x0 = static_cast<int>(next() % (W - 40));
            const int len = 8 + static_cast<int>(next() % 30);
            const QRgb fg = qRgb(150 + next() % 100, 150 + next() % 100, 150 + next() % 100);
            for (int x = x0; x < x0 + len && x < W; ++x)
                doc.setPixel(x, y, fg);
        }
    }
    auto frameAt = [&doc](int offset) { return doc.copy(0, offset, W, VIEW); };

    ScrollCapture sc(10, 8000);
    QVERIFY(sc.start(frameAt(0)));
    QCOMPARE(sc.frameCount(), 1);
    QCOMPARE(sc.addFrame(frameAt(0)).status, ScrollCapture::StepStatus::Unchanged);
    {
        const auto step = sc.addFrame(frameAt(130));
        QCOMPARE(step.status, ScrollCapture::StepStatus::Appended);
        QCOMPARE(step.shift, 130);
    }
    {
        const auto step = sc.addFrame(frameAt(260));
        QCOMPARE(step.status, ScrollCapture::StepStatus::Appended);
        QCOMPARE(step.shift, 130);
    }
    {
        const auto step = sc.addFrame(frameAt(410));
        QCOMPARE(step.status, ScrollCapture::StepStatus::Appended);
        QCOMPARE(step.shift, 150);
    }
    QCOMPARE(sc.frameCount(), 4);
    QCOMPARE(sc.totalHeight(), 410 + VIEW);
    QVERIFY(sc.result() == doc.copy(0, 0, W, 410 + VIEW));
    QCOMPARE(sc.addFrame(frameAt(1200)).status, ScrollCapture::StepStatus::NoOverlap);

    // Frame-count and height limits stop before appending.
    {
        ScrollCapture limitedFrames(2, 8000);
        QVERIFY(limitedFrames.start(frameAt(0)));
        QCOMPARE(limitedFrames.addFrame(frameAt(130)).status,
                 ScrollCapture::StepStatus::Appended);
        QCOMPARE(limitedFrames.addFrame(frameAt(260)).status,
                 ScrollCapture::StepStatus::LimitReached);
    }
    {
        ScrollCapture limitedHeight(10, VIEW + 100);
        QVERIFY(limitedHeight.start(frameAt(0)));
        QCOMPARE(limitedHeight.addFrame(frameAt(130)).status,
                 ScrollCapture::StepStatus::LimitReached);
    }

    // Sticky header + footer bands: matching ignores fixed rows, the footer is
    // trimmed from the base frame, and the stitched result equals header + doc.
    auto bandFrame = [&doc](int offset, int header, int footer) {
        QImage f(W, VIEW, QImage::Format_RGB32);
        f.fill(QColor(0, 0, 0));
        for (int y = 0; y < header; ++y)
            for (int x = 0; x < W; ++x)
                f.setPixel(x, y, qRgb(200, 200, 200));
        const int content = VIEW - header - footer;
        for (int y = 0; y < content; ++y)
            std::memcpy(f.scanLine(header + y), doc.constScanLine(offset + y),
                        static_cast<size_t>(W) * 4);
        for (int y = VIEW - footer; y < VIEW; ++y)
            for (int x = 0; x < W; ++x)
                f.setPixel(x, y, qRgb(90, 90, 90));
        return f;
    };
    {
        const int header = 50;
        const int footer = 30;
        const int content = VIEW - header - footer;
        ScrollCapture banded(10, 8000);
        QVERIFY(banded.start(bandFrame(0, header, footer)));
        const auto s1 = banded.addFrame(bandFrame(140, header, footer));
        QCOMPARE(s1.status, ScrollCapture::StepStatus::Appended);
        QCOMPARE(s1.shift, 140);
        const auto s2 = banded.addFrame(bandFrame(280, header, footer));
        QCOMPARE(s2.status, ScrollCapture::StepStatus::Appended);
        QCOMPARE(s2.shift, 140);
        QCOMPARE(banded.totalHeight(), header + 280 + content);
        QImage expected(W, header + 280 + content, QImage::Format_RGB32);
        for (int y = 0; y < header; ++y)
            for (int x = 0; x < W; ++x)
                expected.setPixel(x, y, qRgb(200, 200, 200));
        for (int y = 0; y < 280 + content; ++y)
            std::memcpy(expected.scanLine(header + y), doc.constScanLine(y),
                        static_cast<size_t>(W) * 4);
        QVERIFY(banded.result() == expected);
    }

    // Small animated patch inside the overlap does not break shift detection;
    // a small patch on an unchanged frame still counts as the same frame.
    {
        QImage a = frameAt(0);
        QImage b = frameAt(130);
        for (int y = 150; y < 166; ++y)
            for (int x = 100; x < 116; ++x)
                b.setPixel(x, y, qRgb(255, 0, 255));
        QCOMPARE(ScrollCapture::detectShift(a, b).shift, 130);
    }
    {
        QImage a = frameAt(0);
        QImage b = frameAt(0);
        for (int y = 50; y < 66; ++y)
            for (int x = 100; x < 116; ++x)
                b.setPixel(x, y, qRgb(255, 0, 255));
        QVERIFY(ScrollCapture::framesSimilar(a, b));
    }
}

void TestCore::nearbyCryptoPrimitives()
{
    using C = NearbyCrypto;
    // SHA-256 known vector ("abc").
    QCOMPARE(C::sha256(QByteArrayLiteral("abc")).toHex(),
             QByteArrayLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    // Streaming hash matches one-shot.
    C::Sha256 stream;
    QVERIFY(stream.isValid());
    stream.update(QByteArrayLiteral("a"));
    stream.update(QByteArrayLiteral("bc"));
    QCOMPARE(stream.finish().toHex(), C::sha256(QByteArrayLiteral("abc")).toHex());
    // RFC 5869 HKDF-SHA256 test case 1.
    const QByteArray ikm(22, '\x0b');
    const QByteArray salt = QByteArray::fromHex("000102030405060708090a0b0c");
    const QByteArray info = QByteArray::fromHex("f0f1f2f3f4f5f6f7f8f9");
    const QByteArray okm = C::hkdfSha256(ikm, salt, info, 42);
    QCOMPARE(okm.toHex(), QByteArrayLiteral("3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865"));
    // HMAC-SHA256 RFC 4231 case 2.
    QCOMPARE(C::hmacSha256(QByteArrayLiteral("Jefe"), QByteArrayLiteral("what do ya want for nothing?")).toHex(),
             QByteArrayLiteral("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
    // Random + tokens.
    const QByteArray r1 = C::randomBytes(32);
    const QByteArray r2 = C::randomBytes(32);
    QCOMPARE(r1.size(), 32);
    QVERIFY(r1 != r2);
    const QString token = C::generateToken(6);
    QCOMPARE(token.size(), 6);
    QVERIFY(NearbyProtocol::isValidToken(token));
    QVERIFY(token != C::generateToken(6));
    // Crockford Base32 round trip and aliases.
    const QByteArray data = C::randomBytes(20);
    const QString encoded = C::base32Encode(data);
    bool ok = false;
    QCOMPARE(C::base32Decode(encoded, &ok), data);
    QVERIFY(ok);
    QCOMPARE(C::base32Decode(QStringLiteral("I1LlOo"), &ok), QByteArray::fromHex("084210"));
    QVERIFY(ok);
    C::base32Decode(QStringLiteral("UUUU"), &ok);
    QVERIFY(!ok);
    // ECDSA P-256 sign/verify.
    C::KeyPair identity;
    QString error;
    QVERIFY(C::generateEcdsaP256(&identity, &error));
    QVERIFY(identity.isValid());
    const QByteArray message = QByteArrayLiteral("hello nearby");
    const QByteArray signature = C::ecdsaSign(identity.privateBlob, message, &error);
    QVERIFY(!signature.isEmpty());
    QVERIFY(C::ecdsaVerify(identity.publicBlob, message, signature));
    QVERIFY(!C::ecdsaVerify(identity.publicBlob, message + "x", signature));
    QByteArray tampered = signature;
    tampered[0] = char(tampered[0] ^ 0x55);
    QVERIFY(!C::ecdsaVerify(identity.publicBlob, message, tampered));
    // ECDH P-256 both sides derive the same secret.
    C::KeyPair a;
    C::KeyPair b;
    QVERIFY(C::generateEcdhP256(&a, &error));
    QVERIFY(C::generateEcdhP256(&b, &error));
    const QByteArray sharedAb = C::ecdhDerive(a.privateBlob, b.publicBlob, &error);
    const QByteArray sharedBa = C::ecdhDerive(b.privateBlob, a.publicBlob, &error);
    QVERIFY(!sharedAb.isEmpty());
    QCOMPARE(sharedAb, sharedBa);
    // AES-256-GCM round trip and tamper rejection.
    const QByteArray key = C::randomBytes(32);
    const QByteArray nonce = C::randomBytes(12);
    const QByteArray plain = QByteArrayLiteral("secret payload 0123456789");
    const QByteArray aad = QByteArrayLiteral("aad");
    bool encOk = false;
    const QByteArray cipher = C::aesGcmEncrypt(key, nonce, plain, aad, &encOk, &error);
    QVERIFY(encOk);
    QCOMPARE(cipher.size(), plain.size() + 16);
    bool decOk = false;
    QCOMPARE(C::aesGcmDecrypt(key, nonce, cipher, aad, &decOk, &error), plain);
    QVERIFY(decOk);
    QByteArray badCipher = cipher;
    badCipher[0] = char(badCipher[0] ^ 0x01);
    C::aesGcmDecrypt(key, nonce, badCipher, aad, &decOk, &error);
    QVERIFY(!decOk);
    C::aesGcmDecrypt(key, C::randomBytes(12), cipher, aad, &decOk, &error);
    QVERIFY(!decOk);
    C::aesGcmDecrypt(key, nonce, cipher, QByteArrayLiteral("other"), &decOk, &error);
    QVERIFY(!decOk);
    C::aesGcmDecrypt(C::randomBytes(32), nonce, cipher, aad, &decOk, &error);
    QVERIFY(!decOk);
    // Empty plaintext still authenticates.
    const QByteArray emptyCipher = C::aesGcmEncrypt(key, nonce, QByteArray(), QByteArray(), &encOk, &error);
    QVERIFY(encOk);
    QCOMPARE(emptyCipher.size(), 16);
    QVERIFY(C::aesGcmDecrypt(key, nonce, emptyCipher, QByteArray(), &decOk, &error).isEmpty());
    QVERIFY(decOk);
    // DPAPI round trip.
    const QByteArray protectedBlob = C::protectData(identity.privateBlob, &error);
    QVERIFY(!protectedBlob.isEmpty());
    QCOMPARE(C::unprotectData(protectedBlob, &error), identity.privateBlob);
    QByteArray badProtected = protectedBlob;
    badProtected[badProtected.size() / 2] = char(badProtected[badProtected.size() / 2] ^ 0x7F);
    QVERIFY(C::unprotectData(badProtected, &error).isEmpty());
}

void TestCore::nearbyProtocolFramesAndNames()
{
    using namespace NearbyProtocol;
    // SSID / passphrase derivation.
    const QString token = NearbyCrypto::generateToken();
    const QString ssid = makeSsid(token);
    QVERIFY(ssid.startsWith(QStringLiteral("Tender-")));
    QCOMPARE(tokenFromSsid(ssid), token);
    QVERIFY(tokenFromSsid(QStringLiteral("Other-123456")).isEmpty());
    QVERIFY(tokenFromSsid(QStringLiteral("Tender-12345O")).isEmpty()); // O not in Crockford
    const QString pass = deriveHotspotPassphrase(token);
    QCOMPARE(pass.size(), 16);
    QVERIFY(pass.startsWith(QLatin1Char('T')));
    QCOMPARE(deriveHotspotPassphrase(token), pass);
    QVERIFY(deriveHotspotPassphrase(NearbyCrypto::generateToken()) != pass);
    for (const QChar ch : pass)
        QVERIFY(ch.unicode() >= 0x21 && ch.unicode() <= 0x7E);
    // Plain frame round trip + rejects.
    QJsonObject hello;
    hello.insert(QStringLiteral("v"), 1);
    hello.insert(QStringLiteral("name"), QStringLiteral("测试"));
    const QByteArray plainFrame = encodePlainFrame(hello);
    QJsonObject decoded;
    QString error;
    QVERIFY(decodePlainFrame(plainFrame, &decoded, &error));
    QCOMPARE(decoded.value(QStringLiteral("name")).toString(), QStringLiteral("测试"));
    QVERIFY(!decodePlainFrame(plainFrame.left(plainFrame.size() - 1), &decoded, &error));
    QVERIFY(!decodePlainFrame(QByteArrayLiteral("\xFF\xFF\xFF\xFF"), &decoded, &error));
    // Inner JSON + DATA frames.
    const QByteArray jsonInner = encodeJsonInner(hello);
    QVERIFY(jsonInner.startsWith(char(MessageType::Json)));
    Frame frame;
    QVERIFY(decodeInner(jsonInner, &frame, &error));
    QCOMPARE(frame.type, MessageType::Json);
    QJsonObject parsed;
    QVERIFY(decodeJsonInner(frame.body, &parsed, &error));
    QCOMPARE(parsed.value(QStringLiteral("v")).toInt(), 1);
    const QByteArray payload = NearbyCrypto::randomBytes(1024 * 64);
    const quint64 bigOffset = 4ULL * 1024 * 1024 * 1024 + 12345;
    const QByteArray dataInner = encodeDataInner(7, bigOffset, payload);
    QVERIFY(decodeInner(dataInner, &frame, &error));
    QCOMPARE(frame.type, MessageType::Data);
    QCOMPARE(frame.fileId, quint64(7));
    QCOMPARE(frame.offset, bigOffset);
    QCOMPARE(frame.body, payload);
    QVERIFY(!decodeInner(dataInner.left(dataInner.size() - 1), &frame, &error));
    QVERIFY(!decodeInner(QByteArrayLiteral("\x7F"), &frame, &error));
    QVERIFY(!decodeInner(QByteArray(), &frame, &error));
    QByteArray truncated = dataInner.left(10);
    QVERIFY(!decodeInner(truncated, &frame, &error));
    QVERIFY(encodeDataInner(1, 0, QByteArray(int(kMaxChunkBytes) + 1, 'x')).isEmpty());
    QVERIFY(encodeJsonInner(QJsonObject{{QStringLiteral("big"), QString(70000, 'a')}}).isEmpty());
    // Nonce / AAD helpers.
    QCOMPARE(nonceForCounter(0).size(), 12);
    QVERIFY(nonceForCounter(0) != nonceForCounter(1));
    QVERIFY(frameAad(true) != frameAad(false));
    // Filename sanitize.
    QCOMPARE(sanitizeFileName(QStringLiteral("报告 v2.docx")), QStringLiteral("报告 v2.docx"));
    QCOMPARE(sanitizeFileName(QStringLiteral("dir/file.txt")), QStringLiteral("file.txt"));
    QCOMPARE(sanitizeFileName(QStringLiteral("C:\\dir\\file.txt")), QStringLiteral("file.txt"));
    QVERIFY(sanitizeFileName(QStringLiteral("..")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral(".")).isEmpty());
    QVERIFY(sanitizeFileName(QString()).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("trailing.")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("trailing ")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("a:b.txt")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("a*b?.txt")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("a<b>c|d\"e.txt")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("bad\nname.txt")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("CON")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("con.txt")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("NUL")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("COM1")).isEmpty());
    QVERIFY(sanitizeFileName(QStringLiteral("lpt9.log")).isEmpty());
    QVERIFY(!sanitizeFileName(QStringLiteral("CONSOLE.txt")).isEmpty());
    QVERIFY(sanitizeFileName(QString(256, QLatin1Char('a'))).isEmpty());
    QCOMPARE(sanitizeFileName(QString(255, QLatin1Char('a'))).size(), 255);
    // keepBothName + part names + resume math.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeTestFile(dir.filePath(QStringLiteral("a.txt")), QByteArrayLiteral("x")));
    QCOMPARE(keepBothName(dir.path(), QStringLiteral("a.txt")), QStringLiteral("a (2).txt"));
    QVERIFY(writeTestFile(dir.filePath(QStringLiteral("a (2).txt")), QByteArrayLiteral("x")));
    QCOMPARE(keepBothName(dir.path(), QStringLiteral("a.txt")), QStringLiteral("a (3).txt"));
    QCOMPARE(keepBothName(dir.path(), QStringLiteral("b.txt")), QStringLiteral("b.txt"));
    QVERIFY(partFileName(QStringLiteral("a.txt")).startsWith(QLatin1Char('.')));
    QVERIFY(partFileName(QStringLiteral("a.txt")).endsWith(QStringLiteral(".tender-part")));
    QVERIFY(partFileName(QString(255, QLatin1Char('a'))).size() <= 255);
    QCOMPARE(resolveResumeOffset(100, 1000), quint64(100));
    QCOMPARE(resolveResumeOffset(1000, 1000), quint64(1000));
    QCOMPARE(resolveResumeOffset(1001, 1000), quint64(0));
    // ChunkWindow flow control.
    {
        ChunkWindow window(10u * 1024 * 1024, 0, 4u * 1024 * 1024, 2, 3, 30000);
        auto first = window.takeSendable(0);
        QCOMPARE(first.size(), 2);
        QCOMPARE(first[0].offset, quint64(0));
        QCOMPARE(first[0].length, quint32(4u * 1024 * 1024));
        QCOMPARE(first[1].offset, quint64(4u * 1024 * 1024));
        QCOMPARE(window.inFlight(), 2);
        QVERIFY(!window.done());
        // Duplicate ACK is harmless, ACK beyond sent is a protocol error.
        QVERIFY(window.applyAck(0));
        QVERIFY(!window.applyAck(8u * 1024 * 1024 + 1));
        QVERIFY(window.applyAck(4u * 1024 * 1024, 10));
        QCOMPARE(window.inFlight(), 1);
        auto more = window.takeSendable(20);
        QCOMPARE(more.size(), 1);
        QCOMPARE(more[0].offset, quint64(8u * 1024 * 1024));
        QCOMPARE(more[0].length, quint32(2u * 1024 * 1024));
        QCOMPARE(window.sentOffset(), quint64(10u * 1024 * 1024));
        QVERIFY(window.applyAck(10u * 1024 * 1024, 30));
        QVERIFY(window.done());
        QCOMPARE(window.inFlight(), 0);
    }
    {
        // Ack timeout -> retransmit -> fatal after retries.
        ChunkWindow window(1024, 0, 512, 1, 2, 1000);
        QCOMPARE(window.takeSendable(0).size(), 1);
        QVERIFY(window.pollTimeouts(500).isEmpty());
        bool fatal = false;
        auto retry1 = window.pollTimeouts(1000, &fatal);
        QCOMPARE(retry1.size(), 1);
        QVERIFY(!fatal);
        auto retry2 = window.pollTimeouts(2000, &fatal);
        QCOMPARE(retry2.size(), 1);
        QVERIFY(!fatal);
        window.pollTimeouts(3000, &fatal);
        QVERIFY(fatal);
        // Partial ACK slides a chunk.
        ChunkWindow slide(2048, 0, 1024, 1, 2, 1000);
        slide.takeSendable(0);
        QVERIFY(slide.applyAck(512, 10));
        QCOMPARE(slide.ackOffset(), quint64(512));
        QCOMPARE(slide.inFlight(), 1);
    }
    {
        // 64-bit offsets and zero-size files.
        const quint64 fourGiB = 4ULL * 1024 * 1024 * 1024;
        ChunkWindow window(fourGiB + 4096, fourGiB + 5, 1024 * 1024, 4);
        QVERIFY(!window.done());
        auto chunks = window.takeSendable(0);
        QCOMPARE(chunks[0].offset, fourGiB + 5);
        QCOMPARE(chunks[0].length, quint32(4091));
        ChunkWindow empty(0, 0, 1024, 4);
        QVERIFY(empty.done());
    }
    // Session phase transitions.
    QVERIFY(canTransition(SessionPhase::Idle, SessionPhase::Handshaking));
    QVERIFY(!canTransition(SessionPhase::Idle, SessionPhase::Transferring));
    QVERIFY(canTransition(SessionPhase::Handshaking, SessionPhase::SasPending));
    QVERIFY(canTransition(SessionPhase::SasPending, SessionPhase::Transferring));
    QVERIFY(canTransition(SessionPhase::Transferring, SessionPhase::Completing));
    QVERIFY(canTransition(SessionPhase::Completing, SessionPhase::Done));
    QVERIFY(canTransition(SessionPhase::Done, SessionPhase::Idle));
    QVERIFY(!canTransition(SessionPhase::Done, SessionPhase::Transferring));
    QCOMPARE(phaseName(SessionPhase::SasPending), QStringLiteral("sas"));
}

void TestCore::nearbyStoreIdentityTrustAndPersistence()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    NearbyStore store(dir.path());
    QString warning;
    QVERIFY(store.load(&warning));
    QVERIFY(store.identity().valid());
    QCOMPARE(store.deviceId().size(), 12);
    QVERIFY(QFileInfo::exists(store.storePath()));
    const QString firstDeviceId = store.deviceId();
    const QByteArray publicKey = store.publicKeyBlob();
    QVERIFY(!publicKey.isEmpty());
    // Private key unprotects and signs for the stored public key.
    QString error;
    const QByteArray privateKey = store.privateKeyBlob(&error);
    QVERIFY(!privateKey.isEmpty());
    const QByteArray signature = NearbyCrypto::ecdsaSign(privateKey, QByteArrayLiteral("m"), &error);
    QVERIFY(!signature.isEmpty());
    QVERIFY(NearbyCrypto::ecdsaVerify(publicKey, QByteArrayLiteral("m"), signature));
    // Reload keeps identity.
    NearbyStore reloaded(dir.path());
    QVERIFY(reloaded.load(&warning));
    QCOMPARE(reloaded.deviceId(), firstDeviceId);
    // Trust/forget + dedupe.
    QVERIFY(!store.isTrusted(QStringLiteral("PEER00000001")));
    QVERIFY(store.trustPeer(QStringLiteral("PEER00000001"), QStringLiteral("PC-B"), publicKey));
    QVERIFY(store.isTrusted(QStringLiteral("PEER00000001")));
    QVERIFY(store.isTrusted(QStringLiteral("PEER00000001"), publicKey));
    QVERIFY(!store.isTrusted(QStringLiteral("PEER00000001"), QByteArrayLiteral("different-key")));
    QVERIFY(!store.trustPeer(QStringLiteral("PEER00000001"), QStringLiteral("PC-B"), publicKey));
    QCOMPARE(store.trustedPeers().size(), 1);
    QVERIFY(store.trustPeer(QStringLiteral("PEER00000001"), QStringLiteral("PC-B renamed"), publicKey));
    QCOMPARE(store.trustedPeers().size(), 1);
    QCOMPARE(store.trustedPeers().first().name, QStringLiteral("PC-B renamed"));
    store.setName(QStringLiteral("My Laptop"));
    QVERIFY(store.save(&error));
    // Unknown fields survive a round trip.
    {
        QJsonObject root;
        QFile in(store.storePath());
        QVERIFY(in.open(QIODevice::ReadOnly));
        root = QJsonDocument::fromJson(in.readAll()).object();
        in.close();
        root.insert(QStringLiteral("futureField"), 42);
        QJsonArray peers = root.value(QStringLiteral("trustedPeers")).toArray();
        QJsonObject peer = peers.at(0).toObject();
        peer.insert(QStringLiteral("note"), QStringLiteral("keep me"));
        peers.replace(0, peer);
        root.insert(QStringLiteral("trustedPeers"), peers);
        QFile out(store.storePath());
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
        out.write(QJsonDocument(root).toJson());
    }
    NearbyStore roundTrip(dir.path());
    QVERIFY(roundTrip.load(&warning));
    QCOMPARE(roundTrip.deviceId(), firstDeviceId);
    QCOMPARE(roundTrip.name(), QStringLiteral("My Laptop"));
    QCOMPARE(roundTrip.trustedPeers().size(), 1);
    QCOMPARE(roundTrip.trustedPeers().first().extra.value(QStringLiteral("note")).toString(),
             QStringLiteral("keep me"));
    QVERIFY(roundTrip.trustPeer(QStringLiteral("PEER00000002"), QStringLiteral("PC-C"), publicKey));
    QVERIFY(roundTrip.save(&error));
    {
        QFile in(roundTrip.storePath());
        QVERIFY(in.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("futureField")).toInt(), 42);
    }
    QVERIFY(roundTrip.forgetPeer(QStringLiteral("PEER00000001")));
    QCOMPARE(roundTrip.trustedPeers().size(), 1);
    QVERIFY(!roundTrip.forgetPeer(QStringLiteral("NOPE")));
    // Hotspot backup file.
    NearbyHotspotBackup backup;
    QVERIFY(!roundTrip.hasActiveHotspotBackup());
    backup.active = true;
    backup.wasOn = false;
    backup.ssid = QStringLiteral("🐠 My Hotspot 中文");
    backup.passphrase = QStringLiteral("secret-pass");
    QVERIFY(roundTrip.saveHotspotBackup(backup, &error));
    QVERIFY(roundTrip.hasActiveHotspotBackup());
    NearbyHotspotBackup loaded;
    QVERIFY(roundTrip.loadHotspotBackup(&loaded));
    QCOMPARE(loaded.ssid, backup.ssid);
    QCOMPARE(loaded.passphrase, backup.passphrase);
    QVERIFY(loaded.active);
    QVERIFY(roundTrip.clearHotspotBackup());
    QVERIFY(!roundTrip.hasActiveHotspotBackup());
    // Corrupt store is backed up and regenerated.
    {
        QFile f(roundTrip.storePath());
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{not json");
    }
    NearbyStore corrupt(dir.path());
    QString corruptWarning;
    QVERIFY(corrupt.load(&corruptWarning));
    QVERIFY(!corruptWarning.isEmpty());
    QVERIFY(corrupt.identity().valid());
    QVERIFY(corrupt.deviceId() != firstDeviceId);
    const QStringList backups = QDir(dir.path()).entryList(
        QStringList{QStringLiteral("nearby.json.bak-*")}, QDir::Files);
    QVERIFY(!backups.isEmpty());
}

void TestCore::nearbyTransportHandshakeAndLoopback()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    NearbyStore storeA(QDir(dir.path()).filePath(QStringLiteral("a")));
    NearbyStore storeB(QDir(dir.path()).filePath(QStringLiteral("b")));
    QVERIFY(storeA.load());
    QVERIFY(storeB.load());
    QVERIFY(storeA.deviceId() != storeB.deviceId());

    QString error;
    NearbyCrypto::KeyPair eph;
    QVERIFY(NearbyCrypto::generateEcdhP256(&eph, &error));
    const QByteArray nonce = NearbyCrypto::randomBytes(16);
    const QJsonObject hello = NearbyTransport::makeHello(storeA, eph.publicBlob, nonce, true, true);
    QVERIFY(!hello.isEmpty());
    QByteArray identityPub;
    QVERIFY(NearbyTransport::verifyHello(hello, &identityPub, &error));
    QCOMPARE(identityPub, storeA.publicKeyBlob());
    QJsonObject tampered = hello;
    tampered.insert(QStringLiteral("name"), QStringLiteral("evil"));
    QVERIFY(!NearbyTransport::verifyHello(tampered, &identityPub, &error));
    tampered = hello;
    tampered.insert(QStringLiteral("deviceId"), QStringLiteral("AAAAAAAAAAAA"));
    QVERIFY(!NearbyTransport::verifyHello(tampered, &identityPub, &error));

    // Key derivation is symmetric and SAS is 6 digits.
    const QByteArray shared = NearbyCrypto::randomBytes(32);
    const QByteArray ephA = NearbyCrypto::randomBytes(72);
    const QByteArray ephB = NearbyCrypto::randomBytes(72);
    const QByteArray nA = NearbyCrypto::randomBytes(16);
    const QByteArray nB = NearbyCrypto::randomBytes(16);
    QByteArray keyC2S1, keyS2C1, keyC2S2, keyS2C2;
    QString sas1, sas2;
    QVERIFY(NearbyTransport::deriveKeys(shared, ephA, ephB, nA, nB, &keyC2S1, &keyS2C1, &sas1));
    QVERIFY(NearbyTransport::deriveKeys(shared, ephB, ephA, nB, nA, &keyC2S2, &keyS2C2, &sas2));
    QCOMPARE(keyC2S1, keyC2S2);
    QCOMPARE(keyS2C1, keyS2C2);
    QVERIFY(keyC2S1 != keyS2C1);
    QCOMPARE(keyC2S1.size(), 32);
    QCOMPARE(keyS2C1.size(), 32);
    QCOMPARE(sas1, sas2);
    QCOMPARE(sas1.size(), 6);
    bool sasDigits = true;
    for (const QChar ch : sas1)
        sasDigits = sasDigits && ch.isDigit();
    QVERIFY(sasDigits);

    // Loopback transfer (no Wi-Fi): normal + interrupt/resume.
    const QString loopDir = QDir(dir.path()).filePath(QStringLiteral("loop1"));
    const quint64 size = 2ULL * 1024 * 1024 + 777;
    const NearbyLoopbackResult normal = NearbyTransport::runLoopbackTest(loopDir, size, false);
    QVERIFY2(normal.ok, qPrintable(normal.error));
    QCOMPARE(normal.fileSize, size);
    QCOMPARE(normal.sha256.size(), 64);
    QCOMPARE(normal.resumedFrom, quint64(0));
    QVERIFY(QFileInfo::exists(normal.destPath));
    QCOMPARE(quint64(QFileInfo(normal.destPath).size()), size);
    QVERIFY(QDir(QDir(loopDir).filePath(QStringLiteral("received")))
                .entryList(QDir::Files | QDir::Hidden).size() == 1);

    const QString resumeDir = QDir(dir.path()).filePath(QStringLiteral("loop2"));
    const quint64 resumeSize = 5ULL * 1024 * 1024 + 321;
    const NearbyLoopbackResult resumed = NearbyTransport::runLoopbackTest(resumeDir, resumeSize, true);
    QVERIFY2(resumed.ok, qPrintable(resumed.error));
    QVERIFY(resumed.resumedFrom > 0);
    QVERIFY(resumed.resumedFrom < resumeSize);
    QVERIFY(resumed.bytesOnWire < resumeSize);
    QCOMPARE(resumed.sha256.size(), 64);
    QVERIFY(QFileInfo::exists(resumed.destPath));
    QCOMPARE(quint64(QFileInfo(resumed.destPath).size()), resumeSize);
    const QStringList residual = QDir(QDir(resumeDir).filePath(QStringLiteral("received")))
                                     .entryList(QDir::Files | QDir::Hidden);
    QCOMPARE(residual.size(), 1);
    QVERIFY(!residual.first().contains(QStringLiteral(".tender-part")));

    // Zero-byte file loopback.
    const QString emptyDir = QDir(dir.path()).filePath(QStringLiteral("loop3"));
    const NearbyLoopbackResult empty = NearbyTransport::runLoopbackTest(emptyDir, 0, false);
    QVERIFY2(empty.ok, qPrintable(empty.error));
    QCOMPARE(quint64(QFileInfo(empty.destPath).size()), quint64(0));
}

void TestCore::nearbyTransportRejectConflictAndMultiFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    auto makeData = [](quint64 size, quint32 seed) {
        QByteArray data(int(size), Qt::Uninitialized);
        quint32 state = seed;
        for (int i = 0; i < data.size(); ++i) {
            state = state * 1664525u + 1013904223u;
            data[i] = char(state >> 24);
        }
        return data;
    };
    const QByteArray content1 = makeData(1536 * 1024 + 33, 0x1111u);
    const QString file1 = QDir(dir.path()).filePath(QStringLiteral("f1.bin"));
    const QString file2 = QDir(dir.path()).filePath(QStringLiteral("f2-empty.bin"));
    const QString file3 = QDir(dir.path()).filePath(QStringLiteral("f3-中文.bin"));
    QVERIFY(writeTestFile(file1, content1));
    QVERIFY(writeTestFile(file2, QByteArray()));
    QVERIFY(writeTestFile(file3, makeData(4096, 0x2222u)));

    NearbyStore storeA(QDir(dir.path()).filePath(QStringLiteral("cfg-a")));
    NearbyStore storeB(QDir(dir.path()).filePath(QStringLiteral("cfg-b")));
    QVERIFY(storeA.load());
    QVERIFY(storeB.load());

    using PeerCb = std::function<bool(const QString &, const QString &, const QByteArray &, bool,
                                      const QString &)>;
    using OfferCb = std::function<bool(const NearbyOffer &)>;
    auto runScenario = [&](NearbyStore &senderStore, NearbyStore &receiverStore,
                           const QStringList &senderFiles, const QString &outDir,
                           const PeerCb &receiverPeer, const OfferCb &receiverOffer,
                           QVector<NearbyFileResult> *receiverResults,
                           QVector<NearbyFileResult> *senderResults,
                           QString *senderError) -> bool {
        std::mutex mutex;
        std::condition_variable cv;
        bool ready = false;
        QString serverError;
        quint16 port = 0;
        bool receiverOk = false;
        QString receiverError;
        QVector<NearbyFileResult> recResults;
        std::thread receiverThread([&]() {
            QTcpServer server;
            if (!server.listen(QHostAddress::LocalHost, 0)) {
                std::lock_guard<std::mutex> lock(mutex);
                serverError = QStringLiteral("listen failed");
                ready = true;
                cv.notify_all();
                return;
            }
            {
                std::lock_guard<std::mutex> lock(mutex);
                port = server.serverPort();
                ready = true;
            }
            cv.notify_all();
            if (!server.waitForNewConnection(10000))
                return;
            QTcpSocket *socket = server.nextPendingConnection();
            if (!socket)
                return;
            NearbyReceiverOptions options;
            options.directory = outDir;
            options.autoAccept = false;
            NearbyCallbacks callbacks;
            callbacks.onPeer = [&](const QString &a, const QString &b, const QByteArray &c,
                                   bool d, const QString &e) {
                return receiverPeer ? receiverPeer(a, b, c, d, e) : true;
            };
            callbacks.onOffer = [&](const NearbyOffer &offer) {
                return receiverOffer ? receiverOffer(offer) : true;
            };
            receiverOk = NearbyTransport::receiveSession(receiverStore, socket, options, callbacks,
                                                         &recResults, &receiverError, nullptr);
            socket->disconnectFromHost();
            socket->close();
        });
        {
            std::unique_lock<std::mutex> lock(mutex);
            cv.wait(lock, [&]() { return ready; });
        }
        if (!serverError.isEmpty()) {
            receiverThread.join();
            if (senderError)
                *senderError = serverError;
            return false;
        }
        NearbySenderOptions options;
        options.host = QStringLiteral("127.0.0.1");
        options.port = port;
        options.files = senderFiles;
        options.autoConfirm = true;
        options.reconnectAttempts = 0;
        options.reconnectDelayMs = 50;
        NearbyCallbacks senderCallbacks;
        senderCallbacks.onPeer = [](const QString &, const QString &, const QByteArray &, bool,
                                    const QString &) { return true; };
        QVector<NearbyFileResult> sres;
        QString serr;
        const bool senderOk =
            NearbyTransport::sendFiles(senderStore, options, senderCallbacks, &sres, &serr, nullptr);
        receiverThread.join();
        if (receiverResults)
            *receiverResults = recResults;
        if (senderResults)
            *senderResults = sres;
        if (senderError)
            *senderError = serr;
        return senderOk && receiverOk;
    };

    // 1. Existing destination name -> keep-both naming like FileTransferService.
    {
        const QString outDir = QDir(dir.path()).filePath(QStringLiteral("out-conflict"));
        QVERIFY(QDir().mkpath(outDir));
        const QString existing = QDir(outDir).filePath(QStringLiteral("f1.bin"));
        QVERIFY(writeTestFile(existing, QByteArrayLiteral("existing content")));
        QVector<NearbyFileResult> recResults;
        QString senderError;
        const bool ok = runScenario(storeA, storeB, {file1}, outDir, nullptr, nullptr,
                                    &recResults, nullptr, &senderError);
        QVERIFY2(ok, qPrintable(senderError));
        QVERIFY(recResults.size() == 1);
        const QString received = recResults.first().path;
        QCOMPARE(QFileInfo(received).fileName(), QStringLiteral("f1 (2).bin"));
        QFile existingFile(existing);
        QVERIFY(existingFile.open(QIODevice::ReadOnly));
        QCOMPARE(existingFile.readAll(), QByteArrayLiteral("existing content"));
        existingFile.close();
        QFile receivedFile(received);
        QVERIFY(receivedFile.open(QIODevice::ReadOnly));
        QCOMPARE(receivedFile.readAll(), content1);
    }

    // 2. Multiple files including a zero-byte file and a Unicode name.
    {
        const QString outDir = QDir(dir.path()).filePath(QStringLiteral("out-multi"));
        QVector<NearbyFileResult> recResults;
        QVector<NearbyFileResult> sendResults;
        QString senderError;
        const bool ok = runScenario(storeA, storeB, {file1, file2, file3}, outDir, nullptr,
                                    nullptr, &recResults, &sendResults, &senderError);
        QVERIFY2(ok, qPrintable(senderError));
        QCOMPARE(recResults.size(), 3);
        QCOMPARE(sendResults.size(), 3);
        QCOMPARE(quint64(QFileInfo(QDir(outDir).filePath(QStringLiteral("f2-empty.bin"))).size()),
                 quint64(0));
        QVERIFY(QFileInfo::exists(QDir(outDir).filePath(QStringLiteral("f3-中文.bin"))));
        for (const NearbyFileResult &r : recResults)
            QVERIFY(r.ok);
    }

    // 3. Receiver rejects the offer -> sender fails, nothing written.
    {
        const QString outDir = QDir(dir.path()).filePath(QStringLiteral("out-reject"));
        QVector<NearbyFileResult> recResults;
        QString senderError;
        OfferCb rejectOffer = [](const NearbyOffer &) { return false; };
        const bool ok = runScenario(storeA, storeB, {file1}, outDir, nullptr, rejectOffer,
                                    &recResults, nullptr, &senderError);
        QVERIFY(!ok);
        QVERIFY(senderError.contains(QStringLiteral("拒绝")));
        QVERIFY(QDir(outDir).entryList(QDir::Files | QDir::Hidden).isEmpty());
    }

    // 4. Receiver rejects the SAS confirmation -> handshake never proceeds.
    {
        const QString outDir = QDir(dir.path()).filePath(QStringLiteral("out-sas-reject"));
        QString senderError;
        PeerCb rejectPeer = [](const QString &, const QString &, const QByteArray &, bool,
                               const QString &) { return false; };
        const bool ok = runScenario(storeA, storeB, {file1}, outDir, rejectPeer, nullptr,
                                    nullptr, nullptr, &senderError);
        QVERIFY(!ok);
        QVERIFY(QDir(outDir).entryList(QDir::Files | QDir::Hidden).isEmpty());
    }

    // 5. Known device id with a changed public key -> rejected before SAS.
    {
        NearbyStore storeC(QDir(dir.path()).filePath(QStringLiteral("cfg-c")));
        QVERIFY(storeC.load());
        const QByteArray otherKey(72, '\x5A');
        QVERIFY(storeC.trustPeer(storeA.deviceId(), QStringLiteral("A"), otherKey));
        const QString outDir = QDir(dir.path()).filePath(QStringLiteral("out-key-mismatch"));
        QString senderError;
        const bool ok = runScenario(storeA, storeC, {file1}, outDir, nullptr, nullptr, nullptr,
                                    nullptr, &senderError);
        QVERIFY(!ok);
        QVERIFY(QDir(outDir).entryList(QDir::Files | QDir::Hidden).isEmpty());
    }
}

void TestCore::hotkeyVoiceWinH()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true, false, false, false, false, true, false, true, true);

    st.onKey(HotkeyState::KeyLWin, true, false);
    auto r = st.onKey(HotkeyState::KeyH, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("voice"));
    QVERIFY(r.inject.isEmpty());
    // Auto-repeat while held must not fire twice.
    r = st.onKey(HotkeyState::KeyH, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    r = st.onKey(HotkeyState::KeyH, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    // Win release after a handled combo must not open the start screen.
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Second press fires again after the key-up latch cleared.
    st.onKey(HotkeyState::KeyLWin, true, false);
    r = st.onKey(HotkeyState::KeyH, true, false);
    QCOMPARE(r.action, QStringLiteral("voice"));
    r = st.onKey(HotkeyState::KeyH, false, false);
    QVERIFY(r.swallow);
    st.onKey(HotkeyState::KeyLWin, false, false);

    // Shift+Win+H is not claimed.
    st.onKey(HotkeyState::KeyLShift, true, false);
    st.onKey(HotkeyState::KeyLWin, true, false);
    r = st.onKey(HotkeyState::KeyH, true, false);
    QVERIFY(r.action.isEmpty());
    // It is still swallowed/forwarded through the generic Win combo path.
    QVERIFY(r.swallow);
    QVERIFY(!r.inject.isEmpty());
    st.onKey(HotkeyState::KeyH, false, false);
    st.onKey(HotkeyState::KeyLWin, false, false);
    st.onKey(HotkeyState::KeyLShift, false, false);

    // Disabled voice lets native Win+H through.
    HotkeyState off;
    off.setEnabled(true, true, true, true, false, false, false, false, true, false, true, false);
    off.onKey(HotkeyState::KeyLWin, true, false);
    r = off.onKey(HotkeyState::KeyH, true, false);
    QVERIFY(r.swallow); // generic Win combo forwarding to the shell
    QVERIFY(r.action.isEmpty());
    QVERIFY(!r.inject.isEmpty());
    off.onKey(HotkeyState::KeyH, false, false);
    off.onKey(HotkeyState::KeyLWin, false, false);

    // Esc cancels only while dictation is active.
    st.setVoiceActive(true);
    r = st.onKey(HotkeyState::KeyEscape, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("voiceCancel"));
    st.setVoiceActive(false);
    r = st.onKey(HotkeyState::KeyEscape, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());

    // Injected events never trigger.
    r = st.onKey(HotkeyState::KeyH, true, true);
    QVERIFY(!r.swallow);
    QVERIFY(r.action.isEmpty());
}

void TestCore::voicePunctuationRules()
{
    using namespace VoicePunctuation;
    QVERIFY(hasCjk(QStringLiteral("你好")));
    QVERIFY(!hasCjk(QStringLiteral("hello")));

    QCOMPARE(finalize(QStringLiteral("你好"), true), QStringLiteral("你好。"));
    QCOMPARE(finalize(QStringLiteral("你好吗"), true), QStringLiteral("你好吗？"));
    QCOMPARE(finalize(QStringLiteral("你好吗。"), true), QStringLiteral("你好吗？"));
    QCOMPARE(finalize(QStringLiteral("我们今天去公园"), true),
             QStringLiteral("我们今天去公园。"));
    QCOMPARE(finalize(QStringLiteral("hello world"), true), QStringLiteral("hello world."));
    QCOMPARE(finalize(QStringLiteral("hello world。"), true), QStringLiteral("hello world."));
    QCOMPARE(finalize(QStringLiteral("hello，world"), true), QStringLiteral("hello,world."));
    QCOMPARE(finalize(QStringLiteral("really?"), true), QStringLiteral("really?"));
    QCOMPARE(finalize(QStringLiteral("你好,世界"), true), QStringLiteral("你好，世界。"));
    QCOMPARE(finalize(QStringLiteral("你好 , 世界"), true), QStringLiteral("你好，世界。"));
    QCOMPARE(finalize(QStringLiteral("我们，,走吧"), true), QStringLiteral("我们，走吧。"));
    QCOMPARE(finalize(QStringLiteral("好"), false), QStringLiteral("好"));
    QCOMPARE(finalize(QStringLiteral(" 你好  世界 "), true), QStringLiteral("你好世界。"));
    QCOMPARE(finalize(QStringLiteral("，。"), true), QString());
    QCOMPARE(clean(QStringLiteral("Hello   world")), QStringLiteral("Hello world"));
    QCOMPARE(clean(QStringLiteral("你好.世界")), QStringLiteral("你好。世界"));
    QCOMPARE(finalize(QStringLiteral("他说“你好”"), true), QStringLiteral("他说“你好。”"));
    QCOMPARE(finalize(QStringLiteral("我们去公园，"), true), QStringLiteral("我们去公园。"));
    QCOMPARE(finalize(QStringLiteral("真的吗？？"), true), QStringLiteral("真的吗？"));
}

void TestCore::settingsVoiceDefaultsAndPersistence()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    {
        Settings s;
        QCOMPARE(s.voiceWinH(), true);
        QCOMPARE(s.voiceAutoPunctuation(), true);
        s.setVoiceWinH(false);
        s.setVoiceAutoPunctuation(false);
        QCOMPARE(s.voiceWinH(), false);
        QCOMPARE(s.voiceAutoPunctuation(), false);
    }
    {
        Settings s;
        QCOMPARE(s.voiceWinH(), false);
        QCOMPARE(s.voiceAutoPunctuation(), false);
        s.setVoiceWinH(true);
        QCOMPARE(s.voiceWinH(), true);
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::awayProtocolEnvelopeAndAntiPingPong()
{
    using namespace AwayProtocol;

    // Protocol constants match docs/SPEC-AWAY.md.
    QCOMPARE(int(kTcpPort), 47656);
    QCOMPARE(int(kUdpPort), 47657);
    QCOMPARE(kVersion, 1);
    QCOMPARE(kMaxHops, 3);
    QCOMPARE(kMaxControlMessages, 64);
    QCOMPARE(kMaxProgressMessages, 50);
    QCOMPARE(kHistoryLimit, 200);
    QCOMPARE(kMaxExchangesPerMinute, 6);
    QCOMPARE(kMaxControlPerMinute, 30);

    // Only request triggers an agent turn.
    QVERIFY(triggersTurn(MessageKind::Request));
    const QVector<MessageKind> nonTurns = {
        MessageKind::Progress, MessageKind::Result,  MessageKind::Error,
        MessageKind::Offer,    MessageKind::Accept,  MessageKind::Reject,
        MessageKind::Resume,   MessageKind::ChunkAck, MessageKind::Done,
        MessageKind::Complete, MessageKind::Cancel,  MessageKind::Ack};
    for (MessageKind kind : nonTurns)
        QVERIFY(!triggersTurn(kind));
    QVERIFY(isFinalKind(MessageKind::Result));
    QVERIFY(isFinalKind(MessageKind::Error));
    QVERIFY(!isFinalKind(MessageKind::Request));
    QVERIFY(isFileControl(MessageKind::Offer));
    QVERIFY(isFileControl(MessageKind::ChunkAck));
    QVERIFY(!isFileControl(MessageKind::Ack));

    // Ids are 16 hex chars.
    QSet<QString> ids;
    for (int i = 0; i < 8; ++i) {
        const QString id = generateId();
        QCOMPARE(id.size(), 16);
        QVERIFY(isValidId(id));
        ids.insert(id);
    }
    QCOMPARE(ids.size(), 8);
    QVERIFY(!isValidId(QStringLiteral("xyz")));
    QVERIFY(!isValidId(QString(16, QLatin1Char('g'))));
    QVERIFY(!isValidId(QStringLiteral("short")));

    const qint64 t0 = 1000000;
    const qint64 deadline = t0 + 60000;
    const QString exId = generateId();

    QJsonObject requestBody;
    requestBody.insert(QStringLiteral("text"), QStringLiteral("帮我整理桌面上的报告"));
    requestBody.insert(QStringLiteral("ops"), QJsonArray{QStringLiteral("list")});
    const Envelope request = makeMessage(MessageKind::Request, exId, 1, 1, requestBody, deadline);
    QVERIFY(request.replyExpected);
    QVERIFY(!request.final);
    QCOMPARE(request.turnsLeft, 1);
    QCOMPARE(request.maxHops, kMaxHops);
    QVERIFY(isValidId(request.msgId));

    // Envelope encode/decode round trip.
    const QByteArray encoded = encodeEnvelope(request);
    QVERIFY(!encoded.isEmpty());
    Envelope decoded;
    QString error;
    QVERIFY2(decodeEnvelope(encoded, &decoded, &error), qPrintable(error));
    QCOMPARE(decoded.type, QStringLiteral("request"));
    QCOMPARE(decoded.exchangeId, exId);
    QCOMPARE(decoded.msgId, request.msgId);
    QCOMPARE(decoded.seq, qint64(1));
    QCOMPARE(decoded.hop, 1);
    QCOMPARE(decoded.maxHops, kMaxHops);
    QCOMPARE(decoded.deadlineMs, deadline);
    QCOMPARE(decoded.body.value(QStringLiteral("text")).toString(),
             QStringLiteral("帮我整理桌面上的报告"));

    // Malformed envelopes are rejected.
    QJsonObject raw = envelopeToJson(request);
    auto rejectsMutation = [&](const std::function<void(QJsonObject &)> &mutate) {
        QJsonObject copy = raw;
        mutate(copy);
        Envelope out;
        QString localError;
        return !validateEnvelope(copy, &out, &localError) && !localError.isEmpty();
    };
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("v"), 2); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("type"), QStringLiteral("bogus")); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("exchangeId"), QStringLiteral("short")); }));
    QVERIFY(rejectsMutation([&](QJsonObject &o) { o.insert(QStringLiteral("msgId"), generateId() + QStringLiteral("x")); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("seq"), 0); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("hop"), 4); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("maxHops"), 4); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("final"), true); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("replyExpected"), false); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) { o.insert(QStringLiteral("body"), QJsonArray{}); }));
    QVERIFY(rejectsMutation([](QJsonObject &o) {
        QJsonObject body = o.value(QStringLiteral("body")).toObject();
        body.insert(QStringLiteral("text"), QString());
        o.insert(QStringLiteral("body"), body);
    }));
    QVERIFY(rejectsMutation([](QJsonObject &o) {
        QJsonObject body = o.value(QStringLiteral("body")).toObject();
        body.insert(QStringLiteral("ops"), QStringLiteral("nope"));
        o.insert(QStringLiteral("body"), body);
    }));
    {
        QJsonObject resultRaw = envelopeToJson(makeMessage(
            MessageKind::Result, exId, 2, 1, QJsonObject{{QStringLiteral("ok"), true}}, deadline));
        QJsonObject badResult = resultRaw;
        badResult.insert(QStringLiteral("body"), QJsonObject{});
        QVERIFY(!validateEnvelope(badResult, nullptr, &error));
        QJsonObject badFinal = resultRaw;
        badFinal.insert(QStringLiteral("final"), false);
        QVERIFY(!validateEnvelope(badFinal, nullptr, &error));
        QJsonObject badError = envelopeToJson(makeMessage(
            MessageKind::Error, exId, 2, 1, QJsonObject{{QStringLiteral("message"), QStringLiteral("x")}},
            deadline));
        QVERIFY(!validateEnvelope(badError, nullptr, &error));
        QJsonObject badProgress = envelopeToJson(makeMessage(
            MessageKind::Progress, exId, 2, 1, QJsonObject{}, deadline));
        badProgress.insert(QStringLiteral("final"), true);
        QVERIFY(!validateEnvelope(badProgress, nullptr, &error));
    }
    QVERIFY(!decodeEnvelope(QByteArrayLiteral("{not json"), nullptr, &error));
    QVERIFY(!decodeEnvelope(QByteArray("{" + QByteArray(70000, 'a') + "}"), nullptr, &error));
    QVERIFY(!decodeEnvelope(QByteArray(), nullptr, &error));

    // Error/result helper envelopes validate.
    const Envelope resultEnv = makeMessage(
        MessageKind::Result, exId, 5, 1,
        QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("reply"), QStringLiteral("完成")}},
        deadline);
    QVERIFY(!encodeEnvelope(resultEnv).isEmpty());
    QVERIFY2(decodeEnvelope(encodeEnvelope(resultEnv), nullptr, &error), qPrintable(error));
    const Envelope errorEnv = makeMessage(MessageKind::Error, exId, 3, 1,
                                          errorBody(QStringLiteral("llm_failed"), QStringLiteral("失败")),
                                          deadline);
    QVERIFY2(decodeEnvelope(encodeEnvelope(errorEnv), nullptr, &error), qPrintable(error));

    // Normal single-turn guard flow.
    {
        BudgetConfig cfg;
        ExchangeGuard guard(exId, t0, cfg);
        Admission a = guard.admit(request, t0 + 10);
        QCOMPARE(a.action, AdmissionAction::Accept);
        QVERIFY(a.accepted);
        QVERIFY(a.triggersTurn);
        QVERIFY(!a.isFinal);
        QVERIFY(!a.shouldClose);

        const Admission duplicate = guard.admit(request, t0 + 11);
        QCOMPARE(duplicate.action, AdmissionAction::DropDuplicate);
        QVERIFY(!duplicate.accepted);

        const Envelope progress = makeMessage(MessageKind::Progress, exId, 2, 1,
                                              QJsonObject{{QStringLiteral("text"), QStringLiteral("处理中")}},
                                              deadline);
        a = guard.admit(progress, t0 + 12);
        QVERIFY(a.accepted);
        QVERIFY(!a.triggersTurn);

        Envelope tooManyHops = makeMessage(MessageKind::Progress, exId, 3, 3, QJsonObject{}, deadline);
        tooManyHops.maxHops = 2;
        QCOMPARE(guard.admit(tooManyHops, t0 + 13).action, AdmissionAction::DropTooManyHops);

        const Envelope ack = makeMessage(MessageKind::Ack, exId, 4, 1, QJsonObject{}, deadline);
        a = guard.admit(ack, t0 + 14);
        QVERIFY(a.accepted);
        QVERIFY(!a.triggersTurn);

        a = guard.admit(resultEnv, t0 + 15);
        QCOMPARE(a.action, AdmissionAction::Accept);
        QVERIFY(a.accepted);
        QVERIFY(a.isFinal);
        QVERIFY(a.shouldClose);
        QVERIFY(!a.triggersTurn);
        QVERIFY(guard.isClosed());
        QCOMPARE(guard.finalCount(), 1);
        QCOMPARE(guard.acceptedControlCount(), 4);
        QCOMPARE(guard.progressCount(), 1);

        const Envelope lateProgress = makeMessage(MessageKind::Progress, exId, 6, 1, QJsonObject{}, deadline);
        QCOMPARE(guard.admit(lateProgress, t0 + 16).action, AdmissionAction::DropClosed);
        const Envelope lateRequest = makeMessage(MessageKind::Request, exId, 7, 1, requestBody, deadline);
        QCOMPARE(guard.admit(lateRequest, t0 + 17).action, AdmissionAction::DropClosed);
    }

    // Deadline expiry closes the exchange.
    {
        ExchangeGuard guard(exId, t0, BudgetConfig());
        QCOMPARE(guard.admit(request, deadline + 1).action, AdmissionAction::DropExpired);
        QVERIFY(guard.isClosed());
    }

    // Wall-clock budget check.
    {
        BudgetConfig cfg;
        cfg.wallClockMs = 1000;
        ExchangeGuard guard(exId, t0, cfg);
        QString reason;
        QVERIFY(!guard.checkWallClock(t0 + 1000, &reason));
        QVERIFY(guard.checkWallClock(t0 + 1001, &reason));
        QVERIFY(!reason.isEmpty());
        QVERIFY(guard.isClosed());
        QCOMPARE(guard.admit(request, t0 + 1002).action, AdmissionAction::DropClosed);
    }

    // Second request in the same exchange is a budget violation.
    {
        ExchangeGuard guard(exId, t0, BudgetConfig());
        QVERIFY(guard.admit(request, t0 + 10).accepted);
        const Envelope secondRequest = makeMessage(MessageKind::Request, exId, 2, 1, requestBody, deadline);
        const Admission rejected = guard.admit(secondRequest, t0 + 11);
        QCOMPARE(rejected.action, AdmissionAction::BudgetExhausted);
        QCOMPARE(rejected.errorCode, QStringLiteral("budget_exhausted"));
        QVERIFY(rejected.shouldClose);
        QVERIFY(rejected.shouldReplyError);
        QVERIFY(guard.isClosed());
        const Admission after = guard.admit(
            makeMessage(MessageKind::Error, exId, 3, 1, errorBody(QStringLiteral("x"), QStringLiteral("y")),
                        deadline),
            t0 + 12);
        QCOMPARE(after.action, AdmissionAction::DropClosed);
        QVERIFY(!after.shouldReplyError);
    }

    // Wrong exchangeId / final-before-request are protocol violations.
    {
        ExchangeGuard guard(exId, t0, BudgetConfig());
        const Envelope wrongExchange = makeMessage(MessageKind::Request, generateId(), 1, 1,
                                                   requestBody, deadline);
        const Admission rejected = guard.admit(wrongExchange, t0 + 10);
        QCOMPARE(rejected.action, AdmissionAction::ProtocolViolation);
        QCOMPARE(rejected.errorCode, QStringLiteral("protocol_violation"));
        QVERIFY(rejected.shouldReplyError);
        QVERIFY(guard.isClosed());
    }
    {
        ExchangeGuard guard(exId, t0, BudgetConfig());
        const Admission rejected = guard.admit(resultEnv, t0 + 10);
        QCOMPARE(rejected.action, AdmissionAction::ProtocolViolation);
    }

    // Progress / control / offer caps.
    {
        BudgetConfig cfg;
        cfg.maxProgressMessages = 2;
        ExchangeGuard guard(exId, t0, cfg);
        QVERIFY(guard.admit(request, t0 + 10).accepted);
        QVERIFY(guard.admit(makeMessage(MessageKind::Progress, exId, 2, 1, QJsonObject{}, deadline), t0 + 11).accepted);
        QVERIFY(guard.admit(makeMessage(MessageKind::Progress, exId, 3, 1, QJsonObject{}, deadline), t0 + 12).accepted);
        const Admission over = guard.admit(
            makeMessage(MessageKind::Progress, exId, 4, 1, QJsonObject{}, deadline), t0 + 13);
        QCOMPARE(over.action, AdmissionAction::BudgetExhausted);
        QCOMPARE(over.errorCode, QStringLiteral("budget_exhausted"));
        QVERIFY(over.shouldReplyError);
    }
    {
        BudgetConfig cfg;
        cfg.maxControlMessages = 2;
        ExchangeGuard guard(exId, t0, cfg);
        QVERIFY(guard.admit(request, t0 + 10).accepted);
        QVERIFY(guard.admit(makeMessage(MessageKind::Ack, exId, 2, 1, QJsonObject{}, deadline), t0 + 11).accepted);
        const Admission over = guard.admit(
            makeMessage(MessageKind::Ack, exId, 3, 1, QJsonObject{}, deadline), t0 + 12);
        QCOMPARE(over.action, AdmissionAction::BudgetExhausted);
    }
    {
        BudgetConfig cfg;
        cfg.maxFileOffers = 1;
        ExchangeGuard guard(exId, t0, cfg);
        QVERIFY(guard.admit(request, t0 + 10).accepted);
        QVERIFY(guard.admit(makeMessage(MessageKind::Offer, exId, 2, 1, QJsonObject{}, deadline), t0 + 11).accepted);
        const Admission over = guard.admit(
            makeMessage(MessageKind::Offer, exId, 3, 1, QJsonObject{}, deadline), t0 + 12);
        QCOMPARE(over.action, AdmissionAction::BudgetExhausted);
    }

    // Bad-agent stress: both sides always want to reply/request more. The
    // hard limits must terminate within budget with exactly one terminal error
    // and zero accepted messages after it.
    {
        BudgetConfig cfg;
        ExchangeGuard guardRequester(exId, t0, cfg);
        ExchangeGuard guardExecutor(exId, t0, cfg);
        int wireMessages = 0;
        int finalErrors = 0;
        int turnsTriggered = 0;
        int messagesAfterFinal = 0;
        bool finalSeen = false;
        qint64 now = t0 + 10;

        auto sendWire = [&](ExchangeGuard &sender, ExchangeGuard *receiver, const Envelope &env,
                        bool bypassSenderGuard) -> bool {
            if (!bypassSenderGuard) {
                const Admission self = sender.admit(env, now);
                if (!self.accepted)
                    return false;
            }
            if (receiver) {
                const Admission remote = receiver->admit(env, now);
                if (!remote.accepted)
                    return false;
            }
            ++wireMessages;
            if (finalSeen)
                ++messagesAfterFinal;
            if (env.kind() == MessageKind::Request)
                ++turnsTriggered;
            if (isFinalKind(env.kind())) {
                finalSeen = true;
                if (env.kind() == MessageKind::Error)
                    ++finalErrors;
            }
            now += 5;
            return true;
        };

        // Requester opens the exchange.
        QVERIFY(sendWire(guardRequester, &guardExecutor, request, false));

        // Bad executor agent tries to answer with another request.
        const Envelope badReply = makeMessage(MessageKind::Request, exId, 2, 2, requestBody, deadline);
        QVERIFY(!sendWire(guardExecutor, &guardRequester, badReply, false));

        // Its guard hit the budget and was told to emit exactly one final error.
        const Envelope budgetError = makeMessage(
            MessageKind::Error, exId, 3, 1,
            errorBody(QStringLiteral("budget_exhausted"), QStringLiteral("单 exchange 只允许一个 request")),
            deadline);
        QVERIFY(sendWire(guardExecutor, &guardRequester, budgetError, true));

        QVERIFY(guardRequester.isClosed());
        QVERIFY(guardExecutor.isClosed());
        QCOMPARE(finalErrors, 1);
        QCOMPARE(turnsTriggered, 1);
        QCOMPARE(messagesAfterFinal, 0);

        // Late attempts from both "always reply" agents are dropped: no wire traffic.
        int lateAccepted = 0;
        for (int i = 0; i < 10; ++i) {
            const Envelope p1 = makeMessage(MessageKind::Progress, exId, 10 + i, 1, QJsonObject{}, deadline);
            const Envelope r1 = makeMessage(MessageKind::Request, exId, 30 + i, 1, requestBody, deadline);
            if (sendWire(guardRequester, &guardExecutor, p1, false))
                ++lateAccepted;
            if (sendWire(guardExecutor, &guardRequester, r1, false))
                ++lateAccepted;
            if (sendWire(guardRequester, &guardExecutor, r1, true)) // even bypassing sender guard
                ++lateAccepted;
        }
        QCOMPARE(lateAccepted, 0);
        QCOMPARE(messagesAfterFinal, 0);
        QVERIFY(wireMessages <= cfg.maxControlMessages);
        QCOMPARE(wireMessages, 2);
    }

    // Per-peer rate limiter: 6 exchanges/min, 30 controls/min, 1 concurrent.
    {
        PeerRateLimiter limiter;
        QString reason;
        QVERIFY(limiter.tryOpenExchange(QStringLiteral("peer1"), 1000, &reason));
        QCOMPARE(limiter.activeExchanges(QStringLiteral("peer1")), 1);
        QVERIFY(!limiter.tryOpenExchange(QStringLiteral("peer1"), 1001, &reason));
        QVERIFY(!reason.isEmpty());
        QVERIFY(limiter.closeExchange(QStringLiteral("peer1")));
        QVERIFY(!limiter.closeExchange(QStringLiteral("peer1")));

        for (int i = 1; i < 6; ++i) {
            QVERIFY2(limiter.tryOpenExchange(QStringLiteral("peer1"), 2000 + i, &reason),
                     qPrintable(reason));
            QVERIFY(limiter.closeExchange(QStringLiteral("peer1")));
        }
        QCOMPARE(limiter.exchangeCountInWindow(QStringLiteral("peer1"), 3000), 6);
        QVERIFY(!limiter.tryOpenExchange(QStringLiteral("peer1"), 3000, &reason));
        QVERIFY(!reason.isEmpty());
        QVERIFY(limiter.tryOpenExchange(QStringLiteral("peer1"), 1000 + kRateWindowMs + 100, &reason));

        for (int i = 0; i < 30; ++i)
            QVERIFY2(limiter.allowControl(QStringLiteral("peer2"), 5000 + i, &reason), qPrintable(reason));
        QVERIFY(!limiter.allowControl(QStringLiteral("peer2"), 6000, &reason));
        QVERIFY(!reason.isEmpty());
        QCOMPARE(limiter.controlCountInWindow(QStringLiteral("peer2"), 6000), 30);
        QVERIFY(limiter.allowControl(QStringLiteral("peer2"), 5000 + kRateWindowMs + 1, &reason));
        QVERIFY(limiter.tryOpenExchange(QStringLiteral("peer3"), 6000, &reason));
    }
}

void TestCore::awayStorePersistenceKeyAndSummary()
{
    using namespace AwayProtocol;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString warning;
    QString error;

    // ---- Phase A: round trip, DPAPI key, unknown fields, probe, summary ----
    const QString s1 = QDir(dir.path()).filePath(QStringLiteral("s1"));
    AwayStore store(s1);
    QVERIFY(store.load(&warning));
    QVERIFY(warning.isEmpty());
    QCOMPARE(store.configDir(), QDir::cleanPath(s1));
    QCOMPARE(store.storePath(), QDir(s1).filePath(QStringLiteral("away.json")));
    QCOMPARE(store.auditPath(), QDir(s1).filePath(QStringLiteral("away-audit.jsonl")));
    QCOMPARE(store.backupDir(), QDir(s1).filePath(QStringLiteral("away-backup")));
    QCOMPARE(store.exchangeCount(), 0);
    QVERIFY(!store.hasApiKey());
    QVERIFY(store.apiKey(&error).isEmpty());
    QVERIFY(!error.isEmpty());

    const QString exId = generateId();
    AwayExchange ex;
    ex.id = exId;
    ex.peerDeviceId = QStringLiteral("PEER00000001");
    ex.peerName = QStringLiteral("PC-B");
    ex.role = QStringLiteral("requester");
    ex.createdAt = QStringLiteral("2026-12-21T10:00:00Z");
    ex.status = QStringLiteral("open");
    ex.requestText = QStringLiteral("帮我总结文档");
    ex.extra.insert(QStringLiteral("futureExchangeField"), QStringLiteral("keep"));
    AwayMessage msg;
    msg.msgId = generateId();
    msg.type = QStringLiteral("request");
    msg.at = QStringLiteral("2026-12-21T10:00:01Z");
    msg.text = QStringLiteral("帮我总结文档");
    msg.final = false;
    msg.extra.insert(QStringLiteral("note"), QStringLiteral("m1"));
    ex.messages.push_back(msg);
    AwayAction act;
    act.op = QStringLiteral("write_file");
    act.path = QStringLiteral("C:/Users/test/报告.txt");
    act.backupPath = QStringLiteral("C:/tmp/bak/报告.txt");
    act.ok = true;
    ex.actions.push_back(act);
    AwayTransfer transfer;
    transfer.direction = QStringLiteral("in");
    transfer.name = QStringLiteral("结果.pdf");
    transfer.size = 123456;
    transfer.sha256 = QString(64, QLatin1Char('a'));
    transfer.path = QStringLiteral("C:/Users/test/Downloads/结果.pdf");
    transfer.status = QStringLiteral("done");
    ex.transfers.push_back(transfer);

    QVERIFY(store.upsertExchange(ex));
    const QString secret = QStringLiteral("sk-away-test-secret-1234567890");
    QVERIFY2(store.setApiKey(secret, &error), qPrintable(error));
    QVERIFY(store.hasApiKey());
    QVERIFY2(store.save(&error), qPrintable(error));
    QVERIFY(QDir(s1).entryList(QStringList{QStringLiteral("away.json.tmp-*")}, QDir::Files).isEmpty());

    // Plaintext key never touches away.json; saved root has expected shape.
    {
        QFile file(store.storePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray raw = file.readAll();
        file.close();
        QVERIFY(!raw.contains(secret.toUtf8()));
        QVERIFY(raw.contains("apiKeyProtected"));
        const QJsonObject root = QJsonDocument::fromJson(raw).object();
        QCOMPARE(root.value(QStringLiteral("v")).toInt(), 1);
        QCOMPARE(root.value(QStringLiteral("exchanges")).toArray().size(), 1);
        QCOMPARE(root.value(QStringLiteral("exchanges")).toArray().at(0).toObject()
                     .value(QStringLiteral("futureExchangeField")).toString(),
                 QStringLiteral("keep"));

        // Add a top-level unknown field and write it back.
        QJsonObject modified = root;
        modified.insert(QStringLiteral("futureField"), QJsonObject{{QStringLiteral("nested"), true}});
        QVERIFY(writeTestFile(store.storePath(), QJsonDocument(modified).toJson(QJsonDocument::Indented)));
    }

    AwayStore reloaded(s1);
    QVERIFY(reloaded.load(&warning));
    QVERIFY(warning.isEmpty());
    QCOMPARE(reloaded.exchangeCount(), 1);
    QVERIFY(reloaded.hasApiKey());
    error.clear();
    QCOMPARE(reloaded.apiKey(&error), secret);
    const AwayExchange *loaded = reloaded.findExchange(exId);
    QVERIFY(loaded != nullptr);
    QCOMPARE(loaded->peerDeviceId, QStringLiteral("PEER00000001"));
    QCOMPARE(loaded->peerName, QStringLiteral("PC-B"));
    QCOMPARE(loaded->role, QStringLiteral("requester"));
    QCOMPARE(loaded->status, QStringLiteral("open"));
    QCOMPARE(loaded->requestText, QStringLiteral("帮我总结文档"));
    QCOMPARE(loaded->extra.value(QStringLiteral("futureExchangeField")).toString(), QStringLiteral("keep"));
    QCOMPARE(loaded->messages.size(), 1);
    QCOMPARE(loaded->messages.at(0).msgId, msg.msgId);
    QCOMPARE(loaded->messages.at(0).text, QStringLiteral("帮我总结文档"));
    QCOMPARE(loaded->messages.at(0).extra.value(QStringLiteral("note")).toString(), QStringLiteral("m1"));
    QCOMPARE(loaded->actions.size(), 1);
    QCOMPARE(loaded->actions.at(0).op, QStringLiteral("write_file"));
    QCOMPARE(loaded->actions.at(0).path, QStringLiteral("C:/Users/test/报告.txt"));
    QCOMPARE(loaded->actions.at(0).backupPath, QStringLiteral("C:/tmp/bak/报告.txt"));
    QVERIFY(loaded->actions.at(0).ok);
    QCOMPARE(loaded->transfers.size(), 1);
    QCOMPARE(loaded->transfers.at(0).direction, QStringLiteral("in"));
    QCOMPARE(loaded->transfers.at(0).name, QStringLiteral("结果.pdf"));
    QCOMPARE(loaded->transfers.at(0).size, quint64(123456));
    QCOMPARE(loaded->transfers.at(0).sha256, QString(64, QLatin1Char('a')));

    // Saving again preserves both top-level and per-exchange unknown fields.
    QVERIFY2(reloaded.save(&error), qPrintable(error));
    {
        QFile file(reloaded.storePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        QVERIFY(root.value(QStringLiteral("futureField")).toObject()
                    .value(QStringLiteral("nested")).toBool());
        QCOMPARE(root.value(QStringLiteral("exchanges")).toArray().at(0).toObject()
                     .value(QStringLiteral("futureExchangeField")).toString(),
                 QStringLiteral("keep"));
    }

    // Closing an open exchange fills closedAt and fallback summary.
    QVERIFY(reloaded.closeExchange(exId, QStringLiteral("closed"), QString(),
                                   QStringLiteral("2026-12-21T10:05:00Z")));
    loaded = reloaded.findExchange(exId);
    QVERIFY(loaded != nullptr);
    QCOMPARE(loaded->status, QStringLiteral("closed"));
    QCOMPARE(loaded->closedAt, QStringLiteral("2026-12-21T10:05:00Z"));
    QVERIFY(!loaded->summary.isEmpty());
    QVERIFY(loaded->summary.contains(QStringLiteral("PC-B")));
    QVERIFY(loaded->summary.contains(QStringLiteral("closed")));

    // Explicit summary wins; missing id fails.
    AwayExchange exExplicit;
    exExplicit.id = generateId();
    exExplicit.peerName = QStringLiteral("PC-C");
    exExplicit.createdAt = QStringLiteral("2026-12-21T10:06:00Z");
    exExplicit.status = QStringLiteral("open");
    QVERIFY(reloaded.upsertExchange(exExplicit));
    QVERIFY(reloaded.closeExchange(exExplicit.id, QStringLiteral("failed"),
                                   QStringLiteral("LLM 失败")));
    QCOMPARE(reloaded.findExchange(exExplicit.id)->summary, QStringLiteral("LLM 失败"));
    QVERIFY(!reloaded.closeExchange(QStringLiteral("ffffffffffffffff"), QStringLiteral("closed")));

    // Probe JSON never contains the API key.
    const QJsonObject probe = reloaded.probeJson();
    QVERIFY(probe.value(QStringLiteral("apiConfigured")).toBool());
    QVERIFY(probe.value(QStringLiteral("exchangeCount")).toInt() == 2);
    QVERIFY(!probe.value(QStringLiteral("lastSummary")).toString().isEmpty());
    QVERIFY(probe.contains(QStringLiteral("backupDir")));
    QVERIFY(probe.contains(QStringLiteral("auditPath")));
    const QByteArray probeBytes = QJsonDocument(probe).toJson(QJsonDocument::Compact);
    QVERIFY(!probeBytes.contains(secret.toUtf8()));
    QVERIFY(!probeBytes.contains("apiKeyProtected"));

    // Audit append is JSONL, additive, and never holds the key.
    QVERIFY2(reloaded.appendAudit(QStringLiteral("PC-B"), exId, QStringLiteral("write_file"),
                                  QStringLiteral("C:/Users/test/报告.txt"), true, 42, QString(), &error),
             qPrintable(error));
    QJsonObject customAudit;
    customAudit.insert(QStringLiteral("peer"), QStringLiteral("PC-C"));
    customAudit.insert(QStringLiteral("op"), QStringLiteral("delete_path"));
    customAudit.insert(QStringLiteral("ok"), false);
    QVERIFY2(reloaded.appendAudit(customAudit, &error), qPrintable(error));
    {
        QFile audit(reloaded.auditPath());
        QVERIFY(audit.open(QIODevice::ReadOnly));
        const QByteArray auditBytes = audit.readAll();
        audit.close();
        QVERIFY(!auditBytes.contains(secret.toUtf8()));
        const QList<QByteArray> lines = auditBytes.split('\n');
        QCOMPARE(lines.size(), 3); // two entries + trailing empty
        QVERIFY(lines.at(2).isEmpty());
        QJsonParseError parseError{};
        const QJsonObject first = QJsonDocument::fromJson(lines.at(0), &parseError).object();
        QCOMPARE(parseError.error, QJsonParseError::NoError);
        QVERIFY(!first.value(QStringLiteral("time")).toString().isEmpty());
        QCOMPARE(first.value(QStringLiteral("peer")).toString(), QStringLiteral("PC-B"));
        QCOMPARE(first.value(QStringLiteral("exchangeId")).toString(), exId);
        QCOMPARE(first.value(QStringLiteral("op")).toString(), QStringLiteral("write_file"));
        QCOMPARE(first.value(QStringLiteral("path")).toString(), QStringLiteral("C:/Users/test/报告.txt"));
        QCOMPARE(first.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(first.value(QStringLiteral("bytes")).toInt(), 42);
        QVERIFY(first.contains(QStringLiteral("error")));
        const QJsonObject second = QJsonDocument::fromJson(lines.at(1), &parseError).object();
        QCOMPARE(parseError.error, QJsonParseError::NoError);
        QVERIFY(!second.value(QStringLiteral("time")).toString().isEmpty());
        QCOMPARE(second.value(QStringLiteral("peer")).toString(), QStringLiteral("PC-C"));
        QCOMPARE(second.value(QStringLiteral("op")).toString(), QStringLiteral("delete_path"));
        QCOMPARE(second.value(QStringLiteral("ok")).toBool(), false);
    }

    // Clear history keeps API key and audit log.
    reloaded.clearExchanges();
    QCOMPARE(reloaded.exchangeCount(), 0);
    QVERIFY(reloaded.hasApiKey());
    QVERIFY(QFileInfo::exists(reloaded.auditPath()));
    QVERIFY2(reloaded.save(&error), qPrintable(error));
    AwayStore afterClear(s1);
    QVERIFY(afterClear.load(&warning));
    QCOMPARE(afterClear.exchangeCount(), 0);
    QCOMPARE(afterClear.apiKey(&error), secret);
    QVERIFY(QFileInfo::exists(afterClear.auditPath()));

    // Deterministic fallback summary template.
    {
        AwayExchange summaryExchange;
        summaryExchange.peerName = QStringLiteral("PC-B");
        summaryExchange.status = QStringLiteral("closed");
        AwayAction a1;
        a1.op = QStringLiteral("write_file");
        a1.path = QStringLiteral("C:/Users/test/报告.txt");
        AwayAction a2;
        a2.op = QStringLiteral("read_file");
        a2.path = QStringLiteral("C:/Users/test/notes.md");
        summaryExchange.actions = {a1, a2};
        AwayTransfer t1;
        t1.direction = QStringLiteral("in");
        t1.name = QStringLiteral("结果.pdf");
        summaryExchange.transfers = {t1};
        const QString s = fallbackSummary(summaryExchange);
        QCOMPARE(fallbackSummary(summaryExchange), s);
        QVERIFY(s.contains(QStringLiteral("PC-B")));
        QVERIFY(s.contains(QStringLiteral("closed")));
        QVERIFY(s.contains(QStringLiteral("执行 2 项操作")));
        QVERIFY(s.contains(QStringLiteral("C:/Users/test/报告.txt")));
        QVERIFY(s.contains(QStringLiteral("发送/接收 1 个文件")));
        QVERIFY(s.contains(QStringLiteral("结果.pdf")));
        QVERIFY(s.size() <= 120);
        const QString empty = fallbackSummary(AwayExchange{});
        QVERIFY(empty.contains(QStringLiteral("对方")));
        QVERIFY(empty.contains(QStringLiteral("执行 0 项操作")));
        QVERIFY(empty.contains(QStringLiteral("发送/接收 0 个文件")));
    }

    // ---- Phase B: corrupt away.json is backed up and rebuilt ----
    {
        const QString s2 = QDir(dir.path()).filePath(QStringLiteral("s2"));
        QVERIFY(QDir().mkpath(s2));
        QVERIFY(writeTestFile(QDir(s2).filePath(QStringLiteral("away.json")),
                              QByteArrayLiteral("{not json")));
        AwayStore corrupt(s2);
        QString corruptWarning;
        QVERIFY(corrupt.load(&corruptWarning));
        QVERIFY(!corruptWarning.isEmpty());
        QCOMPARE(corrupt.exchangeCount(), 0);
        QVERIFY(!corrupt.hasApiKey());
        QVERIFY(QFileInfo::exists(corrupt.storePath()));
        const QStringList backups = QDir(s2).entryList(
            QStringList{QStringLiteral("away.json.bak-*")}, QDir::Files);
        QCOMPARE(backups.size(), 1);
        QFile file(corrupt.storePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        QCOMPARE(root.value(QStringLiteral("v")).toInt(), 1);
        QCOMPARE(root.value(QStringLiteral("exchanges")).toArray().size(), 0);

        // Unsupported version is treated as corrupt too.
        const QString s2b = QDir(dir.path()).filePath(QStringLiteral("s2b"));
        QVERIFY(QDir().mkpath(s2b));
        QVERIFY(writeTestFile(QDir(s2b).filePath(QStringLiteral("away.json")),
                              QByteArrayLiteral("{\"v\":2,\"exchanges\":[]}")));
        AwayStore versioned(s2b);
        QString versionWarning;
        QVERIFY(versioned.load(&versionWarning));
        QVERIFY(!versionWarning.isEmpty());
        QCOMPARE(QDir(s2b).entryList(QStringList{QStringLiteral("away.json.bak-*")}, QDir::Files).size(), 1);
    }

    // ---- Phase C: history cap (200) + restart marks open as interrupted ----
    {
        const QString s3 = QDir(dir.path()).filePath(QStringLiteral("s3"));
        AwayStore history(s3);
        QVERIFY(history.load());
        const qint64 base = QDateTime::fromString(QStringLiteral("2026-12-21T09:00:00Z"), Qt::ISODate)
                                .toMSecsSinceEpoch();
        for (int i = 0; i < 205; ++i) {
            AwayExchange item;
            item.id = QStringLiteral("%1").arg(i, 16, 16, QLatin1Char('0'));
            item.peerName = QStringLiteral("P");
            item.createdAt = QDateTime::fromMSecsSinceEpoch(base + i * 1000, Qt::UTC)
                                 .toString(Qt::ISODate);
            item.status = QStringLiteral("closed");
            item.summary = QStringLiteral("sum %1").arg(i);
            QVERIFY(history.upsertExchange(item));
        }
        QCOMPARE(history.exchangeCount(), 200);
        const QString oldestGone = QStringLiteral("%1").arg(4, 16, 16, QLatin1Char('0'));
        const QString oldestKept = QStringLiteral("%1").arg(5, 16, 16, QLatin1Char('0'));
        QVERIFY(history.findExchange(oldestGone) == nullptr);
        QVERIFY(history.findExchange(oldestKept) != nullptr);
        QVERIFY(history.save(&error));

        AwayStore historyReloaded(s3);
        QVERIFY(historyReloaded.load(&warning));
        QCOMPARE(historyReloaded.exchangeCount(), 200);
        QVERIFY(historyReloaded.findExchange(oldestGone) == nullptr);
        QVERIFY(historyReloaded.findExchange(oldestKept) != nullptr);

        // Restart recovery: open -> interrupted + summary, closed untouched.
        const QString openId = generateId();
        AwayExchange openExchange;
        openExchange.id = openId;
        openExchange.peerName = QStringLiteral("PC-B");
        openExchange.createdAt = QStringLiteral("2026-12-21T11:00:00Z");
        openExchange.status = QStringLiteral("open");
        openExchange.requestText = QStringLiteral("传输大文件");
        AwayMessage m;
        m.msgId = generateId();
        m.type = QStringLiteral("request");
        m.text = openExchange.requestText;
        openExchange.messages.push_back(m);
        QVERIFY(historyReloaded.upsertExchange(openExchange));
        QVERIFY(historyReloaded.save(&error));

        AwayStore restarted(s3);
        QVERIFY(restarted.load(&warning));
        QCOMPARE(restarted.exchangeCount(), 201 > 200 ? 200 : 201);
        // Re-add explicitly to keep this assertion independent of eviction order.
        QVERIFY(restarted.upsertExchange(openExchange));
        const int changed = restarted.markOpenExchangesInterrupted(
            QStringLiteral("2026-12-21T11:30:00Z"));
        // Eviction might have dropped it if its createdAt was older than the kept
        // window; with timestamps in Dec 2026 it should still be present.
        QCOMPARE(changed, 1);
        const AwayExchange *interrupted = restarted.findExchange(openId);
        QVERIFY(interrupted != nullptr);
        QCOMPARE(interrupted->status, QStringLiteral("interrupted"));
        QCOMPARE(interrupted->closedAt, QStringLiteral("2026-12-21T11:30:00Z"));
        QVERIFY(!interrupted->summary.isEmpty());
        QVERIFY(interrupted->summary.contains(QStringLiteral("interrupted")));
        QVERIFY(restarted.save(&error));

        AwayStore restartedAgain(s3);
        QVERIFY(restartedAgain.load(&warning));
        const AwayExchange *persisted = restartedAgain.findExchange(openId);
        QVERIFY(persisted != nullptr);
        QCOMPARE(persisted->status, QStringLiteral("interrupted"));
        QCOMPARE(restartedAgain.markOpenExchangesInterrupted(), 0);
    }

    // ---- Phase D: corrupted DPAPI blob is handled and cleared ----
    {
        const QString s4 = QDir(dir.path()).filePath(QStringLiteral("s4"));
        AwayStore keyStore(s4);
        QVERIFY(keyStore.load());
        QVERIFY(keyStore.setApiKey(QStringLiteral("sk-key-x"), &error));
        QVERIFY(keyStore.save(&error));

        QFile file(keyStore.storePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        root.insert(QStringLiteral("apiKeyProtected"),
                    QString::fromLatin1(QByteArrayLiteral("garbage-not-dpapi").toBase64()));
        QVERIFY(writeTestFile(keyStore.storePath(), QJsonDocument(root).toJson()));

        AwayStore badKey(s4);
        QVERIFY(badKey.load(&warning));
        QVERIFY(badKey.hasApiKey());
        error.clear();
        QVERIFY(badKey.apiKey(&error).isEmpty());
        QVERIFY(!error.isEmpty());
        badKey.clearApiKey();
        QVERIFY(!badKey.hasApiKey());
        QVERIFY(badKey.save(&error));
        AwayStore cleared(s4);
        QVERIFY(cleared.load(&warning));
        QVERIFY(!cleared.hasApiKey());
        QVERIFY(cleared.setApiKey(QStringLiteral("   "), &error));
        QVERIFY(!cleared.hasApiKey());
    }
}

void TestCore::awayBackupManifestAndCleanup()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString cfg = QDir(dir.path()).filePath(QStringLiteral("cfg"));
    const QString srcRoot = QDir(dir.path()).filePath(QStringLiteral("src"));
    QVERIFY(QDir().mkpath(srcRoot));
    const QByteArray content = QByteArrayLiteral("original content 1234567890");
    const QString srcFile = QDir(srcRoot).filePath(QStringLiteral("报告 2026.txt"));
    QVERIFY(writeTestFile(srcFile, content));
    const QString srcDir = QDir(srcRoot).filePath(QStringLiteral("folder"));
    QVERIFY(QDir().mkpath(QDir(srcDir).filePath(QStringLiteral("nested"))));
    QVERIFY(writeTestFile(QDir(srcDir).filePath(QStringLiteral("a.bin")), QByteArray(100, 'A')));
    QVERIFY(writeTestFile(QDir(srcDir).filePath(QStringLiteral("nested/b.bin")), QByteArray(50, 'B')));

    AwayBackup backup(cfg);
    QCOMPARE(backup.rootDir(), QDir(cfg).filePath(QStringLiteral("away-backup")));
    const QString exId = AwayProtocol::generateId();
    AwayBackupItem item;
    QString error;
    QVERIFY2(backup.backup(srcFile, QStringLiteral("overwrite"), exId, &item, &error),
             qPrintable(error));
    QVERIFY(QFileInfo::exists(item.backupPath));
    QCOMPARE(QFileInfo(item.backupPath).fileName(), QStringLiteral("报告 2026.txt"));
    QCOMPARE(item.size, quint64(content.size()));
    QCOMPARE(item.exchangeId, exId);
    QCOMPARE(item.op, QStringLiteral("overwrite"));
    QCOMPARE(item.originalPath,
             QDir::cleanPath(QDir::toNativeSeparators(QFileInfo(srcFile).absoluteFilePath())));
    QVERIFY(!item.ts.isEmpty());
    {
        QFile copied(item.backupPath);
        QVERIFY(copied.open(QIODevice::ReadOnly));
        QCOMPARE(copied.readAll(), content);
    }

    // Manifest fields match spec and round-trip through readManifest.
    const QString firstBackupDir = QFileInfo(item.backupPath).absolutePath();
    AwayBackupItem manifestItem;
    QVERIFY2(AwayBackup::readManifest(firstBackupDir, &manifestItem, &error), qPrintable(error));
    QCOMPARE(manifestItem.ts, item.ts);
    QCOMPARE(manifestItem.exchangeId, item.exchangeId);
    QCOMPARE(manifestItem.op, item.op);
    QCOMPARE(manifestItem.originalPath, item.originalPath);
    QCOMPARE(QDir::cleanPath(manifestItem.backupPath), QDir::cleanPath(item.backupPath));
    QCOMPARE(manifestItem.size, item.size);
    {
        QFile manifest(QDir(firstBackupDir).filePath(QStringLiteral("manifest.json")));
        QVERIFY(manifest.open(QIODevice::ReadOnly));
        const QJsonObject object = QJsonDocument::fromJson(manifest.readAll()).object();
        manifest.close();
        for (const QString &key : {QStringLiteral("ts"), QStringLiteral("exchangeId"),
                                   QStringLiteral("op"), QStringLiteral("originalPath"),
                                   QStringLiteral("backupPath"), QStringLiteral("size")}) {
            QVERIFY2(object.contains(key), qPrintable(key));
        }
        QCOMPARE(object.value(QStringLiteral("size")).toInt(), content.size());
    }

    // A second backup in the same second gets its own directory.
    AwayBackupItem item2;
    QVERIFY2(backup.backup(srcFile, QStringLiteral("append"), exId, &item2, &error),
             qPrintable(error));
    QVERIFY(QFileInfo(item2.backupPath).absolutePath() != firstBackupDir);
    QVERIFY(QFileInfo::exists(item2.backupPath));
    QVERIFY(!item2.originalPath.isEmpty());

    // Directory backup preserves the tree and reports total size.
    AwayBackupItem dirItem;
    QVERIFY2(backup.backup(srcDir, QStringLiteral("permanent_delete"), exId, &dirItem, &error),
             qPrintable(error));
    QVERIFY(QFileInfo(dirItem.backupPath).isDir());
    QCOMPARE(QFileInfo(dirItem.backupPath).fileName(), QStringLiteral("folder"));
    QCOMPARE(dirItem.size, quint64(150));
    QVERIFY(QFileInfo::exists(QDir(dirItem.backupPath).filePath(QStringLiteral("a.bin"))));
    QVERIFY(QFileInfo::exists(QDir(dirItem.backupPath).filePath(QStringLiteral("nested/b.bin"))));

    // Missing source fails; backup root's own contents are refused.
    AwayBackupItem none;
    error.clear();
    QVERIFY(!backup.backup(QDir(srcRoot).filePath(QStringLiteral("missing.txt")),
                           QStringLiteral("overwrite"), exId, &none, &error));
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(!backup.backup(dirItem.backupPath, QStringLiteral("overwrite"), exId, &none, &error));
    QVERIFY(!error.isEmpty());

    // Failure to create the backup root aborts cleanly, source untouched.
    const QString blockedCfg = QDir(dir.path()).filePath(QStringLiteral("blocked"));
    QVERIFY(QDir().mkpath(blockedCfg));
    QVERIFY(writeTestFile(QDir(blockedCfg).filePath(QStringLiteral("away-backup")),
                          QByteArrayLiteral("not a directory")));
    AwayBackup blocked(blockedCfg);
    error.clear();
    QVERIFY(!blocked.backup(srcFile, QStringLiteral("overwrite"), exId, &none, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(none.backupPath.isEmpty());
    QFile sourceCheck(srcFile);
    QVERIFY(sourceCheck.open(QIODevice::ReadOnly));
    QCOMPARE(sourceCheck.readAll(), content);
    sourceCheck.close();

    // Cleanup: 7-day age rule first, then 2 GiB/total cap removing oldest.
    const QString cleanCfg = QDir(dir.path()).filePath(QStringLiteral("clean-cfg"));
    AwayBackup clean(cleanCfg);
    auto makeBackupDir = [&](const QString &name, int bytes) -> QString {
        const QString path = QDir(clean.rootDir()).filePath(name);
        if (!QDir().mkpath(path))
            return {};
        if (!writeTestFile(QDir(path).filePath(QStringLiteral("data.bin")), QByteArray(bytes, 'x')))
            return {};
        return path;
    };
    const QString oldDir = makeBackupDir(QStringLiteral("20261213-120000"), 50);
    const QString midDir = makeBackupDir(QStringLiteral("20261220-120000"), 60);
    const QString newDir = makeBackupDir(QStringLiteral("20261221-110000"), 60);
    QVERIFY(!oldDir.isEmpty());
    QVERIFY(!midDir.isEmpty());
    QVERIFY(!newDir.isEmpty());
    QCOMPARE(clean.totalBytes(), quint64(170));
    QCOMPARE(clean.backupDirs().size(), 3);

    const QDateTime now(QDate(2026, 12, 21), QTime(12, 0, 0), Qt::LocalTime);
    QStringList removed;
    const int removedCount = clean.cleanup(now.toMSecsSinceEpoch(), 7, 100, &removed);
    QCOMPARE(removedCount, 2);
    QCOMPARE(removed.size(), 2);
    QVERIFY(!QFileInfo::exists(oldDir));
    QVERIFY(!QFileInfo::exists(midDir));
    QVERIFY(QFileInfo::exists(newDir));
    QCOMPARE(clean.totalBytes(), quint64(60));
    const QStringList remaining = clean.backupDirs();
    QCOMPARE(remaining.size(), 1);
    QCOMPARE(QDir::cleanPath(remaining.first()), QDir::cleanPath(newDir));

    // Nothing to clean when fresh.
    QStringList removedAgain;
    QCOMPARE(clean.cleanup(now.toMSecsSinceEpoch(), 7, 100, &removedAgain), 0);
    QVERIFY(removedAgain.isEmpty());
}

void TestCore::awayDiscoveryProtocolAndUdpLoopback()
{
    const QJsonObject find = AwayDiscovery::makeFind(QStringLiteral("SELF00000001"),
                                                     QStringLiteral("nonce123"));
    QCOMPARE(find.value(QStringLiteral("type")).toString(), QStringLiteral("away-find"));
    QCOMPARE(find.value(QStringLiteral("v")).toInt(), 1);
    QString id;
    QString nonce;
    QVERIFY(AwayDiscovery::parseFind(find, &id, &nonce));
    QCOMPARE(id, QStringLiteral("SELF00000001"));
    QCOMPARE(nonce, QStringLiteral("nonce123"));
    QJsonObject badFind = find;
    badFind.insert(QStringLiteral("v"), 2);
    QVERIFY(!AwayDiscovery::parseFind(badFind));
    badFind = find;
    badFind.insert(QStringLiteral("deviceId"), QString());
    QVERIFY(!AwayDiscovery::parseFind(badFind));
    QVERIFY(!AwayDiscovery::parseFind(AwayDiscovery::makeHere(QStringLiteral("A"), QStringLiteral("B"))));

    QJsonObject here = AwayDiscovery::makeHere(QStringLiteral("PEER00000001"),
                                               QString::fromUtf8("电脑 A"), 47656);
    AwayDiscoveredPeer peer;
    QVERIFY(AwayDiscovery::parseHere(here, &peer));
    QCOMPARE(peer.deviceId, QStringLiteral("PEER00000001"));
    QCOMPARE(peer.name, QString::fromUtf8("电脑 A"));
    QCOMPARE(peer.tcpPort, quint16(47656));
    QJsonObject badHere = here;
    badHere.insert(QStringLiteral("tcpPort"), 70000);
    QVERIFY(!AwayDiscovery::parseHere(badHere, &peer));
    badHere = here;
    badHere.insert(QStringLiteral("type"), QStringLiteral("away-find"));
    QVERIFY(!AwayDiscovery::parseHere(badHere, &peer));

    AwayDiscovery::Responder responder;
    QString error;
    QVERIFY2(responder.start(QStringLiteral("PEER00000001"), QString::fromUtf8("电脑 A"), 47656,
                             &error, 0, QHostAddress::AnyIPv4),
             qPrintable(error));
    QVERIFY(responder.isRunning());
    const quint16 udpPort = responder.boundPort();
    QVERIFY(udpPort != 0);

    AwayDiscovery::Responder conflicting;
    QString conflictError;
    QVERIFY(!conflicting.start(QStringLiteral("PEER00000002"), QStringLiteral("B"), 47656,
                               &conflictError, udpPort, QHostAddress::AnyIPv4));
    QVERIFY(!conflictError.isEmpty());

    const QVector<AwayDiscoveredPeer> peers =
        AwayDiscovery::findPeers(QStringLiteral("SELF00000001"), 500, 1, nullptr, udpPort, true);
    bool found = false;
    for (const AwayDiscoveredPeer &candidate : peers) {
        if (candidate.deviceId != QLatin1String("PEER00000001"))
            continue;
        found = true;
        QCOMPARE(candidate.name, QString::fromUtf8("电脑 A"));
        QCOMPARE(candidate.tcpPort, quint16(47656));
        QHostAddress discoveredAddress;
        QVERIFY(discoveredAddress.setAddress(candidate.host));
        QVERIFY(!discoveredAddress.isNull());
    }
    QVERIFY(found);

    responder.stop();
    QVERIFY(!responder.isRunning());
    const QVector<AwayDiscoveredPeer> afterStop =
        AwayDiscovery::findPeers(QStringLiteral("SELF00000001"), 250, 1, nullptr, udpPort, true);
    bool stillPresent = false;
    for (const AwayDiscoveredPeer &candidate : afterStop) {
        if (candidate.deviceId == QLatin1String("PEER00000001"))
            stillPresent = true;
    }
    QVERIFY(!stillPresent);
}

namespace {

struct AwayLoopbackRun {
    bool requesterRan = false;
    bool executorRan = false;
    AwayRequestOutcome requester;
    AwayListenOutcome executor;
};

AwayLoopbackRun runAwayLoopback(NearbyStore &storeExecutor, NearbyStore &storeRequester,
                                const QString &executorDir, const QString &requesterDir,
                                const QString &text, const QStringList &requesterFiles,
                                const AwayRequestHandler &handler,
                                const AwaySessionOptions &requesterExtra = AwaySessionOptions(),
                                const AwaySessionCallbacks &executorCallbacks = AwaySessionCallbacks(),
                                const AwaySessionOptions &executorExtra = AwaySessionOptions())
{
    AwayLoopbackRun out;
    std::mutex mutex;
    std::condition_variable cv;
    bool ready = false;
    QString serverError;
    quint16 port = 0;
    std::thread server([&]() {
        QTcpServer srv;
        if (!srv.listen(QHostAddress::LocalHost, 0)) {
            std::lock_guard<std::mutex> lock(mutex);
            serverError = QStringLiteral("listen failed");
            ready = true;
            cv.notify_all();
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            port = srv.serverPort();
            ready = true;
        }
        cv.notify_all();
        if (!srv.waitForNewConnection(10000))
            return;
        QTcpSocket *sock = srv.nextPendingConnection();
        if (!sock)
            return;
        AwaySessionOptions options = executorExtra;
        options.receiveDir = executorDir;
        options.autoAcceptFiles = true;
        if (options.overallDeadlineMs <= 0)
            options.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
        AwaySession session(storeExecutor, options, executorCallbacks);
        out.executorRan = session.runExecutor(sock, handler, &out.executor);
        delete sock;
    });
    {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait(lock, [&]() { return ready; });
    }
    if (!serverError.isEmpty() || port == 0) {
        server.join();
        return out;
    }
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, port);
    if (!socket.waitForConnected(5000)) {
        server.join();
        return out;
    }
    AwaySessionOptions options = requesterExtra;
    options.receiveDir = requesterDir;
    options.autoAcceptFiles = true;
    if (options.overallDeadlineMs <= 0)
        options.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
    AwaySession session(storeRequester, options);
    out.requesterRan =
        session.runRequester(&socket, text, QJsonArray(), requesterFiles, &out.requester);
    socket.disconnectFromHost();
    server.join();
    return out;
}

QByteArray awayTestData(int size, quint32 seed)
{
    QByteArray data(size, Qt::Uninitialized);
    quint32 state = seed;
    for (int i = 0; i < data.size(); ++i) {
        state = state * 1664525u + 1013904223u;
        data[i] = char(state >> 24);
    }
    return data;
}

QStringList awayTenderPartFiles(const QString &dir)
{
    QStringList parts;
    const QStringList files = QDir(dir).entryList(QDir::Files | QDir::Hidden);
    for (const QString &name : files) {
        if (name.contains(QStringLiteral(".tender-part")))
            parts.push_back(QDir(dir).filePath(name));
    }
    return parts;
}

} // namespace

void TestCore::awayChatLoopback()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString base = dir.path();
    const QString cfgExecutor = QDir(base).filePath(QStringLiteral("cfg-executor"));
    const QString cfgRequester = QDir(base).filePath(QStringLiteral("cfg-requester"));
    NearbyStore storeExecutor(cfgExecutor);
    NearbyStore storeRequester(cfgRequester);
    QVERIFY(storeExecutor.load());
    QVERIFY(storeRequester.load());
    QVERIFY(storeExecutor.trustPeer(storeRequester.deviceId(), QStringLiteral("PC-B"),
                                    storeRequester.publicKeyBlob()));
    QVERIFY(storeRequester.trustPeer(storeExecutor.deviceId(), QStringLiteral("PC-A"),
                                     storeExecutor.publicKeyBlob()));
    const QString executorDir = QDir(base).filePath(QStringLiteral("recv-executor"));
    const QString requesterDir = QDir(base).filePath(QStringLiteral("recv-requester"));
    QVERIFY(QDir().mkpath(executorDir));
    QVERIFY(QDir().mkpath(requesterDir));
    const QString attachSrc = QDir(base).filePath(QStringLiteral("hello.txt"));
    QVERIFY(writeTestFile(attachSrc, "chat-attach"));

    std::mutex mutex;
    std::condition_variable cv;
    bool ready = false;
    quint16 port = 0;
    bool executorRan = false;
    int handlerCalls = 0;
    AwayListenOutcome listenOutcome;
    std::thread server([&]() {
        QTcpServer srv;
        if (!srv.listen(QHostAddress::LocalHost, 0)) {
            std::lock_guard<std::mutex> lock(mutex);
            ready = true;
            cv.notify_all();
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            port = srv.serverPort();
            ready = true;
        }
        cv.notify_all();
        if (!srv.waitForNewConnection(10000))
            return;
        QTcpSocket *sock = srv.nextPendingConnection();
        if (!sock)
            return;
        AwaySessionOptions options;
        options.receiveDir = executorDir;
        options.autoAcceptFiles = true;
        options.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
        AwaySession session(storeExecutor, options);
        AwayRequestHandler handler = [&](const AwayProtocol::Envelope &,
                                         AwaySession &) -> AwayHandlerReply {
            ++handlerCalls;
            AwayHandlerReply reply;
            reply.reply = QStringLiteral("unexpected");
            return reply;
        };
        executorRan = session.runExecutor(sock, handler, &listenOutcome);
        delete sock;
    });
    {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait(lock, [&]() { return ready; });
    }
    QVERIFY(port != 0);
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, port);
    QVERIFY(socket.waitForConnected(5000));

    AwayChatPacket packet;
    packet.sessionId = AwayProtocol::generateId();
    packet.messageId = AwayProtocol::generateId();
    packet.sessionCreatedAt = QStringLiteral("2026-12-31T00:00:00Z");
    packet.via = QStringLiteral("human");
    packet.text = QStringLiteral("请把 hello.txt 发给我");
    packet.reasoning = QStringLiteral("先确认文件位置，再发送");
    AwayProtocol::AwayAction act;
    act.op = QStringLiteral("read_file");
    act.path = QStringLiteral("C:/hello.txt");
    act.ok = true;
    act.extra.insert(QStringLiteral("callId"), QStringLiteral("call_1"));
    act.extra.insert(QStringLiteral("argsText"), QStringLiteral("C:/hello.txt"));
    act.extra.insert(QStringLiteral("resultText"), QStringLiteral("读取 8 B 文本"));
    act.extra.insert(QStringLiteral("elapsedMs"), 12.0);
    packet.actions.append(act);
    AwaySessionOptions requesterOptions;
    requesterOptions.receiveDir = requesterDir;
    requesterOptions.autoAcceptFiles = true;
    requesterOptions.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
    AwaySession requester(storeRequester, requesterOptions);
    AwayChatPacket sent;
    QString sendError;
    QVERIFY2(requester.runChatSend(&socket, packet, QStringList{attachSrc}, &sent, &sendError),
             qPrintable(sendError));
    QCOMPARE(sent.messageId, packet.messageId);
    QCOMPARE(sent.transfers.size(), 1);
    socket.disconnectFromHost();
    server.join();

    QVERIFY2(executorRan, qPrintable(listenOutcome.error));
    QCOMPARE(handlerCalls, 0);
    QVERIFY(listenOutcome.chatReceived);
    QCOMPARE(listenOutcome.chat.sessionId, packet.sessionId);
    QCOMPARE(listenOutcome.chat.messageId, packet.messageId);
    QCOMPARE(listenOutcome.chat.sessionCreatedAt, packet.sessionCreatedAt);
    QCOMPARE(listenOutcome.chat.via, QStringLiteral("human"));
    QCOMPARE(listenOutcome.chat.text, packet.text);
    QCOMPARE(listenOutcome.chat.reasoning, QStringLiteral("先确认文件位置，再发送"));
    QCOMPARE(listenOutcome.chat.actions.size(), 1);
    QCOMPARE(listenOutcome.chat.actions.first().op, QStringLiteral("read_file"));
    QCOMPARE(listenOutcome.chat.actions.first().path, QStringLiteral("C:/hello.txt"));
    QCOMPARE(listenOutcome.chat.actions.first().extra.value(QStringLiteral("callId")).toString(),
             QStringLiteral("call_1"));
    QCOMPARE(listenOutcome.chat.actions.first().extra.value(QStringLiteral("argsText")).toString(),
             QStringLiteral("C:/hello.txt"));
    QCOMPARE(listenOutcome.chat.actions.first().extra.value(QStringLiteral("resultText")).toString(),
             QStringLiteral("读取 8 B 文本"));
    QCOMPARE(listenOutcome.chat.actions.first().extra.value(QStringLiteral("elapsedMs")).toDouble(),
             12.0);
    QCOMPARE(listenOutcome.chat.peerDeviceId, storeRequester.deviceId());
    QCOMPARE(listenOutcome.chat.transfers.size(), 1);
    const QString receivedPath = QDir(executorDir).filePath(QStringLiteral("hello.txt"));
    QFile received(receivedPath);
    QVERIFY(received.open(QIODevice::ReadOnly));
    QCOMPARE(received.readAll(), QByteArray("chat-attach"));

    // Reasoning + tool call extra fields survive away.json (de)serialization.
    AwayChatMessage stored;
    stored.id = packet.messageId;
    stored.sender = QStringLiteral("me");
    stored.via = QStringLiteral("courier");
    stored.text = packet.text;
    stored.actions = packet.actions;
    stored.extra.insert(QStringLiteral("reasoning"), packet.reasoning);
    const AwayChatMessage restored =
        AwayStore::chatMessageFromJson(AwayStore::chatMessageToJson(stored));
    QCOMPARE(restored.extra.value(QStringLiteral("reasoning")).toString(), packet.reasoning);
    QCOMPARE(restored.actions.size(), 1);
    QCOMPARE(restored.actions.first().op, QStringLiteral("read_file"));
    QCOMPARE(restored.actions.first().extra.value(QStringLiteral("argsText")).toString(),
             QStringLiteral("C:/hello.txt"));
    QCOMPARE(restored.actions.first().extra.value(QStringLiteral("resultText")).toString(),
             QStringLiteral("读取 8 B 文本"));
}

void TestCore::awayChatStreamLoopback()
{
    // Envelope validation: chatDelta requires valid sessionId/messageId and
    // typed incremental fields (textDelta/reasoningDelta strings, reset bools).
    {
        QJsonObject body;
        body.insert(QStringLiteral("sessionId"), AwayProtocol::generateId());
        body.insert(QStringLiteral("messageId"), AwayProtocol::generateId());
        body.insert(QStringLiteral("via"), QStringLiteral("courier"));
        body.insert(QStringLiteral("textDelta"), QStringLiteral("部分"));
        body.insert(QStringLiteral("textReset"), true);
        body.insert(QStringLiteral("reasoningDelta"), QStringLiteral("想"));
        AwayProtocol::Envelope env = AwayProtocol::makeMessage(
            AwayProtocol::MessageKind::ChatDelta, AwayProtocol::generateId(), 1, 1, body,
            QDateTime::currentMSecsSinceEpoch() + 60000);
        AwayProtocol::Envelope parsed;
        QString err;
        QVERIFY2(AwayProtocol::validateEnvelope(AwayProtocol::envelopeToJson(env), &parsed, &err),
                 qPrintable(err));
        QCOMPARE(parsed.kind(), AwayProtocol::MessageKind::ChatDelta);

        QJsonObject bad = AwayProtocol::envelopeToJson(env);
        QJsonObject badBody = bad.value(QStringLiteral("body")).toObject();
        badBody.insert(QStringLiteral("messageId"), QStringLiteral("not-hex"));
        bad.insert(QStringLiteral("body"), badBody);
        QVERIFY(!AwayProtocol::validateEnvelope(bad, &parsed, &err));

        bad = AwayProtocol::envelopeToJson(env);
        badBody = bad.value(QStringLiteral("body")).toObject();
        badBody.insert(QStringLiteral("textReset"), QStringLiteral("yes"));
        bad.insert(QStringLiteral("body"), badBody);
        QVERIFY(!AwayProtocol::validateEnvelope(bad, &parsed, &err));
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString base = dir.path();
    const QString cfgExecutor = QDir(base).filePath(QStringLiteral("cfg-executor"));
    const QString cfgRequester = QDir(base).filePath(QStringLiteral("cfg-requester"));
    NearbyStore storeExecutor(cfgExecutor);
    NearbyStore storeRequester(cfgRequester);
    QVERIFY(storeExecutor.load());
    QVERIFY(storeRequester.load());
    QVERIFY(storeExecutor.trustPeer(storeRequester.deviceId(), QStringLiteral("PC-B"),
                                    storeRequester.publicKeyBlob()));
    QVERIFY(storeRequester.trustPeer(storeExecutor.deviceId(), QStringLiteral("PC-A"),
                                     storeExecutor.publicKeyBlob()));
    const QString executorDir = QDir(base).filePath(QStringLiteral("recv-executor"));
    const QString requesterDir = QDir(base).filePath(QStringLiteral("recv-requester"));
    QVERIFY(QDir().mkpath(executorDir));
    QVERIFY(QDir().mkpath(requesterDir));

    const QString sessionId = AwayProtocol::generateId();
    const QString messageId = AwayProtocol::generateId();
    AwayChatPacket meta;
    meta.sessionId = sessionId;
    meta.messageId = messageId;
    meta.sessionCreatedAt = QStringLiteral("2027-01-02T00:00:00Z");
    meta.via = QStringLiteral("courier");
    meta.text = QStringLiteral("你好，世界");

    // Streaming loopback: two chatDelta snapshots then the final chat + ack.
    {
        std::mutex mutex;
        std::condition_variable cv;
        bool ready = false;
        quint16 port = 0;
        bool executorRan = false;
        int handlerCalls = 0;
        AwayListenOutcome listenOutcome;
        QVector<AwayChatPacket> deltas;
        std::thread server([&]() {
            QTcpServer srv;
            if (!srv.listen(QHostAddress::LocalHost, 0)) {
                std::lock_guard<std::mutex> lock(mutex);
                ready = true;
                cv.notify_all();
                return;
            }
            {
                std::lock_guard<std::mutex> lock(mutex);
                port = srv.serverPort();
                ready = true;
            }
            cv.notify_all();
            if (!srv.waitForNewConnection(10000))
                return;
            QTcpSocket *sock = srv.nextPendingConnection();
            if (!sock)
                return;
            AwaySessionOptions options;
            options.receiveDir = executorDir;
            options.autoAcceptFiles = true;
            options.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
            AwaySessionCallbacks callbacks;
            callbacks.onChatDelta = [&deltas](const AwayChatPacket &delta) {
                deltas.push_back(delta);
            };
            AwaySession session(storeExecutor, options, callbacks);
            AwayRequestHandler handler = [&](const AwayProtocol::Envelope &,
                                             AwaySession &) -> AwayHandlerReply {
                ++handlerCalls;
                AwayHandlerReply reply;
                reply.reply = QStringLiteral("unexpected");
                return reply;
            };
            executorRan = session.runExecutor(sock, handler, &listenOutcome);
            delete sock;
        });
        {
            std::unique_lock<std::mutex> lock(mutex);
            cv.wait(lock, [&]() { return ready; });
        }
        QVERIFY(port != 0);
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(socket.waitForConnected(5000));

        AwaySessionOptions requesterOptions;
        requesterOptions.receiveDir = requesterDir;
        requesterOptions.autoAcceptFiles = true;
        requesterOptions.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
        AwaySession requester(storeRequester, requesterOptions);

        AwayProtocol::AwayAction act;
        act.op = QStringLiteral("read_file");
        act.path = QStringLiteral("C:/x.txt");
        act.ok = true;
        act.extra.insert(QStringLiteral("argsText"), QStringLiteral("C:/x.txt"));
        int step = 0;
        int timeouts = 0;
        const AwayChatStreamPuller puller =
            [&](int, AwayChatPacket *out, QStringList *files) -> AwayChatStreamPull {
            if (step == 0) {
                ++step;
                AwayChatPacket d = meta;
                d.text = QStringLiteral("你好");
                d.reasoning = QStringLiteral("先回答");
                *out = d;
                return AwayChatStreamPull::Delta;
            }
            if (step == 1) {
                ++step;
                AwayChatPacket d = meta;
                d.text = QStringLiteral("你好，世界");
                d.reasoning = QStringLiteral("先回答\n完成");
                d.actions.append(act);
                *out = d;
                return AwayChatStreamPull::Delta;
            }
            if (step == 2) {
                ++step;
                // A new tool round clears the round text (not a prefix
                // extension) while reasoning keeps growing; the receiver must
                // apply the text reset without resending unchanged actions.
                AwayChatPacket d = meta;
                d.text = QStringLiteral("最终答复");
                d.reasoning = QStringLiteral("先回答\n完成\n再想");
                d.actions.append(act);
                *out = d;
                return AwayChatStreamPull::Delta;
            }
            if (timeouts++ == 0)
                return AwayChatStreamPull::Timeout;
            *out = meta;
            if (files)
                files->clear();
            return AwayChatStreamPull::Done;
        };
        AwayChatPacket sent;
        QString sendError;
        QVERIFY2(requester.runChatStreamSend(&socket, puller, &sent, &sendError),
                 qPrintable(sendError));
        QVERIFY(requester.peerSupportsChatStream());
        QCOMPARE(sent.messageId, messageId);
        socket.disconnectFromHost();
        server.join();

        QVERIFY2(executorRan, qPrintable(listenOutcome.error));
        QCOMPARE(handlerCalls, 0);
        QVERIFY(listenOutcome.chatReceived);
        QCOMPARE(listenOutcome.chat.sessionId, sessionId);
        QCOMPARE(listenOutcome.chat.messageId, messageId);
        QCOMPARE(listenOutcome.chat.via, QStringLiteral("courier"));
        QCOMPARE(listenOutcome.chat.text, meta.text);
        QCOMPARE(listenOutcome.chat.peerDeviceId, storeRequester.deviceId());
        QCOMPARE(deltas.size(), 3);
        QCOMPARE(deltas.at(0).text, QStringLiteral("你好"));
        QCOMPARE(deltas.at(0).reasoning, QStringLiteral("先回答"));
        QCOMPARE(deltas.at(0).messageId, messageId);
        QCOMPARE(deltas.at(0).sessionId, sessionId);
        QCOMPARE(deltas.at(1).text, QStringLiteral("你好，世界"));
        QCOMPARE(deltas.at(1).reasoning, QStringLiteral("先回答\n完成"));
        QCOMPARE(deltas.at(1).actions.size(), 1);
        QCOMPARE(deltas.at(1).actions.first().op, QStringLiteral("read_file"));
        QCOMPARE(deltas.at(1).actions.first().extra.value(QStringLiteral("argsText")).toString(),
                 QStringLiteral("C:/x.txt"));
        QCOMPARE(deltas.at(2).text, QStringLiteral("最终答复"));
        QCOMPARE(deltas.at(2).reasoning, QStringLiteral("先回答\n完成\n再想"));
        QCOMPARE(deltas.at(2).actions.size(), 1);
        QCOMPARE(deltas.at(2).actions.first().op, QStringLiteral("read_file"));
    }

    // Capability fallback: a peer that does not advertise chatStream is
    // rejected with peer_no_stream and never receives chatDelta frames.
    {
        std::mutex mutex;
        std::condition_variable cv;
        bool ready = false;
        quint16 port = 0;
        bool executorRan = false;
        AwayListenOutcome listenOutcome;
        std::thread server([&]() {
            QTcpServer srv;
            if (!srv.listen(QHostAddress::LocalHost, 0)) {
                std::lock_guard<std::mutex> lock(mutex);
                ready = true;
                cv.notify_all();
                return;
            }
            {
                std::lock_guard<std::mutex> lock(mutex);
                port = srv.serverPort();
                ready = true;
            }
            cv.notify_all();
            if (!srv.waitForNewConnection(10000))
                return;
            QTcpSocket *sock = srv.nextPendingConnection();
            if (!sock)
                return;
            AwaySessionOptions options;
            options.receiveDir = executorDir;
            options.autoAcceptFiles = true;
            options.advertiseChatStream = false;
            options.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
            AwaySession session(storeExecutor, options);
            executorRan = session.runExecutor(sock, AwayRequestHandler(), &listenOutcome);
            delete sock;
        });
        {
            std::unique_lock<std::mutex> lock(mutex);
            cv.wait(lock, [&]() { return ready; });
        }
        QVERIFY(port != 0);
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(socket.waitForConnected(5000));
        AwaySessionOptions requesterOptions;
        requesterOptions.receiveDir = requesterDir;
        requesterOptions.autoAcceptFiles = true;
        requesterOptions.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
        AwaySession requester(storeRequester, requesterOptions);
        AwayChatPacket sent;
        QString sendError;
        const bool ok = requester.runChatStreamSend(
            &socket,
            [&meta](int, AwayChatPacket *out, QStringList *) -> AwayChatStreamPull {
                *out = meta;
                return AwayChatStreamPull::Done;
            },
            &sent, &sendError);
        QVERIFY(!ok);
        QCOMPARE(requester.lastErrorCode(), QStringLiteral("peer_no_stream"));
        QVERIFY(!requester.peerSupportsChatStream());
        socket.disconnectFromHost();
        server.join();
        QVERIFY(!executorRan);
        QVERIFY(!listenOutcome.chatReceived);
    }
}

void TestCore::awaySessionLoopbackTransfer()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString base = dir.path();
    const QString cfgExecutor = QDir(base).filePath(QStringLiteral("cfg-executor"));
    const QString cfgRequester = QDir(base).filePath(QStringLiteral("cfg-requester"));
    NearbyStore storeExecutor(cfgExecutor);
    NearbyStore storeRequester(cfgRequester);
    QVERIFY(storeExecutor.load());
    QVERIFY(storeRequester.load());
    QVERIFY(storeExecutor.trustPeer(storeRequester.deviceId(), QStringLiteral("PC-B"),
                                    storeRequester.publicKeyBlob()));
    QVERIFY(storeRequester.trustPeer(storeExecutor.deviceId(), QStringLiteral("PC-A"),
                                     storeExecutor.publicKeyBlob()));

    const QString executorDir = QDir(base).filePath(QStringLiteral("recv-executor"));
    const QString requesterDir = QDir(base).filePath(QStringLiteral("recv-requester"));
    QVERIFY(QDir().mkpath(executorDir));
    QVERIFY(QDir().mkpath(requesterDir));

    const QString execSrc = QDir(base).filePath(QStringLiteral("exec-src"));
    const QString reqSrc = QDir(base).filePath(QStringLiteral("req-src"));
    QVERIFY(QDir().mkpath(execSrc));
    QVERIFY(QDir().mkpath(reqSrc));

    const QByteArray execConflictContent = awayTestData(120 * 1024 + 17, 0x1111u);
    const QByteArray execChineseContent = awayTestData(8193, 0x2222u);
    const QByteArray reqFileContent = awayTestData(160 * 1024 + 5, 0x3333u);
    const QByteArray reqChineseContent = awayTestData(7777, 0x4444u);

    const QString execConflictSrc = QDir(execSrc).filePath(QString::fromUtf8("结果.bin"));
    const QString execEmptySrc = QDir(execSrc).filePath(QString::fromUtf8("空.bin"));
    const QString execChineseSrc = QDir(execSrc).filePath(QString::fromUtf8("中文 报告.txt"));
    QVERIFY(writeTestFile(execConflictSrc, execConflictContent));
    QVERIFY(writeTestFile(execEmptySrc, QByteArray()));
    QVERIFY(writeTestFile(execChineseSrc, execChineseContent));

    const QString reqFileSrc = QDir(reqSrc).filePath(QStringLiteral("req.bin"));
    const QString reqEmptySrc = QDir(reqSrc).filePath(QStringLiteral("req-empty.bin"));
    const QString reqChineseSrc = QDir(reqSrc).filePath(QString::fromUtf8("req-中文.txt"));
    QVERIFY(writeTestFile(reqFileSrc, reqFileContent));
    QVERIFY(writeTestFile(reqEmptySrc, QByteArray()));
    QVERIFY(writeTestFile(reqChineseSrc, reqChineseContent));

    // Pre-existing file with the same name forces keep-both naming.
    QVERIFY(writeTestFile(QDir(requesterDir).filePath(QString::fromUtf8("结果.bin")),
                          QByteArrayLiteral("old-content")));

    const QStringList executorFiles = {execConflictSrc, execEmptySrc, execChineseSrc};
    const QStringList requesterFiles = {reqFileSrc, reqEmptySrc, reqChineseSrc};
    int progressSent = -1;
    const AwayRequestHandler handler = [&](const AwayProtocol::Envelope &request,
                                           AwaySession &session) -> AwayHandlerReply {
        Q_UNUSED(request);
        progressSent = session.sendProgress(QStringLiteral("处理中")) ? 1 : 0;
        QVector<AwayFileTransferResult> results;
        QString fileError;
        const bool ok = session.sendFiles(executorFiles, &results, &fileError);
        AwayHandlerReply reply;
        reply.ok = ok;
        reply.reply = ok ? QStringLiteral("已处理") : fileError;
        AwayProtocol::AwayAction action;
        action.op = QStringLiteral("send_files");
        action.path = executorFiles.join(QStringLiteral("; "));
        action.ok = ok;
        action.error = fileError;
        reply.actions.push_back(action);
        return reply;
    };

    const QString requestText = QStringLiteral("帮我整理并回传文件");
    const AwayLoopbackRun run = runAwayLoopback(storeExecutor, storeRequester, executorDir,
                                                requesterDir, requestText, requesterFiles,
                                                handler);
    QVERIFY2(run.executorRan, qPrintable(run.executor.error));
    QVERIFY2(run.requesterRan, qPrintable(run.requester.error));
    QVERIFY2(run.requester.ok, qPrintable(run.requester.error));
    QCOMPARE(progressSent, 1);
    QCOMPARE(run.requester.peerDeviceId, storeExecutor.deviceId());
    QCOMPARE(run.executor.request.peerDeviceId, storeRequester.deviceId());
    QCOMPARE(run.requester.replyText, QStringLiteral("已处理"));
    QVERIFY(run.requester.progressTexts.contains(QStringLiteral("处理中")));
    QVERIFY(!run.requester.summary.isEmpty());
    QVERIFY(!run.executor.request.summary.isEmpty());
    QVERIFY(run.executor.ok);
    QCOMPARE(run.executor.handledCount, 1);
    QCOMPARE(run.executor.request.requestText, requestText);
    QVERIFY(run.executor.request.ok);
    QVERIFY(!run.requester.actions.isEmpty());
    QCOMPARE(run.requester.actions.first().op, QStringLiteral("send_files"));
    QVERIFY(run.requester.actions.first().ok);
    QVERIFY(!run.executor.request.actions.isEmpty());
    QCOMPARE(run.executor.request.actions.first().op, QStringLiteral("send_files"));

    // Executor -> requester files: conflict keep-both, zero-byte, Chinese name.
    QFile oldFile(QDir(requesterDir).filePath(QString::fromUtf8("结果.bin")));
    QVERIFY(oldFile.open(QIODevice::ReadOnly));
    QCOMPARE(oldFile.readAll(), QByteArrayLiteral("old-content"));
    oldFile.close();
    const QString keptBoth = QDir(requesterDir).filePath(QString::fromUtf8("结果 (2).bin"));
    QVERIFY(QFileInfo::exists(keptBoth));
    {
        QFile file(keptBoth);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), execConflictContent);
    }
    const QString receivedEmpty = QDir(requesterDir).filePath(QString::fromUtf8("空.bin"));
    QVERIFY(QFileInfo::exists(receivedEmpty));
    QCOMPARE(QFileInfo(receivedEmpty).size(), qint64(0));
    const QString receivedChinese =
        QDir(requesterDir).filePath(QString::fromUtf8("中文 报告.txt"));
    QVERIFY(QFileInfo::exists(receivedChinese));
    {
        QFile file(receivedChinese);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), execChineseContent);
    }

    // Requester -> executor pre-request files.
    {
        QFile file(QDir(executorDir).filePath(QStringLiteral("req.bin")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), reqFileContent);
    }
    QVERIFY(QFileInfo::exists(QDir(executorDir).filePath(QStringLiteral("req-empty.bin"))));
    QCOMPARE(QFileInfo(QDir(executorDir).filePath(QStringLiteral("req-empty.bin"))).size(),
             qint64(0));
    {
        QFile file(QDir(executorDir).filePath(QString::fromUtf8("req-中文.txt")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), reqChineseContent);
    }
    QVERIFY(awayTenderPartFiles(requesterDir).isEmpty());
    QVERIFY(awayTenderPartFiles(executorDir).isEmpty());

    // File results carry direction/resume/sha256/path.
    bool foundIncomingConflict = false;
    bool foundOutgoingRequest = false;
    bool foundIncomingEmpty = false;
    for (const AwayFileTransferResult &result : run.requester.fileResults) {
        if (!result.outgoing && result.name == QString::fromUtf8("结果.bin")) {
            foundIncomingConflict = true;
            QVERIFY(result.ok);
            QCOMPARE(result.resumedFrom, quint64(0));
            QCOMPARE(QDir::cleanPath(result.path), QDir::cleanPath(keptBoth));
            QCOMPARE(result.sha256,
                     QString::fromLatin1(NearbyCrypto::sha256(execConflictContent).toHex()));
        }
        if (!result.outgoing && result.name == QString::fromUtf8("空.bin")) {
            foundIncomingEmpty = true;
            QVERIFY(result.ok);
            QCOMPARE(result.size, quint64(0));
            QCOMPARE(result.sha256,
                     QString::fromLatin1(NearbyCrypto::sha256(QByteArray()).toHex()));
        }
        if (result.outgoing && result.name == QStringLiteral("req.bin")) {
            foundOutgoingRequest = true;
            QVERIFY(result.ok);
            QCOMPARE(result.sha256,
                     QString::fromLatin1(NearbyCrypto::sha256(reqFileContent).toHex()));
        }
    }
    QVERIFY(foundIncomingConflict);
    QVERIFY(foundOutgoingRequest);
    QVERIFY(foundIncomingEmpty);
    QCOMPARE(run.requester.transfers.size(), 6);
    bool foundOutTransfer = false;
    bool foundInTransfer = false;
    for (const AwayProtocol::AwayTransfer &transfer : run.requester.transfers) {
        QCOMPARE(transfer.status, QStringLiteral("done"));
        if (transfer.direction == QLatin1String("out"))
            foundOutTransfer = true;
        if (transfer.direction == QLatin1String("in"))
            foundInTransfer = true;
    }
    QVERIFY(foundOutTransfer);
    QVERIFY(foundInTransfer);
    QCOMPARE(run.executor.request.transfers.size(), 6);
    QVERIFY(run.executor.request.fileResults.size() >= 6);
}

void TestCore::awaySessionUntrustedAndResume()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString base = dir.path();

    // ---- Untrusted peers are rejected before any request handling ----
    {
        NearbyStore storeA(QDir(base).filePath(QStringLiteral("untrusted-a")));
        NearbyStore storeB(QDir(base).filePath(QStringLiteral("untrusted-b")));
        QVERIFY(storeA.load());
        QVERIFY(storeB.load());
        bool handlerCalled = false;
        const AwayRequestHandler handler = [&](const AwayProtocol::Envelope &,
                                               AwaySession &) -> AwayHandlerReply {
            handlerCalled = true;
            AwayHandlerReply reply;
            reply.ok = true;
            reply.reply = QStringLiteral("should-not-run");
            return reply;
        };
        const AwayLoopbackRun run = runAwayLoopback(
            storeA, storeB, QDir(base).filePath(QStringLiteral("recv-a")),
            QDir(base).filePath(QStringLiteral("recv-b")), QStringLiteral("hello"), {},
            handler);
        QVERIFY(!run.requesterRan);
        QVERIFY(!run.executorRan);
        QVERIFY(!handlerCalled);
        QCOMPARE(run.requester.errorCode, QStringLiteral("untrusted"));
        QCOMPARE(run.executor.errorCode, QStringLiteral("untrusted"));
    }

    // ---- Known deviceId with a changed public key is rejected in handshake ----
    {
        NearbyStore storeA(QDir(base).filePath(QStringLiteral("mismatch-a")));
        NearbyStore storeB(QDir(base).filePath(QStringLiteral("mismatch-b")));
        QVERIFY(storeA.load());
        QVERIFY(storeB.load());
        QVERIFY(storeA.trustPeer(storeB.deviceId(), QStringLiteral("PC-B"),
                                 QByteArrayLiteral("different-public-key-blob")));
        QVERIFY(storeB.trustPeer(storeA.deviceId(), QStringLiteral("PC-A"),
                                 storeA.publicKeyBlob()));
        bool handlerCalled = false;
        const AwayRequestHandler handler = [&](const AwayProtocol::Envelope &,
                                               AwaySession &) -> AwayHandlerReply {
            handlerCalled = true;
            return AwayHandlerReply{};
        };
        const AwayLoopbackRun run = runAwayLoopback(
            storeA, storeB, QDir(base).filePath(QStringLiteral("recv-ma")),
            QDir(base).filePath(QStringLiteral("recv-mb")), QStringLiteral("hello"), {},
            handler);
        QVERIFY(!run.requesterRan);
        QVERIFY(!run.executorRan);
        QVERIFY(!handlerCalled);
        QVERIFY(run.executor.error.contains(QStringLiteral("公钥")));
    }

    // ---- Disconnect keeps .tender-part and retry resumes from the offset ----
    {
        NearbyStore storeExecutor(QDir(base).filePath(QStringLiteral("resume-executor")));
        NearbyStore storeRequester(QDir(base).filePath(QStringLiteral("resume-requester")));
        QVERIFY(storeExecutor.load());
        QVERIFY(storeRequester.load());
        QVERIFY(storeExecutor.trustPeer(storeRequester.deviceId(), QStringLiteral("PC-B"),
                                        storeRequester.publicKeyBlob()));
        QVERIFY(storeRequester.trustPeer(storeExecutor.deviceId(), QStringLiteral("PC-A"),
                                         storeExecutor.publicKeyBlob()));

        const QString srcDir = QDir(base).filePath(QStringLiteral("resume-src"));
        const QString executorDir = QDir(base).filePath(QStringLiteral("resume-recv-executor"));
        const QString requesterDir = QDir(base).filePath(QStringLiteral("resume-recv-requester"));
        QVERIFY(QDir().mkpath(srcDir));
        QVERIFY(QDir().mkpath(executorDir));
        QVERIFY(QDir().mkpath(requesterDir));
        const QByteArray content = awayTestData(9 * 1024 * 1024 + 321, 0x5555u);
        const QString fileName = QStringLiteral("big-resume.bin");
        const QString sourcePath = QDir(srcDir).filePath(fileName);
        QVERIFY(writeTestFile(sourcePath, content));

        const AwayRequestHandler handler = [](const AwayProtocol::Envelope &,
                                              AwaySession &) -> AwayHandlerReply {
            AwayHandlerReply reply;
            reply.ok = true;
            reply.reply = QStringLiteral("续传完成");
            return reply;
        };

        AwaySessionOptions firstRequester;
        firstRequester.failAfterBytes = 4ULL * 1024ULL * 1024ULL + 1024ULL;
        firstRequester.overallDeadlineMs = QDateTime::currentMSecsSinceEpoch() + 60000;
        const AwayLoopbackRun first = runAwayLoopback(
            storeExecutor, storeRequester, executorDir, requesterDir,
            QStringLiteral("传大文件"), QStringList{sourcePath}, handler, firstRequester);
        QVERIFY(!first.requesterRan);
        QVERIFY(!first.executorRan);
        QVERIFY(first.requester.error.contains(QStringLiteral("模拟网络中断")));

        const QString partPath = NearbyProtocol::partFilePath(executorDir, fileName);
        QVERIFY2(QFileInfo::exists(partPath), "partial .tender-part was not preserved");
        const quint64 partSize = quint64(QFileInfo(partPath).size());
        QVERIFY(partSize > 0);
        QVERIFY(partSize < quint64(content.size()));

        const AwayLoopbackRun second = runAwayLoopback(
            storeExecutor, storeRequester, executorDir, requesterDir,
            QStringLiteral("传大文件"), QStringList{sourcePath}, handler);
        QVERIFY2(second.executorRan, qPrintable(second.executor.error));
        QVERIFY2(second.requesterRan, qPrintable(second.requester.error));
        QVERIFY2(second.requester.ok, qPrintable(second.requester.error));
        QVERIFY2(second.executor.ok, qPrintable(second.executor.error));
        QCOMPARE(second.requester.replyText, QStringLiteral("续传完成"));

        bool resumedOut = false;
        for (const AwayFileTransferResult &result : second.requester.fileResults) {
            if (result.outgoing && result.name == fileName) {
                resumedOut = true;
                QVERIFY(result.ok);
                QCOMPARE(result.resumedFrom, partSize);
                QVERIFY(result.bytesOnWire < quint64(content.size()));
                QCOMPARE(result.sha256,
                         QString::fromLatin1(NearbyCrypto::sha256(content).toHex()));
            }
        }
        QVERIFY(resumedOut);
        bool resumedIn = false;
        for (const AwayFileTransferResult &result : second.executor.request.fileResults) {
            if (!result.outgoing && result.name == fileName) {
                resumedIn = true;
                QVERIFY(result.ok);
                QCOMPARE(result.resumedFrom, partSize);
                QCOMPARE(result.sha256,
                         QString::fromLatin1(NearbyCrypto::sha256(content).toHex()));
            }
        }
        QVERIFY(resumedIn);

        const QString finalPath = QDir(executorDir).filePath(fileName);
        QVERIFY(QFileInfo::exists(finalPath));
        QCOMPARE(quint64(QFileInfo(finalPath).size()), quint64(content.size()));
        NearbyCrypto::Sha256 hasher;
        {
            QFile file(finalPath);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QByteArray buffer(1024 * 1024, Qt::Uninitialized);
            while (true) {
                const qint64 n = file.read(buffer.data(), buffer.size());
                if (n <= 0)
                    break;
                hasher.update(buffer.left(int(n)));
            }
        }
        QCOMPARE(QString::fromLatin1(hasher.finish().toHex()),
                 QString::fromLatin1(NearbyCrypto::sha256(content).toHex()));
        QVERIFY(awayTenderPartFiles(executorDir).isEmpty());
    }
}

void TestCore::awaySessionExpectedPeerRateLimitAndReject()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString base = dir.path();

    // ---- Requester rejects a trusted-but-wrong peer before sending request ----
    {
        NearbyStore storeA(QDir(base).filePath(QStringLiteral("peer-a")));
        NearbyStore storeB(QDir(base).filePath(QStringLiteral("peer-b")));
        QVERIFY(storeA.load());
        QVERIFY(storeB.load());
        QVERIFY(storeA.trustPeer(storeB.deviceId(), QStringLiteral("PC-B"),
                                 storeB.publicKeyBlob()));
        QVERIFY(storeB.trustPeer(storeA.deviceId(), QStringLiteral("PC-A"),
                                 storeA.publicKeyBlob()));
        int handlerCalls = 0;
        const AwayRequestHandler handler = [&](const AwayProtocol::Envelope &,
                                               AwaySession &) -> AwayHandlerReply {
            ++handlerCalls;
            AwayHandlerReply reply;
            reply.ok = true;
            reply.reply = QStringLiteral("should-not-run");
            return reply;
        };
        AwaySessionOptions requesterExtra;
        requesterExtra.expectedPeerDeviceId = QStringLiteral("00000000deadbeef");
        const AwayLoopbackRun run = runAwayLoopback(
            storeA, storeB, QDir(base).filePath(QStringLiteral("recv-pa")),
            QDir(base).filePath(QStringLiteral("recv-pb")), QStringLiteral("hello"), {},
            handler, requesterExtra);
        QVERIFY(!run.requesterRan);
        QVERIFY(!run.executorRan);
        QCOMPARE(run.requester.errorCode, QStringLiteral("peer_mismatch"));
        QCOMPARE(run.executor.errorCode, QStringLiteral("peer_mismatch"));
        QCOMPARE(handlerCalls, 0);
    }

    // ---- Untrusted device triggers onRejected with its authenticated deviceId ----
    {
        NearbyStore storeA(QDir(base).filePath(QStringLiteral("untrusted-a2")));
        NearbyStore storeB(QDir(base).filePath(QStringLiteral("untrusted-b2")));
        QVERIFY(storeA.load());
        QVERIFY(storeB.load());
        QString rejectedPeer;
        QString rejectedCode;
        AwaySessionCallbacks executorCallbacks;
        executorCallbacks.onRejected = [&](const QString &peerDeviceId, const QString &,
                                           const QString &errorCode, const QString &) {
            rejectedPeer = peerDeviceId;
            rejectedCode = errorCode;
        };
        const AwayRequestHandler handler = [&](const AwayProtocol::Envelope &,
                                               AwaySession &) -> AwayHandlerReply {
            return AwayHandlerReply{};
        };
        const AwayLoopbackRun run = runAwayLoopback(
            storeA, storeB, QDir(base).filePath(QStringLiteral("recv-ua2")),
            QDir(base).filePath(QStringLiteral("recv-ub2")), QStringLiteral("hello"), {},
            handler, AwaySessionOptions(), executorCallbacks);
        QVERIFY(!run.requesterRan);
        QVERIFY(!run.executorRan);
        QCOMPARE(run.requester.errorCode, QStringLiteral("untrusted"));
        QCOMPARE(run.executor.errorCode, QStringLiteral("untrusted"));
        QCOMPARE(rejectedPeer, storeB.deviceId());
        QCOMPARE(rejectedCode, QStringLiteral("untrusted"));
    }

    // ---- Per-peer exchange limit: second exchange in the window is rate limited ----
    {
        NearbyStore storeA(QDir(base).filePath(QStringLiteral("rate-a")));
        NearbyStore storeB(QDir(base).filePath(QStringLiteral("rate-b")));
        QVERIFY(storeA.load());
        QVERIFY(storeB.load());
        QVERIFY(storeA.trustPeer(storeB.deviceId(), QStringLiteral("PC-B"),
                                 storeB.publicKeyBlob()));
        QVERIFY(storeB.trustPeer(storeA.deviceId(), QStringLiteral("PC-A"),
                                 storeA.publicKeyBlob()));
        int handlerCalls = 0;
        const AwayRequestHandler handler = [&](const AwayProtocol::Envelope &,
                                               AwaySession &) -> AwayHandlerReply {
            ++handlerCalls;
            AwayHandlerReply reply;
            reply.ok = true;
            reply.reply = QStringLiteral("ok");
            return reply;
        };
        AwayProtocol::PeerRateLimiter limiter(1, 30, 1, AwayProtocol::kRateWindowMs);
        QString rejectedCode;
        AwaySessionCallbacks executorCallbacks;
        executorCallbacks.onRejected = [&](const QString &, const QString &,
                                           const QString &errorCode, const QString &) {
            rejectedCode = errorCode;
        };
        AwaySessionOptions executorExtra;
        executorExtra.rateLimiter = &limiter;
        const AwayLoopbackRun first = runAwayLoopback(
            storeA, storeB, QDir(base).filePath(QStringLiteral("recv-ra")),
            QDir(base).filePath(QStringLiteral("recv-rb")), QStringLiteral("one"), {},
            handler, AwaySessionOptions(), executorCallbacks, executorExtra);
        QVERIFY2(first.requesterRan, qPrintable(first.requester.error));
        QVERIFY(first.requester.ok);
        QVERIFY(first.executorRan);
        QCOMPARE(handlerCalls, 1);
        QCOMPARE(limiter.activeExchanges(storeB.deviceId()), 0);
        QCOMPARE(limiter.exchangeCountInWindow(storeB.deviceId(),
                                               QDateTime::currentMSecsSinceEpoch()),
                 1);

        const AwayLoopbackRun second = runAwayLoopback(
            storeA, storeB, QDir(base).filePath(QStringLiteral("recv-ra")),
            QDir(base).filePath(QStringLiteral("recv-rb")), QStringLiteral("two"), {},
            handler, AwaySessionOptions(), executorCallbacks, executorExtra);
        QVERIFY(!second.requesterRan);
        QVERIFY(!second.executorRan);
        QCOMPARE(second.requester.errorCode, QStringLiteral("rate_limited"));
        QCOMPARE(second.executor.errorCode, QStringLiteral("rate_limited"));
        QCOMPARE(rejectedCode, QStringLiteral("rate_limited"));
        QCOMPARE(handlerCalls, 1);
    }

    // ---- Per-peer control-message limit rejects the inbound request ----
    {
        NearbyStore storeA(QDir(base).filePath(QStringLiteral("ctrl-a")));
        NearbyStore storeB(QDir(base).filePath(QStringLiteral("ctrl-b")));
        QVERIFY(storeA.load());
        QVERIFY(storeB.load());
        QVERIFY(storeA.trustPeer(storeB.deviceId(), QStringLiteral("PC-B"),
                                 storeB.publicKeyBlob()));
        QVERIFY(storeB.trustPeer(storeA.deviceId(), QStringLiteral("PC-A"),
                                 storeA.publicKeyBlob()));
        int handlerCalls = 0;
        const AwayRequestHandler handler = [&](const AwayProtocol::Envelope &,
                                               AwaySession &) -> AwayHandlerReply {
            ++handlerCalls;
            AwayHandlerReply reply;
            reply.ok = true;
            reply.reply = QStringLiteral("should-not-run");
            return reply;
        };
        // tryOpenExchange consumes the 1 control slot; the request is the 2nd.
        AwayProtocol::PeerRateLimiter limiter(6, 1, 1, AwayProtocol::kRateWindowMs);
        AwaySessionOptions executorExtra;
        executorExtra.rateLimiter = &limiter;
        const AwayLoopbackRun run = runAwayLoopback(
            storeA, storeB, QDir(base).filePath(QStringLiteral("recv-ca")),
            QDir(base).filePath(QStringLiteral("recv-cb")), QStringLiteral("hello"), {},
            handler, AwaySessionOptions(), AwaySessionCallbacks(), executorExtra);
        QVERIFY(!run.executorRan);
        QCOMPARE(run.executor.errorCode, QStringLiteral("rate_limited"));
        QVERIFY2(run.requesterRan || run.requester.errorCode == QLatin1String("rate_limited"),
                 qPrintable(run.requester.error));
        QVERIFY(!run.requester.ok);
        QCOMPARE(run.requester.errorCode, QStringLiteral("rate_limited"));
        QCOMPARE(handlerCalls, 0);
    }
}

void TestCore::awayToolsPathAndReadWrite()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    const QString root = QDir::toNativeSeparators(dataDir.path());
    auto p = [&root](const QString &rel) { return root + QStringLiteral("\\") + rel; };

    AwayToolContext ctx;
    ctx.configDir = configDir.path();
    ctx.exchangeId = QStringLiteral("0123456789abcdef");
    ctx.peer = QStringLiteral("测试电脑");
    ctx.backupBeforeWrite = true;

    // ---- path resolution ----
    const QString userProfile = qEnvironmentVariable("USERPROFILE");
    QVERIFY(!userProfile.isEmpty());
    const QString envResolved =
        AwayTools::resolvePath(QStringLiteral("%USERPROFILE%\\away-probe.txt"));
    QCOMPARE(QDir::cleanPath(envResolved).toLower(),
             QDir::cleanPath(QDir::toNativeSeparators(userProfile)
                             + QStringLiteral("\\away-probe.txt"))
                 .toLower());
    const QString tildeResolved = AwayTools::resolvePath(QStringLiteral("~"));
    QVERIFY(!tildeResolved.isEmpty());
    QCOMPARE(QDir::cleanPath(tildeResolved).toLower(),
             QDir::cleanPath(QDir::toNativeSeparators(QDir::homePath())).toLower());
    const QString relResolved = AwayTools::resolvePath(QStringLiteral("away-probe.txt"));
    QVERIFY(relResolved.toLower().startsWith(
        QDir::toNativeSeparators(QDir::cleanPath(QDir::toNativeSeparators(QDir::homePath())))
            .toLower()));
    QString pathErr;
    QVERIFY(AwayTools::resolvePath(QStringLiteral("   "), &pathErr).isEmpty());
    QVERIFY(!pathErr.isEmpty());

    // ---- write create (UTF-8 Chinese) ----
    const QString notePath = p(QString::fromUtf8("笔记.txt"));
    QJsonObject args;
    args.insert(QStringLiteral("path"), notePath);
    args.insert(QStringLiteral("content"), QString::fromUtf8("你好 Tender"));
    AwayProtocol::AwayAction action;
    QJsonObject r = AwayTools::execute(QStringLiteral("write_file"), args, ctx, &action);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QCOMPARE(action.op, QStringLiteral("write_file"));
    QVERIFY(action.ok);
    QVERIFY(action.path.endsWith(QString::fromUtf8("笔记.txt")));
    QVERIFY(QFileInfo::exists(notePath));

    // create on existing -> exists, untouched
    r = AwayTools::execute(QStringLiteral("write_file"), args, ctx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("exists"));

    // read text
    QJsonObject readArgs;
    readArgs.insert(QStringLiteral("path"), notePath);
    r = AwayTools::execute(QStringLiteral("read_file"), readArgs, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("encoding")).toString(), QStringLiteral("utf8"));
    QCOMPARE(r.value(QStringLiteral("text")).toString(), QString::fromUtf8("你好 Tender"));
    QCOMPARE(r.value(QStringLiteral("truncated")).toBool(), false);
    QVERIFY(r.value(QStringLiteral("eof")).toBool());

    // createParents
    const QString nested = p(QString::fromUtf8("子目录\\深一层\\a.txt"));
    QJsonObject nestedArgs;
    nestedArgs.insert(QStringLiteral("path"), nested);
    nestedArgs.insert(QStringLiteral("content"), QStringLiteral("x"));
    r = AwayTools::execute(QStringLiteral("write_file"), nestedArgs, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("parent_missing"));
    nestedArgs.insert(QStringLiteral("createParents"), true);
    r = AwayTools::execute(QStringLiteral("write_file"), nestedArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QVERIFY(QFileInfo::exists(nested));

    // overwrite with pre-write backup
    QJsonObject overwriteArgs;
    overwriteArgs.insert(QStringLiteral("path"), notePath);
    overwriteArgs.insert(QStringLiteral("content"), QStringLiteral("second"));
    overwriteArgs.insert(QStringLiteral("mode"), QStringLiteral("overwrite"));
    r = AwayTools::execute(QStringLiteral("write_file"), overwriteArgs, ctx, &action);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    const QString backup1 = r.value(QStringLiteral("backupPath")).toString();
    QVERIFY(!backup1.isEmpty());
    QVERIFY(QFileInfo::exists(backup1));
    QVERIFY(!action.backupPath.isEmpty());
    {
        QFile bf(backup1);
        QVERIFY(bf.open(QIODevice::ReadOnly));
        QCOMPARE(bf.readAll(), QByteArray("你好 Tender"));
    }
    AwayBackupItem item;
    QVERIFY2(AwayBackup::readManifest(QFileInfo(backup1).absolutePath(), &item),
             "backup manifest readable");
    QCOMPARE(item.op, QStringLiteral("write_file:overwrite"));
    QCOMPARE(item.exchangeId, ctx.exchangeId);
    QCOMPARE(QDir::toNativeSeparators(item.originalPath).toLower(), notePath.toLower());
    {
        QFile nf(notePath);
        QVERIFY(nf.open(QIODevice::ReadOnly));
        QCOMPARE(nf.readAll(), QByteArray("second"));
    }

    // append with pre-write backup
    QJsonObject appendArgs;
    appendArgs.insert(QStringLiteral("path"), notePath);
    appendArgs.insert(QStringLiteral("content"), QStringLiteral("+append"));
    appendArgs.insert(QStringLiteral("mode"), QStringLiteral("append"));
    r = AwayTools::execute(QStringLiteral("write_file"), appendArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    const QString backup2 = r.value(QStringLiteral("backupPath")).toString();
    QVERIFY(!backup2.isEmpty());
    {
        QFile bf(backup2);
        QVERIFY(bf.open(QIODevice::ReadOnly));
        QCOMPARE(bf.readAll(), QByteArray("second"));
        QFile nf(notePath);
        QVERIFY(nf.open(QIODevice::ReadOnly));
        QCOMPARE(nf.readAll(), QByteArray("second+append"));
    }

    // ---- base64 binary write/read ----
    QByteArray bin;
    bin.append('\0');
    bin.append('\x01');
    bin.append('\x02');
    bin.append("\xFF", 1);
    const QString binPath = p(QString::fromUtf8("数据.bin"));
    QJsonObject binArgs;
    binArgs.insert(QStringLiteral("path"), binPath);
    binArgs.insert(QStringLiteral("content"), QString::fromLatin1(bin.toBase64()));
    binArgs.insert(QStringLiteral("encoding"), QStringLiteral("base64"));
    r = AwayTools::execute(QStringLiteral("write_file"), binArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QJsonObject binRead;
    binRead.insert(QStringLiteral("path"), binPath);
    r = AwayTools::execute(QStringLiteral("read_file"), binRead, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("encoding")).toString(), QStringLiteral("base64"));
    QCOMPARE(QByteArray::fromBase64(r.value(QStringLiteral("base64")).toString().toLatin1()), bin);
    QCOMPARE(r.value(QStringLiteral("bytesRead")).toInt(), int(bin.size()));
    binArgs.insert(QStringLiteral("content"), QStringLiteral("@@@not-base64@@@"));
    binArgs.insert(QStringLiteral("path"), p(QStringLiteral("bad.bin")));
    r = AwayTools::execute(QStringLiteral("write_file"), binArgs, ctx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("invalid_argument"));

    // ---- read offsets / truncation ----
    const QByteArray big = QByteArray("0123456789").repeated(20);
    QJsonObject bigArgs;
    bigArgs.insert(QStringLiteral("path"), p(QStringLiteral("big.txt")));
    bigArgs.insert(QStringLiteral("content"), QString::fromLatin1(big));
    r = AwayTools::execute(QStringLiteral("write_file"), bigArgs, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QJsonObject bigRead;
    bigRead.insert(QStringLiteral("path"), p(QStringLiteral("big.txt")));
    bigRead.insert(QStringLiteral("maxBytes"), 50);
    r = AwayTools::execute(QStringLiteral("read_file"), bigRead, ctx);
    QCOMPARE(r.value(QStringLiteral("text")).toString().toLatin1(), big.left(50));
    QCOMPARE(r.value(QStringLiteral("bytesRead")).toInt(), 50);
    QVERIFY(r.value(QStringLiteral("truncated")).toBool());
    bigRead.insert(QStringLiteral("offset"), 50);
    r = AwayTools::execute(QStringLiteral("read_file"), bigRead, ctx);
    QCOMPARE(r.value(QStringLiteral("text")).toString().toLatin1(), big.mid(50, 50));
    QVERIFY(r.value(QStringLiteral("truncated")).toBool());
    bigRead.insert(QStringLiteral("offset"), 1000);
    r = AwayTools::execute(QStringLiteral("read_file"), bigRead, ctx);
    QCOMPARE(r.value(QStringLiteral("bytesRead")).toInt(), 0);
    QVERIFY(r.value(QStringLiteral("eof")).toBool());
    QCOMPARE(r.value(QStringLiteral("truncated")).toBool(), false);
    bigRead.remove(QStringLiteral("offset"));
    bigRead.insert(QStringLiteral("maxBytes"), 200000);
    r = AwayTools::execute(QStringLiteral("read_file"), bigRead, ctx);
    QCOMPARE(r.value(QStringLiteral("bytesRead")).toInt(), int(big.size()));
    QCOMPARE(r.value(QStringLiteral("truncated")).toBool(), false);

    // ---- docx text extraction (OOXML zip -> word/document.xml) ----
    const QString docxPath = p(QStringLiteral("report.docx"));
    const QByteArray docXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:body>"
        "<w:p><w:r><w:t>Hello </w:t></w:r><w:r><w:t>docx</w:t></w:r></w:p>"
        "<w:p><w:r><w:t xml:space=\"preserve\">第二段 </w:t></w:r><w:r><w:tab/><w:t>带制表</w:t></w:r></w:p>"
        "<w:p><w:r><w:delText>已删除</w:delText><w:t>保留</w:t></w:r></w:p>"
        "<w:tbl><w:tr><w:tc><w:p><w:r><w:t>单元格A</w:t></w:r></w:p></w:tc>"
        "<w:tc><w:p><w:r><w:t>单元格B</w:t></w:r></w:p></w:tc></w:tr></w:tbl>"
        "<w:p/><w:sectPr/></w:body></w:document>";
    {
        QZipWriter writer(docxPath);
        writer.addFile(QStringLiteral("word/document.xml"), docXml);
        writer.close();
    }
    QJsonObject docxRead;
    docxRead.insert(QStringLiteral("path"), docxPath);
    r = AwayTools::execute(QStringLiteral("read_file"), docxRead, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QCOMPARE(r.value(QStringLiteral("format")).toString(), QStringLiteral("docx"));
    QCOMPARE(r.value(QStringLiteral("encoding")).toString(), QStringLiteral("utf8"));
    const QString expectedDocx =
        QStringLiteral("Hello docx\n第二段 \t带制表\n保留\n单元格A\n单元格B");
    QCOMPARE(r.value(QStringLiteral("text")).toString(), expectedDocx);
    QCOMPARE(r.value(QStringLiteral("bytesRead")).toInt(), expectedDocx.toUtf8().size());
    QCOMPARE(r.value(QStringLiteral("size")).toInt(), expectedDocx.toUtf8().size());
    QVERIFY(r.value(QStringLiteral("sourceSize")).toInt() > 0);
    QVERIFY(r.value(QStringLiteral("eof")).toBool());
    QCOMPARE(r.value(QStringLiteral("truncated")).toBool(), false);
    docxRead.insert(QStringLiteral("maxBytes"), 8);
    r = AwayTools::execute(QStringLiteral("read_file"), docxRead, ctx);
    QCOMPARE(r.value(QStringLiteral("text")).toString(), QStringLiteral("Hello do"));
    QVERIFY(r.value(QStringLiteral("truncated")).toBool());
    docxRead.remove(QStringLiteral("maxBytes"));
    const QString badDocx = p(QStringLiteral("bad.docx"));
    QVERIFY(writeTestFile(badDocx, "not a zip"));
    QJsonObject badDocxRead;
    badDocxRead.insert(QStringLiteral("path"), badDocx);
    r = AwayTools::execute(QStringLiteral("read_file"), badDocxRead, ctx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("invalid_docx"));

    // ---- read errors ----
    QJsonObject missingRead;
    missingRead.insert(QStringLiteral("path"), p(QStringLiteral("missing.txt")));
    r = AwayTools::execute(QStringLiteral("read_file"), missingRead, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("not_found"));
    QJsonObject dirRead;
    dirRead.insert(QStringLiteral("path"), root);
    r = AwayTools::execute(QStringLiteral("read_file"), dirRead, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("is_directory"));

    // ---- read-only overwrite is rejected (access denied), backup failure aborts ----
    const QString roPath = p(QStringLiteral("ro.txt"));
    QVERIFY(writeTestFile(roPath, "ro"));
    QVERIFY(SetFileAttributesW(QDir::toNativeSeparators(roPath).toStdWString().c_str(),
                               FILE_ATTRIBUTE_READONLY));
    {
        QJsonObject roArgs;
        roArgs.insert(QStringLiteral("path"), roPath);
        roArgs.insert(QStringLiteral("content"), QStringLiteral("new"));
        roArgs.insert(QStringLiteral("mode"), QStringLiteral("overwrite"));
        r = AwayTools::execute(QStringLiteral("write_file"), roArgs, ctx);
        QVERIFY(!r.value(QStringLiteral("ok")).toBool());
        QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("access_denied"));
        QFile roFile(roPath);
        QVERIFY(roFile.open(QIODevice::ReadOnly));
        QCOMPARE(roFile.readAll(), QByteArray("ro"));
    }
    QVERIFY(SetFileAttributesW(QDir::toNativeSeparators(roPath).toStdWString().c_str(),
                               FILE_ATTRIBUTE_NORMAL));

    QTemporaryDir badConfigDir;
    QVERIFY(badConfigDir.isValid());
    QVERIFY(writeTestFile(QDir(badConfigDir.path()).filePath(QStringLiteral("away-backup")),
                          QByteArrayLiteral("blocker")));
    AwayToolContext badCtx = ctx;
    badCtx.configDir = badConfigDir.path();
    const QString guardedPath = p(QStringLiteral("guarded.txt"));
    QVERIFY(writeTestFile(guardedPath, "old"));
    {
        QJsonObject guardedArgs;
        guardedArgs.insert(QStringLiteral("path"), guardedPath);
        guardedArgs.insert(QStringLiteral("content"), QStringLiteral("new"));
        guardedArgs.insert(QStringLiteral("mode"), QStringLiteral("overwrite"));
        r = AwayTools::execute(QStringLiteral("write_file"), guardedArgs, badCtx);
        QVERIFY(!r.value(QStringLiteral("ok")).toBool());
        QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("backup_failed"));
        QFile guardedFile(guardedPath);
        QVERIFY(guardedFile.open(QIODevice::ReadOnly));
        QCOMPARE(guardedFile.readAll(), QByteArray("old"));
    }

    // ---- list_directory / stat_path / create_directory ----
    const QString listDir = p(QStringLiteral("listing"));
    QVERIFY(QDir().mkpath(listDir + QStringLiteral("\\sub")));
    QVERIFY(writeTestFile(listDir + QStringLiteral("\\one.txt"), QByteArrayLiteral("hello")));
    QJsonObject listArgs;
    listArgs.insert(QStringLiteral("path"), listDir);
    r = AwayTools::execute(QStringLiteral("list_directory"), listArgs, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("count")).toInt(), 2);
    {
        const QJsonArray entries = r.value(QStringLiteral("entries")).toArray();
        bool sawFile = false;
        bool sawDir = false;
        for (const QJsonValue &value : entries) {
            const QJsonObject entry = value.toObject();
            if (entry.value(QStringLiteral("name")).toString() == QLatin1String("one.txt")) {
                sawFile = true;
                QCOMPARE(entry.value(QStringLiteral("type")).toString(), QStringLiteral("file"));
                QCOMPARE(entry.value(QStringLiteral("size")).toInt(), 5);
                QVERIFY(!entry.value(QStringLiteral("mtime")).toString().isEmpty());
            } else if (entry.value(QStringLiteral("name")).toString()
                       == QLatin1String("sub")) {
                sawDir = true;
                QCOMPARE(entry.value(QStringLiteral("type")).toString(),
                         QStringLiteral("directory"));
            }
        }
        QVERIFY(sawFile);
        QVERIFY(sawDir);
    }
    listArgs.insert(QStringLiteral("path"), p(QStringLiteral("big.txt")));
    r = AwayTools::execute(QStringLiteral("list_directory"), listArgs, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("not_a_directory"));

    QJsonObject statArgs;
    statArgs.insert(QStringLiteral("path"), p(QStringLiteral("big.txt")));
    r = AwayTools::execute(QStringLiteral("stat_path"), statArgs, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QVERIFY(r.value(QStringLiteral("exists")).toBool());
    QCOMPARE(r.value(QStringLiteral("type")).toString(), QStringLiteral("file"));
    QCOMPARE(r.value(QStringLiteral("size")).toInt(), int(big.size()));
    QCOMPARE(r.value(QStringLiteral("readonly")).toBool(), false);
    QVERIFY(r.value(QStringLiteral("hidden")).isBool());
    statArgs.insert(QStringLiteral("path"), root);
    r = AwayTools::execute(QStringLiteral("stat_path"), statArgs, ctx);
    QCOMPARE(r.value(QStringLiteral("type")).toString(), QStringLiteral("directory"));
    statArgs.insert(QStringLiteral("path"), p(QStringLiteral("does-not-exist")));
    r = AwayTools::execute(QStringLiteral("stat_path"), statArgs, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("exists")).toBool(), false);

    const QString createDir = p(QString::fromUtf8("新建\\嵌套目录"));
    QJsonObject cdArgs;
    cdArgs.insert(QStringLiteral("path"), createDir);
    r = AwayTools::execute(QStringLiteral("create_directory"), cdArgs, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("created")).toBool(), true);
    r = AwayTools::execute(QStringLiteral("create_directory"), cdArgs, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("created")).toBool(), false);
    cdArgs.insert(QStringLiteral("path"), p(QStringLiteral("big.txt")));
    r = AwayTools::execute(QStringLiteral("create_directory"), cdArgs, ctx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("exists"));

    // ---- long path (\\?\\) ----
    QString longPath = QStringLiteral("\\\\?\\") + root;
    for (int i = 0; i < 4; ++i)
        longPath += QStringLiteral("\\") + QString(60, QChar(QLatin1Char('a' + i)));
    QVERIFY(longPath.size() > 260);
    const QString longFile = longPath + QString::fromUtf8("\\深文件.txt");
    QJsonObject longArgs;
    longArgs.insert(QStringLiteral("path"), longFile);
    longArgs.insert(QStringLiteral("content"), QStringLiteral("long"));
    longArgs.insert(QStringLiteral("createParents"), true);
    r = AwayTools::execute(QStringLiteral("write_file"), longArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QJsonObject longRead;
    longRead.insert(QStringLiteral("path"), longFile);
    r = AwayTools::execute(QStringLiteral("read_file"), longRead, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QCOMPARE(r.value(QStringLiteral("text")).toString(), QStringLiteral("long"));
    QJsonObject longStat;
    longStat.insert(QStringLiteral("path"), longFile);
    r = AwayTools::execute(QStringLiteral("stat_path"), longStat, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QVERIFY(r.value(QStringLiteral("exists")).toBool());
    // Remove the deep tree before QTemporaryDir teardown.
    {
        AwayToolContext noBackupCtx = ctx;
        noBackupCtx.backupBeforeWrite = false;
        QJsonObject delLong;
        delLong.insert(QStringLiteral("path"), longPath);
        delLong.insert(QStringLiteral("permanent"), true);
        r = AwayTools::execute(QStringLiteral("delete_path"), delLong, noBackupCtx);
        QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
                 qPrintable(r.value(QStringLiteral("message")).toString()));
    }

    // ---- audit log (no file contents, has ops) ----
    const QString auditPath = QDir(configDir.path()).filePath(QStringLiteral("away-audit.jsonl"));
    QVERIFY(QFileInfo::exists(auditPath));
    QFile auditFile(auditPath);
    QVERIFY(auditFile.open(QIODevice::ReadOnly));
    const QByteArray audit = auditFile.readAll();
    QVERIFY(audit.contains("\"op\":\"write_file\""));
    QVERIFY(audit.contains("\"op\":\"read_file\""));
    QVERIFY(audit.contains("\"exchangeId\":\"0123456789abcdef\""));
    QVERIFY(!audit.contains("你好 Tender"));
    QVERIFY(!audit.contains("second+append"));
}

void TestCore::awayToolsMoveCopyRenameDelete()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    const QString root = QDir::toNativeSeparators(dataDir.path());
    auto p = [&root](const QString &rel) { return root + QStringLiteral("\\") + rel; };

    AwayToolContext ctx;
    ctx.configDir = configDir.path();
    ctx.exchangeId = QStringLiteral("fedcba9876543210");
    ctx.peer = QStringLiteral("测试电脑");
    ctx.backupBeforeWrite = true;

    const QString srcDir = p(QStringLiteral("src"));
    QVERIFY(QDir().mkpath(srcDir + QStringLiteral("\\sub")));
    QVERIFY(writeTestFile(srcDir + QStringLiteral("\\a.txt"), "alpha"));
    QVERIFY(writeTestFile(srcDir + QStringLiteral("\\sub\\b.txt"), "beta"));

    // ---- copy file ----
    QJsonObject args;
    args.insert(QStringLiteral("src"), srcDir + QStringLiteral("\\a.txt"));
    args.insert(QStringLiteral("dst"), p(QStringLiteral("copy-a.txt")));
    QJsonObject r = AwayTools::execute(QStringLiteral("copy_path"), args, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    {
        QFile f(p(QStringLiteral("copy-a.txt")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("alpha"));
    }
    // exists without overwrite
    r = AwayTools::execute(QStringLiteral("copy_path"), args, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("exists"));
    // overwrite with backup of old target
    QVERIFY(writeTestFile(p(QStringLiteral("copy-a.txt")), "old-copy"));
    args.insert(QStringLiteral("overwrite"), true);
    r = AwayTools::execute(QStringLiteral("copy_path"), args, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    const QString copyBackup = r.value(QStringLiteral("backupPath")).toString();
    QVERIFY(!copyBackup.isEmpty());
    {
        QFile bf(copyBackup);
        QVERIFY(bf.open(QIODevice::ReadOnly));
        QCOMPARE(bf.readAll(), QByteArray("old-copy"));
        QFile nf(p(QStringLiteral("copy-a.txt")));
        QVERIFY(nf.open(QIODevice::ReadOnly));
        QCOMPARE(nf.readAll(), QByteArray("alpha"));
    }
    // copy to missing parent
    args.insert(QStringLiteral("src"), srcDir + QStringLiteral("\\a.txt"));
    args.insert(QStringLiteral("dst"), p(QStringLiteral("no-such-dir\\a.txt")));
    args.remove(QStringLiteral("overwrite"));
    r = AwayTools::execute(QStringLiteral("copy_path"), args, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("parent_missing"));

    // ---- copy directory recursively ----
    QJsonObject dirCopy;
    dirCopy.insert(QStringLiteral("src"), srcDir);
    dirCopy.insert(QStringLiteral("dst"), p(QStringLiteral("copy-dir")));
    r = AwayTools::execute(QStringLiteral("copy_path"), dirCopy, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QCOMPARE(r.value(QStringLiteral("files")).toInt(), 2);
    QVERIFY(QFileInfo::exists(p(QStringLiteral("copy-dir\\sub\\b.txt"))));
    // copy dir into itself
    dirCopy.insert(QStringLiteral("dst"), srcDir + QStringLiteral("\\inner"));
    r = AwayTools::execute(QStringLiteral("copy_path"), dirCopy, ctx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("invalid_argument"));

    // ---- move file ----
    QJsonObject moveArgs;
    moveArgs.insert(QStringLiteral("src"), p(QStringLiteral("copy-a.txt")));
    moveArgs.insert(QStringLiteral("dst"), p(QStringLiteral("moved-a.txt")));
    r = AwayTools::execute(QStringLiteral("move_path"), moveArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QVERIFY(!QFileInfo::exists(p(QStringLiteral("copy-a.txt"))));
    QVERIFY(QFileInfo::exists(p(QStringLiteral("moved-a.txt"))));
    // target exists without overwrite
    QVERIFY(writeTestFile(p(QStringLiteral("target.txt")), "target"));
    moveArgs.insert(QStringLiteral("src"), p(QStringLiteral("moved-a.txt")));
    moveArgs.insert(QStringLiteral("dst"), p(QStringLiteral("target.txt")));
    r = AwayTools::execute(QStringLiteral("move_path"), moveArgs, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("exists"));
    QVERIFY(QFileInfo::exists(p(QStringLiteral("moved-a.txt"))));
    // overwrite target with backup
    moveArgs.insert(QStringLiteral("overwrite"), true);
    r = AwayTools::execute(QStringLiteral("move_path"), moveArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    const QString moveBackup = r.value(QStringLiteral("backupPath")).toString();
    QVERIFY(!moveBackup.isEmpty());
    {
        QFile bf(moveBackup);
        QVERIFY(bf.open(QIODevice::ReadOnly));
        QCOMPARE(bf.readAll(), QByteArray("target"));
        QFile nf(p(QStringLiteral("target.txt")));
        QVERIFY(nf.open(QIODevice::ReadOnly));
        QCOMPARE(nf.readAll(), QByteArray("alpha"));
    }
    QVERIFY(!QFileInfo::exists(p(QStringLiteral("moved-a.txt"))));
    // move to missing parent
    moveArgs.insert(QStringLiteral("src"), p(QStringLiteral("target.txt")));
    moveArgs.insert(QStringLiteral("dst"), p(QStringLiteral("missing-parent\\target.txt")));
    moveArgs.remove(QStringLiteral("overwrite"));
    r = AwayTools::execute(QStringLiteral("move_path"), moveArgs, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("parent_missing"));
    // move directory
    QJsonObject moveDir;
    moveDir.insert(QStringLiteral("src"), p(QStringLiteral("copy-dir")));
    moveDir.insert(QStringLiteral("dst"), p(QStringLiteral("moved-dir")));
    r = AwayTools::execute(QStringLiteral("move_path"), moveDir, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QVERIFY(!QFileInfo::exists(p(QStringLiteral("copy-dir"))));
    QVERIFY(QFileInfo::exists(p(QStringLiteral("moved-dir\\sub\\b.txt"))));

    // ---- rename ----
    QJsonObject renameArgs;
    renameArgs.insert(QStringLiteral("path"), p(QStringLiteral("target.txt")));
    renameArgs.insert(QStringLiteral("newName"), QStringLiteral("renamed.txt"));
    r = AwayTools::execute(QStringLiteral("rename_path"), renameArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QVERIFY(!QFileInfo::exists(p(QStringLiteral("target.txt"))));
    QVERIFY(QFileInfo::exists(p(QStringLiteral("renamed.txt"))));
    QVERIFY(writeTestFile(p(QStringLiteral("other.txt")), "other"));
    renameArgs.insert(QStringLiteral("path"), p(QStringLiteral("renamed.txt")));
    renameArgs.insert(QStringLiteral("newName"), QStringLiteral("other.txt"));
    r = AwayTools::execute(QStringLiteral("rename_path"), renameArgs, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("exists"));
    for (const QString &bad : {QStringLiteral("a/b"), QStringLiteral(".."),
                               QStringLiteral("bad:name"), QString()}) {
        QJsonObject badRename;
        badRename.insert(QStringLiteral("path"), p(QStringLiteral("renamed.txt")));
        badRename.insert(QStringLiteral("newName"), bad);
        r = AwayTools::execute(QStringLiteral("rename_path"), badRename, ctx);
        QVERIFY(!r.value(QStringLiteral("ok")).toBool());
        QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("invalid_argument"));
    }
    {
        QJsonObject missingRename;
        missingRename.insert(QStringLiteral("path"), p(QStringLiteral("nope.txt")));
        missingRename.insert(QStringLiteral("newName"), QStringLiteral("x.txt"));
        r = AwayTools::execute(QStringLiteral("rename_path"), missingRename, ctx);
        QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("not_found"));
    }

    // ---- permanent delete with backup ----
    const QString permPath = p(QStringLiteral("perm.txt"));
    QVERIFY(writeTestFile(permPath, "bye"));
    QJsonObject delArgs;
    delArgs.insert(QStringLiteral("path"), permPath);
    delArgs.insert(QStringLiteral("permanent"), true);
    r = AwayTools::execute(QStringLiteral("delete_path"), delArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QVERIFY(!QFileInfo::exists(permPath));
    const QString permBackup = r.value(QStringLiteral("backupPath")).toString();
    QVERIFY(!permBackup.isEmpty());
    {
        QFile bf(permBackup);
        QVERIFY(bf.open(QIODevice::ReadOnly));
        QCOMPARE(bf.readAll(), QByteArray("bye"));
    }
    AwayBackupItem permItem;
    QVERIFY(AwayBackup::readManifest(QFileInfo(permBackup).absolutePath(), &permItem));
    QCOMPARE(permItem.op, QStringLiteral("delete_path:permanent"));

    // permanent delete directory with backup
    QJsonObject delDir;
    delDir.insert(QStringLiteral("path"), p(QStringLiteral("moved-dir")));
    delDir.insert(QStringLiteral("permanent"), true);
    r = AwayTools::execute(QStringLiteral("delete_path"), delDir, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QVERIFY(!QFileInfo::exists(p(QStringLiteral("moved-dir"))));
    const QString dirBackup = r.value(QStringLiteral("backupPath")).toString();
    QVERIFY(!dirBackup.isEmpty());
    QVERIFY(QFileInfo::exists(QDir(dirBackup).filePath(QStringLiteral("sub/b.txt"))));

    // permanent delete missing
    QJsonObject delMissing;
    delMissing.insert(QStringLiteral("path"), p(QStringLiteral("nope.txt")));
    delMissing.insert(QStringLiteral("permanent"), true);
    r = AwayTools::execute(QStringLiteral("delete_path"), delMissing, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("not_found"));

    // backup failure aborts permanent delete
    QTemporaryDir badConfigDir;
    QVERIFY(badConfigDir.isValid());
    QVERIFY(writeTestFile(QDir(badConfigDir.path()).filePath(QStringLiteral("away-backup")),
                          QByteArrayLiteral("blocker")));
    AwayToolContext badCtx = ctx;
    badCtx.configDir = badConfigDir.path();
    const QString guardPath = p(QStringLiteral("delete-guard.txt"));
    QVERIFY(writeTestFile(guardPath, "keep"));
    {
        QJsonObject guardDel;
        guardDel.insert(QStringLiteral("path"), guardPath);
        guardDel.insert(QStringLiteral("permanent"), true);
        r = AwayTools::execute(QStringLiteral("delete_path"), guardDel, badCtx);
        QVERIFY(!r.value(QStringLiteral("ok")).toBool());
        QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("backup_failed"));
        QVERIFY(QFileInfo::exists(guardPath));
    }

    // ---- default delete -> recycle bin, then restore via FileTransferService ----
    const QString recycleName =
        QStringLiteral("tender-away-recycle-%1.txt").arg(QCoreApplication::applicationPid());
    const QString recyclePath = p(recycleName);
    QVERIFY(writeTestFile(recyclePath, "recycle-me"));
    QJsonObject recycleArgs;
    recycleArgs.insert(QStringLiteral("path"), recyclePath);
    r = AwayTools::execute(QStringLiteral("delete_path"), recycleArgs, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QCOMPARE(r.value(QStringLiteral("permanent")).toBool(), false);
    QCOMPARE(r.value(QStringLiteral("recycled")).toBool(), true);
    QVERIFY(!QFileInfo::exists(recyclePath));
    const QString recycleItem = findRecyclePathByName(recycleName);
    QVERIFY(!recycleItem.isEmpty());
    {
        FileTransferService svc;
        QSignalSpy finished(&svc, &FileTransferService::taskFinished);
        svc.enqueueRestore({recycleItem});
        QVERIFY(QTest::qWaitFor([&]() { return finished.count() >= 1; }, 8000));
    }
    QVERIFY(QFileInfo::exists(recyclePath));
    {
        QFile rf(recyclePath);
        QVERIFY(rf.open(QIODevice::ReadOnly));
        QCOMPARE(rf.readAll(), QByteArray("recycle-me"));
    }
    QVERIFY(QFile::remove(recyclePath));

    // ---- audit ----
    const QString auditPath = QDir(configDir.path()).filePath(QStringLiteral("away-audit.jsonl"));
    QFile auditFile(auditPath);
    QVERIFY(auditFile.open(QIODevice::ReadOnly));
    const QByteArray audit = auditFile.readAll();
    QVERIFY(audit.contains("\"op\":\"copy_path\""));
    QVERIFY(audit.contains("\"op\":\"move_path\""));
    QVERIFY(audit.contains("\"op\":\"rename_path\""));
    QVERIFY(audit.contains("\"op\":\"delete_path\""));
    QVERIFY(!audit.contains("alpha"));
    QVERIFY(!audit.contains("recycle-me"));
}

void TestCore::awayToolsSearchAndErrors()
{
    QTemporaryDir configDir;
    QTemporaryDir dataDir;
    QVERIFY(configDir.isValid());
    QVERIFY(dataDir.isValid());
    const QString root = QDir::toNativeSeparators(dataDir.path());

    AwayToolContext ctx;
    ctx.configDir = configDir.path();
    ctx.exchangeId = QStringLiteral("aaaabbbbccccdddd");
    ctx.peer = QStringLiteral("测试电脑");
    ctx.searchRoots = QStringList{root};
    ctx.forceSearchFallback = true;
    ctx.searchTimeBudgetMs = 3000;
    ctx.searchMaxDepth = 5;
    ctx.searchMaxVisited = 5000;

    QVERIFY(QDir().mkpath(root + QStringLiteral("\\docs\\nested")));
    QVERIFY(writeTestFile(root + QStringLiteral("\\report-final.txt"), "r1"));
    QVERIFY(writeTestFile(root + QStringLiteral("\\report-draft.txt"), "r2"));
    QVERIFY(writeTestFile(root + QStringLiteral("\\docs\\nested\\deep-report.txt"), "r3"));
    QVERIFY(writeTestFile(root + QString::fromUtf8("\\中文文档.txt"), "cn"));

    // fallback search
    QJsonObject args;
    args.insert(QStringLiteral("query"), QStringLiteral("report"));
    args.insert(QStringLiteral("limit"), 10);
    QJsonObject r = AwayTools::execute(QStringLiteral("search_files"), args, ctx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    QCOMPARE(r.value(QStringLiteral("source")).toString(), QStringLiteral("fallback"));
    QVERIFY(r.value(QStringLiteral("count")).toInt() >= 3);

    // limit + truncated
    args.insert(QStringLiteral("limit"), 1);
    r = AwayTools::execute(QStringLiteral("search_files"), args, ctx);
    QCOMPARE(r.value(QStringLiteral("count")).toInt(), 1);
    QVERIFY(r.value(QStringLiteral("truncated")).toBool());

    // Chinese query
    args.insert(QStringLiteral("query"), QString::fromUtf8("中文"));
    args.insert(QStringLiteral("limit"), 10);
    r = AwayTools::execute(QStringLiteral("search_files"), args, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    bool sawChinese = false;
    for (const QJsonValue &value : r.value(QStringLiteral("results")).toArray()) {
        if (value.toObject().value(QStringLiteral("name")).toString()
            == QString::fromUtf8("中文文档.txt"))
            sawChinese = true;
    }
    QVERIFY(sawChinese);

    // empty query
    args.insert(QStringLiteral("query"), QStringLiteral("   "));
    r = AwayTools::execute(QStringLiteral("search_files"), args, ctx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("invalid_argument"));

    // depth limit
    AwayToolContext shallowCtx = ctx;
    shallowCtx.searchMaxDepth = 2;
    QJsonObject deepArgs;
    deepArgs.insert(QStringLiteral("query"), QStringLiteral("deep-report"));
    deepArgs.insert(QStringLiteral("limit"), 10);
    r = AwayTools::execute(QStringLiteral("search_files"), deepArgs, shallowCtx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("count")).toInt(), 0);

    // visited cap -> truncated
    AwayToolContext cappedCtx = ctx;
    cappedCtx.searchMaxVisited = 2;
    QJsonObject capArgs;
    capArgs.insert(QStringLiteral("query"), QStringLiteral("report"));
    capArgs.insert(QStringLiteral("limit"), 10);
    r = AwayTools::execute(QStringLiteral("search_files"), capArgs, cappedCtx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QVERIFY(r.value(QStringLiteral("truncated")).toBool());

    // Everything path when available, otherwise fallback (both valid)
    AwayToolContext liveCtx = ctx;
    liveCtx.forceSearchFallback = false;
    QJsonObject liveArgs;
    liveArgs.insert(QStringLiteral("query"), QStringLiteral("report-final"));
    liveArgs.insert(QStringLiteral("limit"), 10);
    r = AwayTools::execute(QStringLiteral("search_files"), liveArgs, liveCtx);
    QVERIFY2(r.value(QStringLiteral("ok")).toBool(),
             qPrintable(r.value(QStringLiteral("message")).toString()));
    const QString source = r.value(QStringLiteral("source")).toString();
    QVERIFY(source == QLatin1String("everything") || source == QLatin1String("fallback"));
    QVERIFY(r.value(QStringLiteral("count")).toInt() >= 1);

    // ---- permission denied (System32, non-admin) ----
    const QString sysFile =
        QStringLiteral("C:/Windows/System32/tender-away-denied-%1.txt")
            .arg(QCoreApplication::applicationPid());
    QJsonObject sysArgs;
    sysArgs.insert(QStringLiteral("path"), sysFile);
    sysArgs.insert(QStringLiteral("content"), QStringLiteral("x"));
    r = AwayTools::execute(QStringLiteral("write_file"), sysArgs, ctx);
    QVERIFY2(!r.value(QStringLiteral("ok")).toBool(),
             "expected System32 write to be denied for non-admin");
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("access_denied"));

    // ---- locked file -> busy ----
    const QString lockedPath = root + QStringLiteral("\\locked.txt");
    QVERIFY(writeTestFile(lockedPath, "locked"));
    HANDLE lockHandle = CreateFileW(QDir::toNativeSeparators(lockedPath).toStdWString().c_str(),
                                    GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(lockHandle != INVALID_HANDLE_VALUE);
    QJsonObject lockedRead;
    lockedRead.insert(QStringLiteral("path"), lockedPath);
    r = AwayTools::execute(QStringLiteral("read_file"), lockedRead, ctx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("busy"));
    AwayToolContext noBackupCtx = ctx;
    noBackupCtx.backupBeforeWrite = false;
    QJsonObject lockedWrite;
    lockedWrite.insert(QStringLiteral("path"), lockedPath);
    lockedWrite.insert(QStringLiteral("content"), QStringLiteral("new"));
    lockedWrite.insert(QStringLiteral("mode"), QStringLiteral("overwrite"));
    r = AwayTools::execute(QStringLiteral("write_file"), lockedWrite, noBackupCtx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("access_denied"));
    CloseHandle(lockHandle);
    r = AwayTools::execute(QStringLiteral("read_file"), lockedRead, ctx);
    QVERIFY(r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("text")).toString(), QStringLiteral("locked"));

    // ---- send_files validation ----
    QJsonObject sf;
    sf.insert(QStringLiteral("paths"),
              QJsonArray{root + QStringLiteral("\\report-final.txt")});
    r = AwayTools::execute(QStringLiteral("send_files"), sf, ctx);
    QVERIFY(!r.value(QStringLiteral("ok")).toBool());
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("no_session"));
    QJsonObject sfDir;
    sfDir.insert(QStringLiteral("paths"), QJsonArray{root});
    r = AwayTools::execute(QStringLiteral("send_files"), sfDir, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("is_directory"));
    QJsonObject sfMissing;
    sfMissing.insert(QStringLiteral("paths"),
                     QJsonArray{root + QStringLiteral("\\nope.bin")});
    r = AwayTools::execute(QStringLiteral("send_files"), sfMissing, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("not_found"));

    // ---- unknown / forbidden tools ----
    r = AwayTools::execute(QStringLiteral("ask_peer"), QJsonObject{}, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("forbidden"));
    r = AwayTools::execute(QStringLiteral("nope_tool"), QJsonObject{}, ctx);
    QCOMPARE(r.value(QStringLiteral("code")).toString(), QStringLiteral("unknown_tool"));

    // ---- send_files through a live loopback exchange ----
    QTemporaryDir loopDir;
    QVERIFY(loopDir.isValid());
    const QString loopBase = loopDir.path();
    NearbyStore storeExec(QDir(loopBase).filePath(QStringLiteral("cfg-exec")));
    NearbyStore storeReq(QDir(loopBase).filePath(QStringLiteral("cfg-req")));
    QVERIFY(storeExec.load());
    QVERIFY(storeReq.load());
    QVERIFY(storeExec.trustPeer(storeReq.deviceId(), QStringLiteral("PC-B"),
                                storeReq.publicKeyBlob()));
    QVERIFY(storeReq.trustPeer(storeExec.deviceId(), QStringLiteral("PC-A"),
                               storeExec.publicKeyBlob()));
    const QString execRecv = QDir(loopBase).filePath(QStringLiteral("recv-exec"));
    const QString reqRecv = QDir(loopBase).filePath(QStringLiteral("recv-req"));
    QVERIFY(QDir().mkpath(execRecv));
    QVERIFY(QDir().mkpath(reqRecv));
    const QString payload = QDir(loopBase).filePath(QStringLiteral("payload.bin"));
    const QByteArray payloadBytes = awayTestData(4096, 7u);
    QVERIFY(writeTestFile(payload, payloadBytes));

    bool toolOk = false;
    QString toolOp;
    const AwayRequestHandler toolHandler = [&](const AwayProtocol::Envelope &,
                                               AwaySession &session) -> AwayHandlerReply {
        AwayToolContext tctx;
        tctx.configDir = QDir(loopBase).filePath(QStringLiteral("cfg-exec"));
        tctx.exchangeId = session.exchangeId();
        tctx.peer = session.peerDeviceId();
        tctx.session = &session;
        QJsonObject toolArgs;
        toolArgs.insert(QStringLiteral("paths"), QJsonArray{payload});
        AwayProtocol::AwayAction action;
        const QJsonObject result =
            AwayTools::execute(QStringLiteral("send_files"), toolArgs, tctx, &action);
        toolOk = result.value(QStringLiteral("ok")).toBool();
        toolOp = action.op;
        AwayHandlerReply reply;
        reply.ok = toolOk;
        reply.reply = toolOk ? QStringLiteral("sent") : action.error;
        reply.actions.push_back(action);
        return reply;
    };
    const AwayLoopbackRun run = runAwayLoopback(storeExec, storeReq, execRecv, reqRecv,
                                                QStringLiteral("发送文件"), QStringList(),
                                                toolHandler);
    QVERIFY2(run.executorRan, qPrintable(run.executor.error));
    QVERIFY2(run.requesterRan, qPrintable(run.requester.error));
    QVERIFY2(run.requester.ok, qPrintable(run.requester.error));
    QVERIFY(toolOk);
    QCOMPARE(toolOp, QStringLiteral("send_files"));
    const QString received = QDir(reqRecv).filePath(QStringLiteral("payload.bin"));
    QVERIFY(QFileInfo::exists(received));
    {
        QFile rf(received);
        QVERIFY(rf.open(QIODevice::ReadOnly));
        QCOMPARE(rf.readAll(), payloadBytes);
    }
}

void TestCore::awayAgentToolLoopAndLimits()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString configDir = QDir(dir.path()).filePath(QStringLiteral("cfg"));
    QVERIFY(QDir().mkpath(configDir));
    const QString target = QDir(dir.path()).filePath(QStringLiteral("away-agent.txt"));

    // Tool definitions: executor exposes file tools (no ask_peer), requester only ask_peer.
    QSet<QString> execNames;
    const QJsonArray execDefs = AwayAgent::executorToolDefinitions();
    QVERIFY(execDefs.size() >= 10);
    for (const QJsonValue &value : execDefs) {
        const QString name = value.toObject()
                                 .value(QStringLiteral("function"))
                                 .toObject()
                                 .value(QStringLiteral("name"))
                                 .toString();
        QVERIFY(name != QLatin1String("ask_peer"));
        execNames.insert(name);
    }
    for (const QString &name : {QStringLiteral("search_files"), QStringLiteral("list_directory"),
                                QStringLiteral("stat_path"), QStringLiteral("read_file"),
                                QStringLiteral("write_file"), QStringLiteral("create_directory"),
                                QStringLiteral("move_path"), QStringLiteral("copy_path"),
                                QStringLiteral("rename_path"), QStringLiteral("delete_path"),
                                QStringLiteral("send_files")})
        QVERIFY2(execNames.contains(name), qPrintable(name));
    const QJsonArray reqDefs = AwayAgent::requesterToolDefinitions();
    QCOMPARE(reqDefs.size(), 1);
    QCOMPARE(reqDefs.first().toObject()
                 .value(QStringLiteral("function"))
                 .toObject()
                 .value(QStringLiteral("name"))
                 .toString(),
             QStringLiteral("ask_peer"));

    AwayAgentConfig config;
    config.configDir = configDir;
    config.model = QStringLiteral("test-model");
    int callCount = 0;
    QJsonArray secondCallMessages;
    QJsonArray firstCallTools;
    QJsonArray firstCallMessages;
    config.transport = [&](const QJsonObject &body) -> AwayLlmResponse {
        ++callCount;
        AwayLlmResponse response;
        response.ok = true;
        response.httpStatus = 200;
        if (callCount == 1) {
            firstCallTools = body.value(QStringLiteral("tools")).toArray();
            firstCallMessages = body.value(QStringLiteral("messages")).toArray();

            QJsonObject writeArgs;
            writeArgs.insert(QStringLiteral("path"), target);
            writeArgs.insert(QStringLiteral("content"), QStringLiteral("你好 away"));
            writeArgs.insert(QStringLiteral("mode"), QStringLiteral("create"));
            QJsonObject writeFn;
            writeFn.insert(QStringLiteral("name"), QStringLiteral("write_file"));
            writeFn.insert(QStringLiteral("arguments"),
                           QString::fromUtf8(
                               QJsonDocument(writeArgs).toJson(QJsonDocument::Compact)));
            QJsonObject writeCall;
            writeCall.insert(QStringLiteral("id"), QStringLiteral("call_1"));
            writeCall.insert(QStringLiteral("type"), QStringLiteral("function"));
            writeCall.insert(QStringLiteral("function"), writeFn);

            QJsonObject readArgs;
            readArgs.insert(QStringLiteral("path"), target);
            QJsonObject readFn;
            readFn.insert(QStringLiteral("name"), QStringLiteral("read_file"));
            readFn.insert(QStringLiteral("arguments"),
                          QString::fromUtf8(
                              QJsonDocument(readArgs).toJson(QJsonDocument::Compact)));
            QJsonObject readCall;
            readCall.insert(QStringLiteral("id"), QStringLiteral("call_2"));
            readCall.insert(QStringLiteral("type"), QStringLiteral("function"));
            readCall.insert(QStringLiteral("function"), readFn);
            response.toolCalls = QJsonArray{writeCall, readCall};
            return response;
        }
        secondCallMessages = body.value(QStringLiteral("messages")).toArray();
        response.content = QStringLiteral("已创建并读取文件");
        return response;
    };

    AwayToolContext ctx;
    ctx.configDir = configDir;
    ctx.exchangeId = QStringLiteral("0123456789abcdef");
    ctx.peer = QStringLiteral("PC-B");
    ctx.backupBeforeWrite = true;
    AwayHandlerReply reply = AwayAgent::handleRequest(QStringLiteral("创建并读取 away-agent.txt"),
                                                       QJsonArray(), ctx, config);
    QVERIFY(reply.ok);
    QCOMPARE(reply.reply, QStringLiteral("已创建并读取文件"));
    QVERIFY(!firstCallTools.isEmpty());
    QVERIFY(firstCallMessages.size() >= 2);
    QCOMPARE(firstCallMessages.first().toObject().value(QStringLiteral("role")).toString(),
             QStringLiteral("system"));
    QVERIFY(firstCallMessages.first().toObject().value(QStringLiteral("content")).toString()
                .contains(QStringLiteral("shell")));
    QVERIFY(firstCallMessages.at(1).toObject().value(QStringLiteral("content")).toString()
                .contains(QStringLiteral("创建并读取")));
    QCOMPARE(callCount, 2);
    QCOMPARE(reply.actions.size(), 2);
    QCOMPARE(reply.actions.at(0).op, QStringLiteral("write_file"));
    QVERIFY(reply.actions.at(0).ok);
    QCOMPARE(reply.actions.at(1).op, QStringLiteral("read_file"));
    QVERIFY(reply.actions.at(1).ok);
    {
        QFile file(target);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QStringLiteral("你好 away").toUtf8());
    }
    QCOMPARE(secondCallMessages.size(), 5);
    QCOMPARE(secondCallMessages.at(2).toObject().value(QStringLiteral("role")).toString(),
             QStringLiteral("assistant"));
    QCOMPARE(secondCallMessages.at(3).toObject().value(QStringLiteral("role")).toString(),
             QStringLiteral("tool"));
    QCOMPARE(secondCallMessages.at(3).toObject().value(QStringLiteral("tool_call_id")).toString(),
             QStringLiteral("call_1"));
    QVERIFY(secondCallMessages.at(4).toObject().value(QStringLiteral("content")).toString()
                .contains(QStringLiteral("你好 away")));
    {
        QFile audit(QDir(configDir).filePath(QStringLiteral("away-audit.jsonl")));
        QVERIFY(audit.open(QIODevice::ReadOnly));
        int lines = 0;
        for (const QByteArray &line : audit.readAll().split('\n')) {
            if (!line.trimmed().isEmpty())
                ++lines;
        }
        QCOMPARE(lines, 2);
    }

    // Invalid tool arguments do not crash the loop; the model sees the error.
    int invalidCalls = 0;
    AwayAgentConfig badArgs = config;
    badArgs.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        ++invalidCalls;
        AwayLlmResponse response;
        response.ok = true;
        if (invalidCalls == 1) {
            QJsonObject fn;
            fn.insert(QStringLiteral("name"), QStringLiteral("stat_path"));
            fn.insert(QStringLiteral("arguments"), QStringLiteral("not json"));
            QJsonObject call;
            call.insert(QStringLiteral("id"), QStringLiteral("bad_1"));
            call.insert(QStringLiteral("type"), QStringLiteral("function"));
            call.insert(QStringLiteral("function"), fn);
            response.toolCalls = QJsonArray{call};
        } else {
            response.content = QStringLiteral("已忽略错误参数");
        }
        return response;
    };
    reply = AwayAgent::handleRequest(QStringLiteral("参数错误"), QJsonArray(), ctx, badArgs);
    QVERIFY(reply.ok);
    QCOMPARE(reply.reply, QStringLiteral("已忽略错误参数"));
    QCOMPARE(reply.actions.size(), 1);
    QVERIFY(!reply.actions.first().ok);
    QCOMPARE(reply.actions.first().error, QStringLiteral("invalid_arguments"));
    QCOMPARE(reply.actions.first().extra.value(QStringLiteral("argsText")).toString(),
             QStringLiteral("not json"));
    QVERIFY(!reply.actions.first().extra.value(QStringLiteral("resultText")).toString().isEmpty());
    QCOMPARE(invalidCalls, 2);

    // No tool-round/call/duplicate cap: identical calls and >8 rounds keep going.
    int dupCalls = 0;
    AwayAgentConfig dup = config;
    dup.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        ++dupCalls;
        AwayLlmResponse response;
        response.ok = true;
        if (dupCalls > 2) {
            response.content = QStringLiteral("重复调用之后完成");
            return response;
        }
        QJsonObject args;
        args.insert(QStringLiteral("path"), QDir(dir.path()).filePath(QStringLiteral("missing-away")));
        QJsonObject fn;
        fn.insert(QStringLiteral("name"), QStringLiteral("stat_path"));
        fn.insert(QStringLiteral("arguments"),
                  QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
        QJsonObject call;
        call.insert(QStringLiteral("id"), QStringLiteral("dup_%1").arg(dupCalls));
        call.insert(QStringLiteral("type"), QStringLiteral("function"));
        call.insert(QStringLiteral("function"), fn);
        response.toolCalls = QJsonArray{call};
        return response;
    };
    reply = AwayAgent::handleRequest(QStringLiteral("重复调用"), QJsonArray(), ctx, dup);
    QVERIFY2(reply.ok, qPrintable(reply.errorMessage));
    QCOMPARE(dupCalls, 3);
    QCOMPARE(reply.actions.size(), 2);
    QCOMPARE(reply.reply, QStringLiteral("重复调用之后完成"));

    // Ten tool rounds in a row all execute; only the exchange wall-clock cap bounds it.
    int roundCounter = 0;
    AwayAgentConfig rounds = config;
    rounds.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        const int n = ++roundCounter;
        AwayLlmResponse response;
        response.ok = true;
        if (n > 10) {
            response.content = QStringLiteral("十轮之后完成");
            return response;
        }
        QJsonObject args;
        args.insert(QStringLiteral("path"),
                    QDir(dir.path()).filePath(QStringLiteral("missing-%1").arg(n)));
        QJsonObject fn;
        fn.insert(QStringLiteral("name"), QStringLiteral("stat_path"));
        fn.insert(QStringLiteral("arguments"),
                  QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
        QJsonObject call;
        call.insert(QStringLiteral("id"), QStringLiteral("round_%1").arg(n));
        call.insert(QStringLiteral("type"), QStringLiteral("function"));
        call.insert(QStringLiteral("function"), fn);
        response.toolCalls = QJsonArray{call};
        return response;
    };
    reply = AwayAgent::handleRequest(QStringLiteral("轮数无上限"), QJsonArray(), ctx, rounds);
    QVERIFY2(reply.ok, qPrintable(reply.errorMessage));
    QCOMPARE(roundCounter, 11);
    QCOMPARE(reply.actions.size(), 10);
    QCOMPARE(reply.reply, QStringLiteral("十轮之后完成"));

    // One round may run more than 16 tool calls.
    int manyCalls = 0;
    AwayAgentConfig many = config;
    many.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        ++manyCalls;
        AwayLlmResponse response;
        response.ok = true;
        if (manyCalls > 1) {
            response.content = QStringLiteral("十七次调用完成");
            return response;
        }
        QJsonArray calls;
        for (int i = 0; i < 17; ++i) {
            QJsonObject args;
            args.insert(QStringLiteral("path"),
                        QDir(dir.path()).filePath(QStringLiteral("nope-%1").arg(i)));
            QJsonObject fn;
            fn.insert(QStringLiteral("name"), QStringLiteral("stat_path"));
            fn.insert(QStringLiteral("arguments"),
                      QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
            QJsonObject call;
            call.insert(QStringLiteral("id"), QStringLiteral("many_%1").arg(i));
            call.insert(QStringLiteral("type"), QStringLiteral("function"));
            call.insert(QStringLiteral("function"), fn);
            calls.append(call);
        }
        response.toolCalls = calls;
        return response;
    };
    reply = AwayAgent::handleRequest(QStringLiteral("次数无上限"), QJsonArray(), ctx, many);
    QVERIFY2(reply.ok, qPrintable(reply.errorMessage));
    QCOMPARE(manyCalls, 2);
    QCOMPARE(reply.actions.size(), 17);
    QCOMPARE(reply.reply, QStringLiteral("十七次调用完成"));

    // Reasoning content from every round is accumulated; tool calls keep
    // callId / arguments / result / elapsedMs for the chat cards.
    int reasonCalls = 0;
    AwayAgentConfig reasoningCfg = config;
    reasoningCfg.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        ++reasonCalls;
        AwayLlmResponse response;
        response.ok = true;
        if (reasonCalls == 1) {
            response.reasoning = QStringLiteral("先看看目录");
            QJsonObject args;
            args.insert(QStringLiteral("path"), dir.path());
            QJsonObject fn;
            fn.insert(QStringLiteral("name"), QStringLiteral("list_directory"));
            fn.insert(QStringLiteral("arguments"),
                      QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
            QJsonObject call;
            call.insert(QStringLiteral("id"), QStringLiteral("reason_1"));
            call.insert(QStringLiteral("type"), QStringLiteral("function"));
            call.insert(QStringLiteral("function"), fn);
            response.toolCalls = QJsonArray{call};
            return response;
        }
        response.reasoning = QStringLiteral("目录已经看完");
        response.content = QStringLiteral("已完成检查");
        return response;
    };
    reply = AwayAgent::handleRequest(QStringLiteral("列出目录"), QJsonArray(), ctx, reasoningCfg);
    QVERIFY2(reply.ok, qPrintable(reply.errorMessage));
    QCOMPARE(reply.reply, QStringLiteral("已完成检查"));
    QCOMPARE(reply.reasoning,
             QStringLiteral("先看看目录\n\n目录已经看完"));
    QCOMPARE(reply.actions.size(), 1);
    QCOMPARE(reply.actions.first().op, QStringLiteral("list_directory"));
    QVERIFY(reply.actions.first().ok);
    QCOMPARE(reply.actions.first().extra.value(QStringLiteral("callId")).toString(),
             QStringLiteral("reason_1"));
    QCOMPARE(reply.actions.first().extra.value(QStringLiteral("argsText")).toString(),
             dir.path());
    QVERIFY(!reply.actions.first().extra.value(QStringLiteral("resultText")).toString().isEmpty());
    QVERIFY(!reply.actions.first().extra.value(QStringLiteral("resultText")).toString()
                 .contains(QStringLiteral("{"), Qt::CaseSensitive));
    QVERIFY(reply.actions.first().extra.contains(QStringLiteral("elapsedMs")));

    // Unconfigured API and LLM failure mapping.
    AwayAgentConfig empty;
    reply = AwayAgent::handleRequest(QStringLiteral("未配置"), QJsonArray(), ctx, empty);
    QVERIFY(!reply.ok);
    QCOMPARE(reply.errorCode, QStringLiteral("not_configured"));
    QVERIFY(reply.errorMessage.contains(QStringLiteral("未配置 API")));

    AwayAgentConfig failing = config;
    failing.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        AwayLlmResponse response;
        response.ok = false;
        response.errorCode = QStringLiteral("auth_failed");
        response.errorMessage = QStringLiteral("模型端点认证失败（HTTP 401），请检查 API Key");
        return response;
    };
    reply = AwayAgent::handleRequest(QStringLiteral("401"), QJsonArray(), ctx, failing);
    QVERIFY(!reply.ok);
    QCOMPARE(reply.errorCode, QStringLiteral("llm_failed"));
    QVERIFY(reply.errorMessage.contains(QStringLiteral("401")));
    QVERIFY(reply.errorMessage.contains(QStringLiteral("LLM 调用失败")));
}

void TestCore::awayAgentHttpClientAndErrors()
{
    const QJsonObject body{
        {QStringLiteral("model"), QStringLiteral("test-model")},
        {QStringLiteral("messages"),
         QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                {QStringLiteral("content"), QStringLiteral("hi")}}}},
        {QStringLiteral("stream"), false}};

    auto httpResponse = [](int status, const QByteArray &reason, const QByteArray &payload) {
        QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n";
        out += "Content-Type: application/json\r\n";
        out += "Content-Length: " + QByteArray::number(payload.size()) + "\r\n";
        out += "Connection: close\r\n\r\n";
        out += payload;
        return out;
    };

    auto runHttp = [&](const QVector<QByteArray> &responses, int holdMs,
                       const AwayAgentConfig &baseConfig,
                       QVector<QByteArray> *captured) -> AwayLlmResponse {
        QTcpServer server;
        if (!server.listen(QHostAddress::LocalHost, 0))
            return AwayLlmResponse{};
        AwayAgentConfig config = baseConfig;
        config.apiUrl = QStringLiteral("http://127.0.0.1:%1/v1/chat/completions")
                            .arg(server.serverPort());
        AwayLlmResponse response;
        std::thread client([&]() { response = AwayAgent::callLlm(config, body); });
        for (int i = 0; i < responses.size(); ++i) {
            if (!server.waitForNewConnection(5000))
                break;
            QTcpSocket *sock = server.nextPendingConnection();
            if (!sock)
                break;
            QByteArray data;
            const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 3000;
            while (!data.contains("\r\n\r\n")
                   && QDateTime::currentMSecsSinceEpoch() < deadline) {
                if (sock->waitForReadyRead(100))
                    data += sock->readAll();
            }
            const int headerEnd = data.indexOf("\r\n\r\n");
            int contentLength = 0;
            if (headerEnd >= 0) {
                for (const QByteArray &line : data.left(headerEnd).split('\n')) {
                    if (line.toLower().startsWith("content-length:"))
                        contentLength = line.mid(15).trimmed().toInt();
                }
            }
            const int total = headerEnd >= 0 ? headerEnd + 4 + contentLength : -1;
            while (total > 0 && data.size() < total
                   && QDateTime::currentMSecsSinceEpoch() < deadline) {
                if (sock->waitForReadyRead(100))
                    data += sock->readAll();
            }
            if (captured)
                captured->push_back(data);
            const QByteArray reply = responses.at(i);
            if (reply.isEmpty()) {
                QThread::msleep(static_cast<unsigned long>(qMax(0, holdMs)));
            } else if (sock->state() == QAbstractSocket::ConnectedState) {
                sock->write(reply);
                sock->flush();
                sock->waitForBytesWritten(1000);
            }
            sock->disconnectFromHost();
            if (sock->state() != QAbstractSocket::UnconnectedState)
                sock->waitForDisconnected(500);
            delete sock;
        }
        client.join();
        server.close();
        return response;
    };

    AwayAgentConfig base;
    base.model = QStringLiteral("test-model");
    base.apiKey = QStringLiteral("sk-away-secret-http-123");
    base.timeoutMs = 3000;
    base.maxRetries = 1;
    base.retryBackoffMs = 10;

    // Success: request shape, bearer header, content and tool_calls parsing.
    {
        const QByteArray okBody = R"({"choices":[{"message":{"role":"assistant","content":"你好","reasoning_content":"先读文件","tool_calls":[{"id":"c1","type":"function","function":{"name":"read_file","arguments":"{\"path\":\"C:/x.txt\"}"}}]}}]})";
        QVector<QByteArray> captured;
        const AwayLlmResponse response =
            runHttp({httpResponse(200, "OK", okBody)}, 0, base, &captured);
        QVERIFY(response.ok);
        QCOMPARE(response.httpStatus, 200);
        QCOMPARE(response.content, QStringLiteral("你好"));
        QCOMPARE(response.reasoning, QStringLiteral("先读文件"));
        QCOMPARE(response.toolCalls.size(), 1);
        const QJsonObject fn = response.toolCalls.first()
                                   .toObject()
                                   .value(QStringLiteral("function"))
                                   .toObject();
        QCOMPARE(fn.value(QStringLiteral("name")).toString(), QStringLiteral("read_file"));
        const QJsonDocument argsDoc =
            QJsonDocument::fromJson(fn.value(QStringLiteral("arguments")).toString().toUtf8());
        QVERIFY(argsDoc.isObject());
        QCOMPARE(argsDoc.object().value(QStringLiteral("path")).toString(),
                 QStringLiteral("C:/x.txt"));
        QCOMPARE(captured.size(), 1);
        QVERIFY(captured.first().startsWith(
            "POST /v1/chat/completions HTTP/1.1"));
        // Qt's HTTP backend lowercases request header names on the wire.
        QVERIFY(captured.first().toLower().contains(
            "authorization: bearer sk-away-secret-http-123"));
        QVERIFY(captured.first().contains("\"model\":\"test-model\""));
    }

    // 401 is not retried and reports an auth error.
    {
        QVector<QByteArray> captured;
        const QByteArray unauthorized =
            httpResponse(401, "Unauthorized", R"({"error":{"message":"bad key"}})");
        const AwayLlmResponse response = runHttp({unauthorized}, 0, base, &captured);
        QVERIFY(!response.ok);
        QCOMPARE(response.errorCode, QStringLiteral("auth_failed"));
        QVERIFY(response.errorMessage.contains(QStringLiteral("401")));
        QVERIFY(response.errorMessage.contains(QStringLiteral("认证")));
        QCOMPARE(captured.size(), 1);
    }

    // 500 is retried once and succeeds on the second attempt.
    {
        QVector<QByteArray> captured;
        const QByteArray serverError =
            httpResponse(500, "Internal Server Error", R"({"error":{"message":"boom"}})");
        const QByteArray recovered =
            httpResponse(200, "OK", R"({"choices":[{"message":{"content":"恢复"}}]})");
        const AwayLlmResponse response =
            runHttp({serverError, recovered}, 0, base, &captured);
        QVERIFY(response.ok);
        QCOMPARE(response.content, QStringLiteral("恢复"));
        QCOMPARE(captured.size(), 2);
    }

    // Timeout aborts and maps to errorCode timeout.
    {
        AwayAgentConfig timeoutConfig = base;
        timeoutConfig.timeoutMs = 150;
        timeoutConfig.maxRetries = 0;
        QVector<QByteArray> captured;
        const AwayLlmResponse response =
            runHttp({QByteArray()}, 500, timeoutConfig, &captured);
        QVERIFY(!response.ok);
        QCOMPARE(response.errorCode, QStringLiteral("timeout"));
        QCOMPARE(captured.size(), 1);
    }

    // Malformed HTTP response (connection error / no valid status) maps to offline.
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        AwayAgentConfig offlineConfig = base;
        offlineConfig.apiUrl = QStringLiteral("http://127.0.0.1:%1/v1/chat/completions")
                                   .arg(server.serverPort());
        offlineConfig.timeoutMs = 1000;
        offlineConfig.maxRetries = 0;
        AwayLlmResponse response;
        std::thread client([&]() { response = AwayAgent::callLlm(offlineConfig, body); });
        QVERIFY(server.waitForNewConnection(3000));
        QTcpSocket *sock = server.nextPendingConnection();
        QVERIFY(sock != nullptr);
        {
            QByteArray data;
            const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 3000;
            while (!data.contains("\r\n\r\n")
                   && QDateTime::currentMSecsSinceEpoch() < deadline) {
                if (sock->waitForReadyRead(100))
                    data += sock->readAll();
            }
        }
        sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                    "Content-Length: 1000\r\n\r\n{\"choices\":");
        sock->flush();
        sock->waitForBytesWritten(500);
        sock->disconnectFromHost();
        if (sock->state() != QAbstractSocket::UnconnectedState)
            sock->waitForDisconnected(500);
        delete sock;
        client.join();
        server.close();
        QVERIFY(!response.ok);
        QCOMPARE(response.errorCode, QStringLiteral("offline"));
        QVERIFY(response.errorMessage.contains(QStringLiteral("无法连接模型端点")));
    }

    // Invalid JSON in a 200 response maps to invalid_response.
    {
        QVector<QByteArray> captured;
        const AwayLlmResponse response = runHttp(
            {httpResponse(200, "OK", QByteArrayLiteral("not-json"))}, 0, base, &captured);
        QVERIFY(!response.ok);
        QCOMPARE(response.errorCode, QStringLiteral("invalid_response"));
    }
}

void TestCore::awayAgentStreamingSseAndSnapshots()
{
    auto runStreamingCall = [](const QByteArray &contentType, const QVector<QByteArray> &chunks,
                               QByteArray *captured, QVector<QString> *contentDeltas,
                               QVector<QString> *reasoningDeltas) -> AwayLlmResponse {
        QTcpServer server;
        if (!server.listen(QHostAddress::LocalHost, 0))
            return AwayLlmResponse{};
        AwayAgentConfig config;
        config.model = QStringLiteral("test-model");
        config.apiKey = QStringLiteral("sk-stream");
        config.apiUrl = QStringLiteral("http://127.0.0.1:%1/v1/chat/completions")
                            .arg(server.serverPort());
        config.timeoutMs = 3000;
        config.maxRetries = 0;
        std::mutex deltaMutex;
        config.onDelta = [&](const QString &content, const QString &reasoning) {
            std::lock_guard<std::mutex> lock(deltaMutex);
            if (contentDeltas)
                contentDeltas->push_back(content);
            if (reasoningDeltas)
                reasoningDeltas->push_back(reasoning);
        };
        QJsonObject body{{QStringLiteral("model"), QStringLiteral("test-model")},
                         {QStringLiteral("stream"), true},
                         {QStringLiteral("messages"),
                          QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                                 {QStringLiteral("content"), QStringLiteral("hi")}}}}};
        AwayLlmResponse response;
        std::thread client([&]() { response = AwayAgent::callLlm(config, body); });
        if (server.waitForNewConnection(5000)) {
            QTcpSocket *sock = server.nextPendingConnection();
            if (sock) {
                QByteArray request;
                const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 3000;
                while (!request.contains("\r\n\r\n")
                       && QDateTime::currentMSecsSinceEpoch() < deadline) {
                    if (sock->waitForReadyRead(100))
                        request += sock->readAll();
                }
                int contentLength = 0;
                const int headerEnd = request.indexOf("\r\n\r\n");
                if (headerEnd >= 0) {
                    for (const QByteArray &line : request.left(headerEnd).split('\n')) {
                        if (line.toLower().startsWith("content-length:"))
                            contentLength = line.mid(15).trimmed().toInt();
                    }
                }
                while (contentLength > 0 && request.size() < headerEnd + 4 + contentLength
                       && QDateTime::currentMSecsSinceEpoch() < deadline) {
                    if (sock->waitForReadyRead(100))
                        request += sock->readAll();
                }
                if (captured)
                    *captured = request;
                const QByteArray head = "HTTP/1.1 200 OK\r\nContent-Type: " + contentType
                    + "\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n";
                sock->write(head);
                sock->flush();
                sock->waitForBytesWritten(500);
                for (const QByteArray &chunk : chunks) {
                    if (sock->state() != QAbstractSocket::ConnectedState)
                        break;
                    sock->write(chunk);
                    sock->flush();
                    sock->waitForBytesWritten(500);
                    QThread::msleep(40);
                }
                sock->disconnectFromHost();
                if (sock->state() != QAbstractSocket::UnconnectedState)
                    sock->waitForDisconnected(500);
                delete sock;
            }
        }
        client.join();
        server.close();
        return response;
    };

    const QVector<QByteArray> sseChunks{
        R"raw(data: {"choices":[{"delta":{"reasoning_content":"想想"}}]})raw" "\n\n",
        R"raw(data: {"choices":[{"delta":{"content":"你"}}]})raw" "\n\n",
        R"raw(data: {"choices":[{"delta":{"content":"好"}}]})raw" "\n\n",
        R"raw(data: {"choices":[{"delta":{"tool_calls":[{"index":0,"id":"c1","type":"function","function":{"name":"read_file","arguments":"{\"pa"}}]}}]})raw"
            "\n\n",
        R"raw(data: {"choices":[{"delta":{"tool_calls":[{"index":0,"function":{"arguments":"th\":\"C:/x.txt\"}"}}]}}]})raw"
            "\n\n",
        "data: [DONE]\n\n"};
    QByteArray captured;
    QVector<QString> contentDeltas;
    QVector<QString> reasoningDeltas;
    const AwayLlmResponse sseResponse =
        runStreamingCall("text/event-stream", sseChunks, &captured, &contentDeltas,
                         &reasoningDeltas);
    QVERIFY(sseResponse.ok);
    QCOMPARE(sseResponse.content, QStringLiteral("你好"));
    QCOMPARE(sseResponse.reasoning, QStringLiteral("想想"));
    QCOMPARE(sseResponse.toolCalls.size(), 1);
    const QJsonObject sseFn = sseResponse.toolCalls.first()
                                  .toObject()
                                  .value(QStringLiteral("function"))
                                  .toObject();
    QCOMPARE(sseFn.value(QStringLiteral("name")).toString(), QStringLiteral("read_file"));
    const QJsonDocument sseArgs =
        QJsonDocument::fromJson(sseFn.value(QStringLiteral("arguments")).toString().toUtf8());
    QVERIFY(sseArgs.isObject());
    QCOMPARE(sseArgs.object().value(QStringLiteral("path")).toString(),
             QStringLiteral("C:/x.txt"));
    QCOMPARE(contentDeltas.join(QString()), QStringLiteral("你好"));
    QCOMPARE(reasoningDeltas.join(QString()), QStringLiteral("想想"));
    QVERIFY(captured.contains("\"stream\":true"));
    QVERIFY(captured.toLower().contains("accept: text/event-stream"));

    // Endpoint ignores stream:true and returns plain JSON: parse like before.
    const AwayLlmResponse jsonResponse = runStreamingCall(
        "application/json",
        {R"raw({"choices":[{"message":{"content":"回退"}}]})raw"}, nullptr, nullptr, nullptr);
    QVERIFY(jsonResponse.ok);
    QCOMPARE(jsonResponse.content, QStringLiteral("回退"));

    // Tool loop emits live snapshots even with a transport (non-SSE).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString probePath = QDir(dir.path()).filePath(QStringLiteral("probe.txt"));
    {
        QFile probe(probePath);
        QVERIFY(probe.open(QIODevice::WriteOnly));
        probe.write("hi");
    }
    AwayChatMessage incoming;
    incoming.id = QStringLiteral("0123456789abcdef");
    incoming.sender = QStringLiteral("peer");
    incoming.via = QStringLiteral("human");
    incoming.text = QStringLiteral("查看文件");
    incoming.at = QStringLiteral("2027-01-01T00:00:00");
    const QJsonObject argsObj{{QStringLiteral("path"), probePath}};
    const QJsonObject fnObj{
        {QStringLiteral("name"), QStringLiteral("stat_path")},
        {QStringLiteral("arguments"),
         QString::fromUtf8(QJsonDocument(argsObj).toJson(QJsonDocument::Compact))}};
    const QJsonObject callObj{{QStringLiteral("id"), QStringLiteral("call1")},
                              {QStringLiteral("type"), QStringLiteral("function")},
                              {QStringLiteral("function"), fnObj}};
    int round = 0;
    AwayAgentConfig streamConfig;
    streamConfig.configDir = dir.path();
    streamConfig.transport = [&](const QJsonObject &) {
        AwayLlmResponse r;
        r.ok = true;
        if (round++ == 0) {
            r.reasoning = QStringLiteral("先看");
            r.toolCalls.append(callObj);
        } else {
            r.reasoning = QStringLiteral("结束");
            r.content = QStringLiteral("**完成**");
        }
        return r;
    };
    QVector<AwayStreamSnapshot> snapshots;
    streamConfig.onStream = [&](const AwayStreamSnapshot &snapshot) {
        snapshots.push_back(snapshot);
    };
    AwayToolContext ctx;
    ctx.configDir = dir.path();
    const AwayHandlerReply reply = AwayAgent::handleChat({incoming}, ctx, streamConfig);
    QVERIFY(reply.ok);
    QCOMPARE(reply.reply, QStringLiteral("**完成**"));
    QVERIFY(reply.actions.size() >= 1);
    QVERIFY(!snapshots.isEmpty());
    QCOMPARE(snapshots.last().content, QStringLiteral("**完成**"));
    QVERIFY(snapshots.last().reasoning.contains(QStringLiteral("先看")));
    QVERIFY(snapshots.last().reasoning.contains(QStringLiteral("结束")));
    QCOMPARE(snapshots.last().actions.size(), reply.actions.size());
    bool sawAction = false;
    for (const AwayStreamSnapshot &snapshot : snapshots) {
        if (!snapshot.actions.isEmpty() && snapshot.actions.first().op == QLatin1String("stat_path"))
            sawAction = true;
    }
    QVERIFY(sawAction);
}

void TestCore::awayAgentSummaryAndRequester()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString configDir = QDir(dir.path()).filePath(QStringLiteral("cfg"));
    QVERIFY(QDir().mkpath(configDir));

    AwayProtocol::AwayExchange exchange;
    exchange.id = QStringLiteral("0123456789abcdef");
    exchange.peerDeviceId = QStringLiteral("peer000000000001");
    exchange.peerName = QStringLiteral("电脑 A");
    exchange.role = QStringLiteral("executor");
    exchange.status = QStringLiteral("closed");
    exchange.requestText = QStringLiteral("把报告发给 B");
    exchange.replyText = QStringLiteral("已发送 report.txt");
    AwayProtocol::AwayAction action;
    action.op = QStringLiteral("send_files");
    action.path = QStringLiteral("C:/tmp/report.txt");
    action.ok = true;
    exchange.actions.push_back(action);
    AwayProtocol::AwayTransfer transfer;
    transfer.direction = QStringLiteral("out");
    transfer.name = QStringLiteral("report.txt");
    transfer.size = 12;
    transfer.status = QStringLiteral("done");
    transfer.sha256 = QStringLiteral("abc");
    exchange.transfers.push_back(transfer);

    AwayAgentConfig config;
    config.configDir = configDir;
    config.model = QStringLiteral("summary-model");
    config.apiKey = QStringLiteral("sk-away-secret-summary");
    QJsonObject capturedSummaryBody;
    config.transport = [&](const QJsonObject &body) -> AwayLlmResponse {
        capturedSummaryBody = body;
        AwayLlmResponse response;
        response.ok = true;
        response.content = QStringLiteral("  \"摘要：已把报告发送给 B。\"  ");
        return response;
    };
    bool usedLlm = false;
    QString summary = AwayAgent::summarize(exchange, config, &usedLlm);
    QVERIFY(usedLlm);
    QCOMPARE(summary, QStringLiteral("已把报告发送给 B。"));
    QVERIFY(!capturedSummaryBody.contains(QStringLiteral("tools")));
    QVERIFY(!QJsonDocument(capturedSummaryBody).toJson().contains("sk-away-secret-summary"));
    QCOMPARE(capturedSummaryBody.value(QStringLiteral("model")).toString(),
             QStringLiteral("summary-model"));

    AwayAgentConfig failing = config;
    failing.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        AwayLlmResponse response;
        response.ok = false;
        response.errorCode = QStringLiteral("timeout");
        response.errorMessage = QStringLiteral("模型请求超时");
        return response;
    };
    usedLlm = true;
    summary = AwayAgent::summarize(exchange, failing, &usedLlm);
    QVERIFY(!usedLlm);
    QCOMPARE(summary, AwayProtocol::fallbackSummary(exchange));
    QVERIFY(summary.contains(QStringLiteral("电脑 A")));
    QVERIFY(summary.contains(QStringLiteral("执行 1 项操作")));

    usedLlm = true;
    summary = AwayAgent::summarize(exchange, AwayAgentConfig(), &usedLlm);
    QVERIFY(!usedLlm);
    QCOMPARE(summary, AwayProtocol::fallbackSummary(exchange));

    AwayAgentConfig longConfig = config;
    longConfig.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        AwayLlmResponse response;
        response.ok = true;
        response.content = QString(200, QChar(0x5B57));
        return response;
    };
    usedLlm = false;
    summary = AwayAgent::summarize(exchange, longConfig, &usedLlm);
    QVERIFY(usedLlm);
    QCOMPARE(summary.size(), 120);
    QCOMPARE(summary.at(119), QChar(0x2026));

    // Requester: one ask_peer call, then a tool-less explanation call.
    int llmCalls = 0;
    QVector<QJsonObject> requestBodies;
    int callbackCount = 0;
    QString callbackPeer;
    QString callbackText;
    AwayAgentConfig reqConfig;
    reqConfig.configDir = configDir;
    reqConfig.model = QStringLiteral("req-model");
    reqConfig.apiKey = QStringLiteral("sk-away-secret-req");
    reqConfig.transport = [&](const QJsonObject &body) -> AwayLlmResponse {
        requestBodies.push_back(body);
        ++llmCalls;
        AwayLlmResponse response;
        response.ok = true;
        response.httpStatus = 200;
        if (llmCalls == 1) {
            QJsonObject args;
            args.insert(QStringLiteral("peer"), QStringLiteral("电脑 A"));
            args.insert(QStringLiteral("text"), QStringLiteral("把报告发给我"));
            QJsonObject fn;
            fn.insert(QStringLiteral("name"), QStringLiteral("ask_peer"));
            fn.insert(QStringLiteral("arguments"),
                      QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
            QJsonObject call;
            call.insert(QStringLiteral("id"), QStringLiteral("req_1"));
            call.insert(QStringLiteral("type"), QStringLiteral("function"));
            call.insert(QStringLiteral("function"), fn);
            response.toolCalls = QJsonArray{call};
        } else {
            response.content = QStringLiteral("已请对方发送报告。");
        }
        return response;
    };
    AwayRequestOutcome fakeOutcome;
    fakeOutcome.ok = true;
    fakeOutcome.replyText = QStringLiteral("已发送");
    fakeOutcome.exchangeId = QStringLiteral("aaaaaaaaaaaaaaaa");
    fakeOutcome.summary = QStringLiteral("对方已完成");
    const AwayRequesterResult turn = AwayAgent::runRequesterTurn(
        QStringLiteral("把报告要过来"), QStringLiteral("电脑 A"), reqConfig,
        [&](const QString &peerArg, const QString &textArg) -> AwayRequestOutcome {
            ++callbackCount;
            callbackPeer = peerArg;
            callbackText = textArg;
            return fakeOutcome;
        });
    QVERIFY(turn.ok);
    QVERIFY(turn.askedPeer);
    QCOMPARE(callbackCount, 1);
    QCOMPARE(callbackPeer, QStringLiteral("电脑 A"));
    QCOMPARE(callbackText, QStringLiteral("把报告发给我"));
    QCOMPARE(turn.requestText, QStringLiteral("把报告发给我"));
    QCOMPARE(turn.reply, QStringLiteral("已请对方发送报告。"));
    QCOMPARE(requestBodies.size(), 2);
    QVERIFY(requestBodies.at(0).contains(QStringLiteral("tools")));
    QVERIFY(!requestBodies.at(1).contains(QStringLiteral("tools")));
    {
        QFile audit(QDir(configDir).filePath(QStringLiteral("away-audit.jsonl")));
        QVERIFY(audit.open(QIODevice::ReadOnly));
        QVERIFY(audit.readAll().contains("ask_peer"));
    }

    // A second ask_peer in the same user turn is rejected (callback runs once).
    int dupCallbacks = 0;
    int dupCalls = 0;
    AwayAgentConfig dupConfig = reqConfig;
    dupConfig.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        ++dupCalls;
        AwayLlmResponse response;
        response.ok = true;
        if (dupCalls == 1) {
            QJsonObject args;
            args.insert(QStringLiteral("peer"), QStringLiteral("电脑 A"));
            args.insert(QStringLiteral("text"), QStringLiteral("x"));
            QJsonObject fn;
            fn.insert(QStringLiteral("name"), QStringLiteral("ask_peer"));
            fn.insert(QStringLiteral("arguments"),
                      QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
            QJsonObject call1;
            call1.insert(QStringLiteral("id"), QStringLiteral("a"));
            call1.insert(QStringLiteral("type"), QStringLiteral("function"));
            call1.insert(QStringLiteral("function"), fn);
            QJsonObject call2 = call1;
            call2.insert(QStringLiteral("id"), QStringLiteral("b"));
            response.toolCalls = QJsonArray{call1, call2};
        } else {
            response.content = QStringLiteral("完成");
        }
        return response;
    };
    const AwayRequesterResult dupTurn = AwayAgent::runRequesterTurn(
        QStringLiteral("做事"), QStringLiteral("电脑 A"), dupConfig,
        [&](const QString &, const QString &) -> AwayRequestOutcome {
            ++dupCallbacks;
            AwayRequestOutcome outcome;
            outcome.ok = true;
            outcome.replyText = QStringLiteral("ok");
            outcome.exchangeId = QStringLiteral("bbbbbbbbbbbbbbbb");
            return outcome;
        });
    QCOMPARE(dupCallbacks, 1);
    QVERIFY(dupTurn.askedPeer);
    QCOMPARE(dupTurn.reply, QStringLiteral("完成"));
    QCOMPARE(dupCalls, 2);

    // No tool call -> clarification only, no remote call.
    int noToolCalls = 0;
    int noToolCallbacks = 0;
    AwayAgentConfig clarifyConfig = reqConfig;
    clarifyConfig.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        ++noToolCalls;
        AwayLlmResponse response;
        response.ok = true;
        response.content = QStringLiteral("请告诉我文件完整路径");
        return response;
    };
    const AwayRequesterResult clarify = AwayAgent::runRequesterTurn(
        QStringLiteral("找一下"), QStringLiteral("电脑 A"), clarifyConfig,
        [&](const QString &, const QString &) -> AwayRequestOutcome {
            ++noToolCallbacks;
            return AwayRequestOutcome{};
        });
    QVERIFY(clarify.ok);
    QVERIFY(!clarify.askedPeer);
    QCOMPARE(clarify.reply, QStringLiteral("请告诉我文件完整路径"));
    QCOMPARE(noToolCalls, 1);
    QCOMPARE(noToolCallbacks, 0);

    // LLM failure and unconfigured API.
    AwayAgentConfig failReq = reqConfig;
    failReq.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        AwayLlmResponse response;
        response.ok = false;
        response.errorCode = QStringLiteral("timeout");
        response.errorMessage = QStringLiteral("模型请求超时");
        return response;
    };
    const AwayRequesterResult failed = AwayAgent::runRequesterTurn(
        QStringLiteral("x"), QStringLiteral("电脑 A"), failReq,
        [&](const QString &, const QString &) -> AwayRequestOutcome { return AwayRequestOutcome{}; });
    QVERIFY(!failed.ok);
    QCOMPARE(failed.errorCode, QStringLiteral("llm_failed"));
    QVERIFY(failed.error.contains(QStringLiteral("超时")));

    const AwayRequesterResult unconfigured = AwayAgent::runRequesterTurn(
        QStringLiteral("x"), QStringLiteral("电脑 A"), AwayAgentConfig(),
        [&](const QString &, const QString &) -> AwayRequestOutcome { return AwayRequestOutcome{}; });
    QVERIFY(!unconfigured.ok);
    QCOMPARE(unconfigured.errorCode, QStringLiteral("not_configured"));
}

void TestCore::awayAgentBadAgentLoopback()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString base = dir.path();
    const QString cfgExecutor = QDir(base).filePath(QStringLiteral("cfg-executor"));
    const QString cfgRequester = QDir(base).filePath(QStringLiteral("cfg-requester"));
    NearbyStore storeExecutor(cfgExecutor);
    NearbyStore storeRequester(cfgRequester);
    QVERIFY(storeExecutor.load());
    QVERIFY(storeRequester.load());
    QVERIFY(storeExecutor.trustPeer(storeRequester.deviceId(), QStringLiteral("PC-B"),
                                    storeRequester.publicKeyBlob()));
    QVERIFY(storeRequester.trustPeer(storeExecutor.deviceId(), QStringLiteral("PC-A"),
                                     storeExecutor.publicKeyBlob()));
    const QString executorDir = QDir(base).filePath(QStringLiteral("recv-executor"));
    const QString requesterDir = QDir(base).filePath(QStringLiteral("recv-requester"));
    QVERIFY(QDir().mkpath(executorDir));
    QVERIFY(QDir().mkpath(requesterDir));

    AwayAgentConfig config;
    config.configDir = cfgExecutor;
    config.model = QStringLiteral("bad-agent");
    int llmCalls = 0;
    config.transport = [&](const QJsonObject &) -> AwayLlmResponse {
        ++llmCalls;
        AwayLlmResponse response;
        response.ok = true;
        if (llmCalls > 9) {
            response.content = QStringLiteral("循环之后完成");
            return response;
        }
        QJsonObject args;
        args.insert(QStringLiteral("path"),
                    QDir(base).filePath(QStringLiteral("missing-loop")));
        QJsonObject fn;
        fn.insert(QStringLiteral("name"), QStringLiteral("stat_path"));
        fn.insert(QStringLiteral("arguments"),
                  QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
        QJsonObject call;
        call.insert(QStringLiteral("id"), QStringLiteral("loop_%1").arg(llmCalls));
        call.insert(QStringLiteral("type"), QStringLiteral("function"));
        call.insert(QStringLiteral("function"), fn);
        response.toolCalls = QJsonArray{call};
        return response;
    };
    const AwayRequestHandler handler =
        [&](const AwayProtocol::Envelope &request, AwaySession &session) -> AwayHandlerReply {
        AwayToolContext ctx;
        ctx.configDir = cfgExecutor;
        ctx.exchangeId = session.exchangeId();
        ctx.peer = session.peerDeviceId();
        ctx.session = &session;
        ctx.backupBeforeWrite = true;
        return AwayAgent::handleRequest(request.body.value(QStringLiteral("text")).toString(),
                                        request.body.value(QStringLiteral("ops")).toArray(),
                                        ctx, config, &session);
    };
    const AwayLoopbackRun run =
        runAwayLoopback(storeExecutor, storeRequester, executorDir, requesterDir,
                        QStringLiteral("循环请求"), QStringList(), handler);
    QVERIFY2(run.executorRan, qPrintable(run.executor.error));
    QVERIFY2(run.requesterRan, qPrintable(run.requester.error));
    QVERIFY2(run.requester.ok, qPrintable(run.requester.error));
    QCOMPARE(run.requester.replyText, QStringLiteral("循环之后完成"));
    QCOMPARE(llmCalls, 10);
    QVERIFY(run.executor.ok);
    QCOMPARE(run.executor.handledCount, 1);
    QCOMPARE(run.executor.request.actions.size(), 9);
}

void TestCore::feelServiceMediaKindsAndSort()
{
    QCOMPARE(FeelService::mediaKind(QStringLiteral("a.JPG")), QStringLiteral("image"));
    QCOMPARE(FeelService::mediaKind(QStringLiteral("clip.MKV")), QStringLiteral("video"));
    QCOMPARE(FeelService::mediaKind(QStringLiteral("s.FLAC")), QStringLiteral("audio"));
    QCOMPARE(FeelService::mediaKind(QStringLiteral("notes.txt")), QStringLiteral("none"));
    QCOMPARE(FeelService::mediaKind(QStringLiteral("photo.heic")), QStringLiteral("none"));
    QCOMPARE(FeelService::formatDuration(0), QStringLiteral("0:00"));
    QCOMPARE(FeelService::formatDuration(65000), QStringLiteral("1:05"));
    QCOMPARE(FeelService::formatDuration(3723000), QStringLiteral("1:02:03"));

    QVERIFY(FeelService::naturalLess(QStringLiteral("img2.png"), QStringLiteral("img10.png")));
    QVERIFY(FeelService::naturalLess(QStringLiteral("A2"), QStringLiteral("a10")));
    QVERIFY(!FeelService::naturalLess(QStringLiteral("img10.png"), QStringLiteral("img2.png")));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir d(dir.path());
    QVERIFY(writeTestFile(d.filePath(QStringLiteral("clip.mp4")), "v"));
    QVERIFY(writeTestFile(d.filePath(QStringLiteral("img2.jpg")), "b"));
    QVERIFY(writeTestFile(d.filePath(QStringLiteral("img10.png")), "c"));
    QVERIFY(writeTestFile(d.filePath(QStringLiteral("song.mp3")), "s"));
    QVERIFY(writeTestFile(d.filePath(QStringLiteral("notes.txt")), "t"));
    QVERIFY(QDir().mkpath(d.filePath(QStringLiteral("sub"))));

    const QVariantList byName = FeelService::scanMediaDirectory(dir.path());
    QStringList names;
    for (const QVariant &v : byName)
        names.append(v.toMap().value(QStringLiteral("name")).toString());
    QCOMPARE(names, (QStringList{QStringLiteral("clip.mp4"), QStringLiteral("img2.jpg"),
                                 QStringLiteral("img10.png"), QStringLiteral("song.mp3")}));
    QCOMPARE(byName.first().toMap().value(QStringLiteral("kind")).toString(),
             QStringLiteral("video"));

    auto setTime = [](const QString &path, qint64 sec) {
        QFile f(path);
        if (!f.open(QIODevice::ReadWrite))
            return;
        f.setFileTime(QDateTime::fromSecsSinceEpoch(sec), QFileDevice::FileModificationTime);
    };
    setTime(d.filePath(QStringLiteral("clip.mp4")), 400);
    setTime(d.filePath(QStringLiteral("img2.jpg")), 300);
    setTime(d.filePath(QStringLiteral("img10.png")), 200);
    setTime(d.filePath(QStringLiteral("song.mp3")), 100);

    const QVariantList asc = FeelService::scanMediaDirectory(dir.path(), QStringLiteral("time_asc"));
    QStringList ascNames;
    for (const QVariant &v : asc)
        ascNames.append(v.toMap().value(QStringLiteral("name")).toString());
    QCOMPARE(ascNames, (QStringList{QStringLiteral("song.mp3"), QStringLiteral("img10.png"),
                                    QStringLiteral("img2.jpg"), QStringLiteral("clip.mp4")}));

    const QVariantList desc = FeelService::scanMediaDirectory(dir.path(), QStringLiteral("time_desc"));
    QCOMPARE(desc.first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("clip.mp4"));
    QCOMPARE(desc.last().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("song.mp3"));
}

void TestCore::feelServiceOpenQueueAndViewState()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    QTemporaryDir media;
    QVERIFY(media.isValid());
    const QDir d(media.path());
    auto makeImage = [&](const QString &name, const QColor &color) {
        QImage img(40, 20, QImage::Format_ARGB32);
        img.fill(color);
        return img.save(d.filePath(name));
    };
    QVERIFY(makeImage(QStringLiteral("a2.png"), Qt::red));
    QVERIFY(makeImage(QStringLiteral("a10.png"), Qt::green));
    QVERIFY(makeImage(QStringLiteral("b.jpg"), Qt::blue));
    QVERIFY(d.mkdir(QStringLiteral("album")));
    QVERIFY(writeTestFile(d.filePath(QStringLiteral("readme.txt")), "x"));

    Settings settings;
    settings.setFeelSortMode(QStringLiteral("name"));
    FeelService feel(&settings);
    const QString a10 = FeelService::normalizePath(d.filePath(QStringLiteral("a10.png")));
    feel.openFile(a10);
    QTRY_VERIFY(!feel.loading());
    QTRY_COMPARE(feel.playlist().size(), 3);
    QCOMPARE(feel.mediaKind(), QStringLiteral("image"));
    QVERIFY(FeelService::pathsEqual(feel.filePath(), a10));
    QCOMPARE(feel.fileName(), QStringLiteral("a10.png"));
    QCOMPARE(feel.currentIndex(), 1);
    QCOMPARE(feel.currentLabel(), QStringLiteral("2 / 3"));
    QVERIFY(feel.imageUrl().isLocalFile());
    QCOMPARE(feel.folderPath(), QDir::toNativeSeparators(media.path()));

    feel.previous();
    QCOMPARE(feel.currentIndex(), 0);
    QCOMPARE(feel.fileName(), QStringLiteral("a2.png"));
    QCOMPARE(feel.currentLabel(), QStringLiteral("1 / 3"));
    feel.previous();
    QCOMPARE(feel.currentIndex(), 2);
    QCOMPARE(feel.fileName(), QStringLiteral("b.jpg"));
    feel.next();
    QCOMPARE(feel.currentIndex(), 0);

    feel.setZoom(100.0);
    QCOMPARE(feel.zoom(), 8.0);
    feel.setZoom(0.001);
    QCOMPARE(feel.zoom(), 0.1);
    feel.resetZoom();
    QCOMPARE(feel.zoom(), 1.0);
    feel.zoomIn();
    QVERIFY(feel.zoom() > 1.0);
    feel.resetZoom();

    feel.rotateLeft();
    QCOMPARE(feel.rotation(), 270);
    feel.rotateRight();
    QCOMPARE(feel.rotation(), 0);
    feel.setRotation(450);
    QCOMPARE(feel.rotation(), 90);
    feel.setRotation(-90);
    QCOMPARE(feel.rotation(), 270);

    // Empty directory: prompt without switching the current media.
    QTemporaryDir emptyDir;
    QVERIFY(emptyDir.isValid());
    const QString beforePath = feel.filePath();
    feel.openDirectory(emptyDir.path());
    QTRY_VERIFY(!feel.loading());
    QTRY_VERIFY(!feel.error().isEmpty());
    QCOMPARE(feel.filePath(), beforePath);

    feel.openPath(d.filePath(QStringLiteral("missing.png")));
    QVERIFY(feel.error().contains(QStringLiteral("文件不存在")));

    // Browse a folder: library navigation keeps the current media, loads queue, no current index.
    feel.browseFolder(media.path());
    QTRY_VERIFY(!feel.loading());
    QTRY_COMPARE(feel.playlist().size(), 3);
    QCOMPARE(feel.currentIndex(), -1);
    QVERIFY(FeelService::pathsEqual(feel.filePath(), beforePath));
    QCOMPARE(feel.folderPath(), QDir::toNativeSeparators(media.path()));
    QCOMPARE(feel.libraryPath(), QDir::toNativeSeparators(media.path()));

    // CLI directory behavior: first sorted item opens.
    feel.openDirectory(media.path());
    QTRY_VERIFY(!feel.loading());
    QTRY_COMPARE(feel.currentIndex(), 0);
    QCOMPARE(feel.fileName(), QStringLiteral("a2.png"));
    QVERIFY(feel.error().isEmpty());

    // Library filters: kind / extension / search, filtered queue on open, no current reset.
    QCOMPARE(feel.mediaCount(), 3);
    QCOMPARE(feel.folderCount(), 1);
    QCOMPARE(feel.libraryItems().size(), 4);
    QCOMPARE(feel.libraryItems().at(0).toMap().value(QStringLiteral("kind")).toString(),
             QStringLiteral("folder"));
    QCOMPARE(feel.libraryItems().at(0).toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("album"));
    QCOMPARE(feel.extensionOptions(), (QStringList{QStringLiteral("jpg"), QStringLiteral("png")}));
    feel.setFilterExtension(QStringLiteral(".PNG"));
    QCOMPARE(feel.filterExtension(), QStringLiteral("png"));
    QCOMPARE(feel.libraryItems().size(), 2);
    feel.setSearchQuery(QStringLiteral("a2"));
    QCOMPARE(feel.libraryItems().size(), 1);
    feel.setSearchQuery(QString());
    feel.setFilterKind(QStringLiteral("video"));
    QCOMPARE(feel.libraryItems().size(), 0);
    feel.setFilterKind(QStringLiteral("image"));
    QCOMPARE(feel.libraryItems().size(), 2);
    feel.openLibraryIndex(1);
    QCOMPARE(feel.fileName(), QStringLiteral("a10.png"));
    QCOMPARE(feel.playlist().size(), 2);
    QCOMPARE(feel.currentIndex(), 1);
    feel.setFilterKind(QStringLiteral("all"));
    feel.setFilterExtension(QString());
    QCOMPARE(feel.libraryItems().size(), 4);
    QCOMPARE(feel.playlist().size(), 2);
    QVERIFY(FeelService::pathsEqual(feel.filePath(), a10));
    feel.setSearchQuery(QStringLiteral("a2"));
    QCOMPARE(feel.libraryItems().size(), 1);
    feel.setOcrEnabled(false);
    QVERIFY(feel.searchQuery().isEmpty());
    QCOMPARE(feel.libraryItems().size(), 4);
    feel.setOcrEnabled(true);

    // Favorites + rotation persistence (feel.db) and favorite filter.
    feel.openFile(a10);
    QTRY_VERIFY(!feel.loading());
    QVERIFY(!feel.currentFavorite());
    QVERIFY(feel.toggleFavorite(a10));
    QVERIFY(feel.currentFavorite());
    QCOMPARE(feel.favoritePaths().size(), 1);
    feel.setFilterKind(QStringLiteral("favorite"));
    QCOMPARE(feel.libraryItems().size(), 1);
    QCOMPARE(feel.libraryItems().at(0).toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("a10.png"));
    feel.setFilterKind(QStringLiteral("all"));
    feel.setRotation(90);
    QCOMPARE(feel.rotation(), 90);
    {
        Settings reloaded;
        FeelService second(&reloaded);
        QVERIFY(second.isFavorite(a10));
        QCOMPARE(second.favoritePaths().size(), 1);
        second.openFile(a10);
        QTRY_VERIFY(!second.loading());
        QCOMPARE(second.rotation(), 90);
        QVERIFY(second.currentFavorite());
    }

    // Rename: reject conflicts/invalid names, migrate store, keep current playing new path.
    QVERIFY(!feel.renameFile(a10, QStringLiteral("bad/name.png")));
    QVERIFY(!feel.renameFile(a10, QStringLiteral("a2.png")));
    QVERIFY(!feel.renameFile(a10, QStringLiteral("noext")));
    const QString a10renamed = FeelService::normalizePath(d.filePath(QStringLiteral("a10-renamed.png")));
    QVERIFY(feel.renameFile(a10, QStringLiteral("a10-renamed.png")));
    QVERIFY(QFileInfo::exists(a10renamed));
    QVERIFY(!QFileInfo::exists(a10));
    QVERIFY(FeelService::pathsEqual(feel.filePath(), a10renamed));
    QVERIFY(feel.currentFavorite());
    QVERIFY(feel.isFavorite(a10renamed));
    QCOMPARE(feel.rotation(), 90);
    QCOMPARE(feel.libraryItems().size(), 4);
    {
        Settings reloaded;
        FeelService third(&reloaded);
        QVERIFY(third.isFavorite(a10renamed));
        QVERIFY(!third.isFavorite(a10));
        third.openFile(a10renamed);
        QTRY_VERIFY(!third.loading());
        QCOMPARE(third.rotation(), 90);
    }

    // Folder cards, library navigation and history.
    const QString albumPath = FeelService::normalizePath(d.filePath(QStringLiteral("album")));
    QCOMPARE(feel.libraryPath(), QDir::toNativeSeparators(media.path()));
    feel.navigateLibrary(albumPath);
    QTRY_VERIFY(!feel.loading());
    QCOMPARE(feel.libraryPath(), albumPath);
    QCOMPARE(feel.folderCount(), 0);
    QCOMPARE(feel.mediaCount(), 0);
    QCOMPARE(feel.libraryItems().size(), 0);
    QVERIFY(feel.canGoBack());
    QVERIFY(!feel.canGoForward());
    QCOMPARE(feel.playlist().size(), 3);
    QCOMPARE(feel.currentIndex(), -1);
    QVERIFY(FeelService::pathsEqual(feel.filePath(), a10renamed));
    // Page history: visited pages include library folders; back/forward walk them.
    feel.navigateLibrary(media.path());
    QTRY_VERIFY(!feel.loading());
    QCOMPARE(feel.libraryPath(), QDir::toNativeSeparators(media.path()));
    QCOMPARE(feel.libraryItems().size(), 4);
    QVERIFY(feel.canGoBack());
    feel.goBack();
    QTRY_VERIFY(!feel.loading());
    QCOMPARE(feel.libraryPath(), albumPath);
    QVERIFY(feel.canGoForward());
    feel.goForward();
    QTRY_VERIFY(!feel.loading());
    QCOMPARE(feel.libraryPath(), QDir::toNativeSeparators(media.path()));
    feel.goBack();
    QTRY_VERIFY(!feel.loading());
    QCOMPARE(feel.libraryPath(), albumPath);
    feel.openLibraryIndex(0);
    QTRY_VERIFY(!feel.loading());
    QCOMPARE(feel.libraryPath(), albumPath);
    QVERIFY(feel.renameFile(albumPath, QStringLiteral("album2")));
    const QString album2Path = FeelService::normalizePath(d.filePath(QStringLiteral("album2")));
    QVERIFY(QFileInfo::exists(album2Path));
    QVERIFY(!QFileInfo::exists(albumPath));
    QCOMPARE(feel.libraryPath(), album2Path);

    // Selection mode, marquee range selection and move to subfolder.
    feel.navigateLibrary(media.path());
    QTRY_VERIFY(!feel.loading());
    QCOMPARE(feel.libraryPath(), QDir::toNativeSeparators(media.path()));
    QCOMPARE(feel.libraryItems().size(), 4);
    QVERIFY(!feel.selectionMode());
    QCOMPARE(feel.selectedCount(), 0);
    feel.toggleSelectionAt(0);
    QVERIFY(feel.selectionMode());
    QCOMPARE(feel.selectedCount(), 1);
    feel.toggleSelectionAt(0);
    QCOMPARE(feel.selectedCount(), 0);
    feel.toggleSelectAll();
    QCOMPARE(feel.selectedCount(), 4);
    feel.toggleSelectAll();
    QCOMPARE(feel.selectedCount(), 0);
    feel.beginMarquee(0);
    feel.updateMarquee(2);
    QCOMPARE(feel.selectedCount(), 3);
    feel.updateMarquee(1);
    QCOMPARE(feel.selectedCount(), 2);
    feel.endMarquee();
    feel.setSelectionMode(false);
    QCOMPARE(feel.selectedCount(), 0);
    int a2Idx = -1;
    for (int i = 0; i < feel.libraryItems().size(); ++i) {
        if (feel.libraryItems().at(i).toMap().value(QStringLiteral("name")).toString()
            == QStringLiteral("a2.png"))
            a2Idx = i;
    }
    QVERIFY(a2Idx >= 0);
    feel.toggleSelectionAt(a2Idx);
    QVERIFY(feel.moveSelectedTo(album2Path));
    QTRY_VERIFY(!feel.loading());
    QVERIFY(QFileInfo::exists(QDir(album2Path).filePath(QStringLiteral("a2.png"))));
    QVERIFY(!QFileInfo::exists(d.filePath(QStringLiteral("a2.png"))));
    QCOMPARE(feel.libraryItems().size(), 3);
    QCOMPARE(feel.selectedCount(), 0);
    QVERIFY(!feel.selectionMode());
    int album2Idx = -1;
    for (int i = 0; i < feel.libraryItems().size(); ++i) {
        if (feel.libraryItems().at(i).toMap().value(QStringLiteral("name")).toString()
            == QStringLiteral("album2"))
            album2Idx = i;
    }
    QVERIFY(album2Idx >= 0);
    feel.toggleSelectionAt(album2Idx);
    QVERIFY(!feel.moveSelectedTo(album2Path));
    QVERIFY(!feel.lastError().isEmpty());
    feel.setSelectionMode(false);

    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelShortcutsRegistryAndConflict()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    {
        Settings settings;
        FeelService feel(&settings);
        QVERIFY(feel.shortcuts().size() >= 30);
        QCOMPARE(feel.sequenceFor(QStringLiteral("global.openFile")), QStringLiteral("Ctrl+O"));
        QVERIFY(feel.isImplemented(QStringLiteral("global.openFile")));
        QVERIFY(feel.isImplemented(QStringLiteral("play.toggle")));
        QVERIFY(feel.isImplemented(QStringLiteral("play.bookmark")));

        const QString originalFolder = feel.sequenceFor(QStringLiteral("global.openFolder"));
        QVERIFY(!feel.rebindAction(QStringLiteral("global.openFolder"), QStringLiteral("Ctrl+O")));
        QVERIFY(feel.lastError().contains(QStringLiteral("冲突")));
        QCOMPARE(feel.sequenceFor(QStringLiteral("global.openFolder")), originalFolder);

        QVERIFY(!feel.rebindAction(QStringLiteral("play.drawer"), QString()));
        QVERIFY(feel.rebindAction(QStringLiteral("play.drawer"), QStringLiteral("J")));
        QCOMPARE(feel.sequenceFor(QStringLiteral("play.drawer")), QStringLiteral("J"));
        QVERIFY(settings.feelShortcuts().contains(QStringLiteral("play.drawer=J")));

        // Mutually exclusive contexts (play vs library) may share a key.
        QVERIFY(feel.rebindAction(QStringLiteral("play.delete"), QStringLiteral("Del")));
        // Global shortcuts conflict with every context.
        QVERIFY(!feel.rebindAction(QStringLiteral("global.fullscreen"), QStringLiteral("Space")));
        QVERIFY(feel.lastError().contains(QStringLiteral("冲突")));
    }
    {
        Settings settings2;
        FeelService feel2(&settings2);
        QCOMPARE(feel2.sequenceFor(QStringLiteral("play.drawer")), QStringLiteral("J"));
        QVERIFY(feel2.rebindAction(QStringLiteral("play.drawer"), QStringLiteral("I")));
        QCOMPARE(feel2.sequenceFor(QStringLiteral("play.drawer")), QStringLiteral("I"));
        QVERIFY(!settings2.feelShortcuts().contains(QStringLiteral("play.drawer=J")));
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelSettingsDefaultsAndPersistence()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    {
        Settings s;
        QCOMPARE(s.feelSeekStepSec(), 5);
        QCOMPARE(s.feelVolumeStepPct(), 5);
        QCOMPARE(s.feelVolume(), 19);
        QCOMPARE(s.feelPlayMode(), QStringLiteral("list"));
        QCOMPARE(s.feelSpeed(), 1.0);
        QCOMPARE(s.feelSortMode(), QStringLiteral("time_desc"));
        QCOMPARE(s.feelOcrEnabled(), true);
        QCOMPARE(s.feelDirectDelete(), true);
        QCOMPARE(s.feelShortcuts(), QStringList());

        s.setFeelSeekStepSec(99);
        s.setFeelVolumeStepPct(0);
        s.setFeelVolume(120);
        s.setFeelPlayMode(QStringLiteral("bogus"));
        s.setFeelSpeed(1.33);
        s.setFeelSortMode(QStringLiteral("time_desc"));
        s.setFeelOcrEnabled(false);
        s.setFeelDirectDelete(true);
        s.setFeelShortcuts({QStringLiteral("play.drawer=J")});

        QCOMPARE(s.feelSeekStepSec(), 30);
        QCOMPARE(s.feelVolumeStepPct(), 1);
        QCOMPARE(s.feelVolume(), 100);
        QCOMPARE(s.feelPlayMode(), QStringLiteral("list"));
        QCOMPARE(s.feelSpeed(), 1.0);
        QCOMPARE(s.feelSortMode(), QStringLiteral("time_desc"));
        QCOMPARE(s.feelOcrEnabled(), false);
        QCOMPARE(s.feelDirectDelete(), true);
    }
    {
        Settings s2;
        QCOMPARE(s2.feelSeekStepSec(), 30);
        QCOMPARE(s2.feelSortMode(), QStringLiteral("time_desc"));
        QCOMPARE(s2.feelDirectDelete(), true);
        QCOMPARE(s2.feelShortcuts(), (QStringList{QStringLiteral("play.drawer=J")}));
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelMediaEngineSwitchProbe()
{
    const QString dirPath = qEnvironmentVariable("FEEL_SWITCH_PROBE_MEDIA");
    if (dirPath.isEmpty())
        QSKIP("set FEEL_SWITCH_PROBE_MEDIA to a directory with videos");
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    Settings settings;
    FeelService feel(&settings);
    feel.openDirectory(dirPath);
    QTRY_VERIFY_WITH_TIMEOUT(!feel.loading(), 15000);
    qInfo() << "opened" << feel.fileName() << "count" << feel.playlist().size();
    for (int i = 0; i < 12; ++i) {
        qInfo() << "switch" << i << "from" << feel.fileName();
        feel.next();
        qInfo() << "now" << feel.fileName() << "kind" << feel.mediaKind();
        QTest::qWait(500);
        qInfo() << "pos" << feel.positionMs() << "dur" << feel.durationMs() << "playing" << feel.playing();
    }
    qInfo() << "auto-advance test";
    feel.next();
    qInfo() << "auto start" << feel.fileName();
    for (int i = 0; i < 24; ++i) {
        QTest::qWait(500);
        qInfo() << "t" << i << feel.fileName() << "pos" << feel.positionMs() << "dur" << feel.durationMs() << "playing" << feel.playing();
    }
    qunsetenv("TENDER_CONFIG_DIR");
}


void TestCore::feelMediaPreviewProbe()
{
    const QString file = qEnvironmentVariable("FEEL_PREVIEW_PROBE_MEDIA");
    if (file.isEmpty())
        QSKIP("set FEEL_PREVIEW_PROBE_MEDIA to a video file");
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    Settings settings;
    FeelService feel(&settings);
    feel.openFile(file);
    QTRY_VERIFY_WITH_TIMEOUT(feel.mediaKind() == QStringLiteral("video"), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(feel.durationMs() > 0, 8000);
    const qint64 dur = feel.durationMs();
    const double fracs[] = {0.2, 0.5, 0.8};
    for (double frac : fracs) {
        QSignalSpy spy(&feel, &FeelService::previewImageChanged);
        feel.requestPreview(qint64(dur * frac));
        QTRY_VERIFY_WITH_TIMEOUT(spy.count() > 0, 6000);
        const QImage img = feel.previewImage();
        QCOMPARE(img.size(), QSize(180, 132));
        int bright = 0;
        for (int y = 0; y < img.height(); y += 2) {
            const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < img.width(); x += 2) {
                if (qGray(row[x]) > 16)
                    ++bright;
            }
        }
        QVERIFY2(bright > 20, qPrintable(QStringLiteral("frame at %1 is black").arg(frac)));
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelOcrProbe()
{
    const QString file = qEnvironmentVariable("FEEL_OCR_PROBE_IMAGE");
    if (file.isEmpty())
        QSKIP("set FEEL_OCR_PROBE_IMAGE to an image file");
    const QVariantMap res = OcrService::recognizeFile(file, QStringLiteral("auto"));
    QVERIFY2(res.value(QStringLiteral("ok")).toBool(),
             qPrintable(res.value(QStringLiteral("error")).toString()));
    const QString text = res.value(QStringLiteral("text")).toString();
    qInfo() << "OCR text:" << text;
    QVERIFY(!text.trimmed().isEmpty());
}

void TestCore::feelShortcutSpecialKeys()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    {
        Settings settings;
        FeelService feel(&settings);
        QVERIFY(feel.rebindAction(QStringLiteral("play.speedUp"), QStringLiteral("]")));
        QCOMPARE(feel.sequenceFor(QStringLiteral("play.speedUp")), QStringLiteral("]"));
        QVERIFY(feel.rebindAction(QStringLiteral("play.speedDown"), QStringLiteral("[")));
        QCOMPARE(feel.sequenceFor(QStringLiteral("play.speedDown")), QStringLiteral("["));
        QVERIFY(feel.rebindAction(QStringLiteral("play.zoomIn"), QStringLiteral("=")));
        QCOMPARE(feel.sequenceFor(QStringLiteral("play.zoomIn")), QStringLiteral("="));
        QVERIFY(feel.rebindAction(QStringLiteral("play.zoomOut"), QStringLiteral("-")));
        QCOMPARE(feel.sequenceFor(QStringLiteral("play.zoomOut")), QStringLiteral("-"));
        const QVariantList shortcuts = feel.shortcuts();
        for (const QVariant &raw : shortcuts) {
            const QVariantMap item = raw.toMap();
            QVERIFY2(!item.value(QStringLiteral("sequence")).toString().isEmpty(),
                     qPrintable(item.value(QStringLiteral("id")).toString()));
        }
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelVirtualKeyMapping()
{
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("Left")), int(VK_LEFT));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("Right")), int(VK_RIGHT));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("Ctrl+Left")), int(VK_LEFT));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("Up")), int(VK_UP));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("[")), int(VK_OEM_4));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("]")), int(VK_OEM_6));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("-")), int(VK_OEM_MINUS));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("=")), int(VK_OEM_PLUS));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("j")), int('J'));
    QCOMPARE(FeelService::virtualKeyForSequence(QStringLiteral("F5")), 0);
    QCOMPARE(FeelService::virtualKeyForSequence(QString()), 0);
}

void TestCore::feelLogRotationAndPrune()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    QCOMPARE(FeelLog::logFile(), QDir(cfg.path()).filePath(QStringLiteral("logs/feel.log")));
    const QString chunk(200 * 1024, QLatin1Char('x'));
    for (int i = 0; i < 12; ++i)
        FeelLog::write(QStringLiteral("%1").arg(chunk));
    const QDir logs(FeelLog::logDir());
    const QStringList entries = logs.entryList({QStringLiteral("feel.log*")}, QDir::Files);
    QVERIFY(entries.size() <= 3);
    QVERIFY(logs.exists(QStringLiteral("feel.log")));
    QVERIFY(logs.exists(QStringLiteral("feel.log.1")));
    QVERIFY(!logs.exists(QStringLiteral("feel.log.3")));
    for (const QString &name : entries)
        QVERIFY2(QFileInfo(logs.filePath(name)).size() <= 1024 * 1024, qPrintable(name));

    QTemporaryDir thumbs;
    QVERIFY(thumbs.isValid());
    const QDir td(thumbs.path());
    QDate oldDate = QDate::currentDate().addDays(-90);
    for (int i = 0; i < 5; ++i) {
        const QString path = td.filePath(QStringLiteral("thumb%1.png").arg(i));
        QImage img(8, 8, QImage::Format_ARGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(path));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(QDateTime(oldDate.addDays(i), QTime(12, 0)),
                              QFileDevice::FileModificationTime));
        f.close();
    }
    const int removed = FeelLog::pruneThumbCache(thumbs.path(), 2, 36500);
    QCOMPARE(removed, 3);
    QCOMPARE(td.entryList({QStringLiteral("*.png")}, QDir::Files).size(), 2);
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelThumbProviderLru()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir d(dir.path());
    QStringList paths;
    for (int i = 0; i < 4; ++i) {
        const QString path = d.filePath(QStringLiteral("img%1.png").arg(i));
        QImage img(64, 48, QImage::Format_ARGB32);
        img.fill(QColor::fromHsv(i * 60, 200, 200));
        QVERIFY(img.save(path));
        paths.append(path);
    }
    for (const QString &path : paths) {
        QCOMPARE(FeelThumbProvider::decodeId(FeelThumbProvider::encodePath(path)), path);
        QVERIFY(FeelThumbProvider::urlForPath(path).startsWith(QStringLiteral("image://feelthumb/")));
    }
    FeelThumbProvider provider(2);
    QSize size;
    auto request = [&](const QString &path) {
        return provider.requestImage(FeelThumbProvider::encodePath(path), &size, QSize(32, 24));
    };
    QVERIFY(!request(paths.at(0)).isNull());
    QCOMPARE(provider.count(), 1);
    QVERIFY(!request(paths.at(1)).isNull());
    QCOMPARE(provider.count(), 2);
    QVERIFY(!request(paths.at(2)).isNull());
    QCOMPARE(provider.count(), 2);
    QVERIFY(!request(paths.at(1)).isNull()); // move img1 to front
    QVERIFY(!request(paths.at(3)).isNull()); // evicts img2, keeps img1
    QCOMPARE(provider.count(), 2);
    // Cache hit for img1; img2 was evicted and re-read on demand.
    QVERIFY(!request(paths.at(1)).isNull());
    QCOMPARE(provider.count(), 2);
    QVERIFY(!request(paths.at(2)).isNull());
    QCOMPARE(provider.count(), 2);
    QVERIFY(!provider.requestImage(QStringLiteral("bogus!!"), &size, QSize(10, 10)).isNull());
    QCOMPARE(size, QSize(1, 1));
}

void TestCore::feelLegacyFeelConfigMigration()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    QTemporaryDir legacyRoot;
    QVERIFY(legacyRoot.isValid());
    const QDir legacyDir(legacyRoot.path());
    QVERIFY(legacyDir.mkpath(QStringLiteral("Feel")));
    const QString legacyPath = legacyDir.filePath(QStringLiteral("Feel/config.json"));
    auto writeLegacy = [&](const QByteArray &json) {
        QFile f(legacyPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(json);
        f.close();
    };
    writeLegacy(R"({"Player":{"SeekStepSec":12,"VolumeStepPct":7,"Volume":55,"PlayMode":"one","Speed":1.5},"Library":{"SortMode":"time_desc","OcrEnabled":false},"Files":{"DirectDelete":true},"Shortcuts":{"Custom":["play.drawer=J"]}})");
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    qputenv("TENDER_LEGACY_FEEL_CONFIG", legacyPath.toUtf8());
    {
        Settings s;
        QCOMPARE(s.feelSeekStepSec(), 12);
        QCOMPARE(s.feelVolumeStepPct(), 7);
        QCOMPARE(s.feelVolume(), 55);
        QCOMPARE(s.feelPlayMode(), QStringLiteral("one"));
        QCOMPARE(s.feelSpeed(), 1.5);
        QCOMPARE(s.feelSortMode(), QStringLiteral("time_desc"));
        QCOMPARE(s.feelOcrEnabled(), false);
        QCOMPARE(s.feelDirectDelete(), true);
        QCOMPARE(s.feelShortcuts(), (QStringList{QStringLiteral("play.drawer=J")}));
    }
    // Second launch must never re-import and overwrite user changes.
    {
        Settings s;
        s.setFeelVolume(70);
    }
    writeLegacy(R"({"Player":{"Volume":99}})");
    {
        Settings s;
        QCOMPARE(s.feelVolume(), 70);
    }
    // Flat "Group/Key" legacy shape and existing feel.* blocking migration.
    QTemporaryDir cfg2;
    QVERIFY(cfg2.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg2.path().toUtf8());
    writeLegacy(R"({"Player/SeekStepSec":9,"Player/PlayMode":"shuffle"})");
    {
        Settings s;
        QCOMPARE(s.feelSeekStepSec(), 9);
        QCOMPARE(s.feelPlayMode(), QStringLiteral("shuffle"));
    }
    QTemporaryDir cfg3;
    QVERIFY(cfg3.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg3.path().toUtf8());
    {
        Settings s;
        s.setFeelVolume(33);
    }
    writeLegacy(R"({"Player":{"Volume":99}})"); // legacyWrite is ignored because marker/feel.* present in cfg3? marker absent but feel.volume exists
    {
        Settings s;
        QCOMPARE(s.feelVolume(), 33);
    }
    qunsetenv("TENDER_LEGACY_FEEL_CONFIG");
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelRenameReleasesMediaHandle()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    QTemporaryDir media;
    QVERIFY(media.isValid());
    const QDir d(media.path());
    const QString wavPath = d.filePath(QStringLiteral("tone.wav"));
    {
        // Minimal 16-bit PCM mono WAV (0.4 s of silence @ 8 kHz).
        QByteArray pcm;
        pcm.reserve(6400);
        for (int i = 0; i < 3200; ++i)
            pcm.append(2, '\0');
        QByteArray wav;
        auto u32 = [](QByteArray &b, quint32 v) {
            char raw[4];
            std::memcpy(raw, &v, 4);
            b.append(raw, 4);
        };
        auto u16 = [](QByteArray &b, quint16 v) {
            char raw[2];
            std::memcpy(raw, &v, 2);
            b.append(raw, 2);
        };
        wav.append("RIFF");
        u32(wav, 36 + pcm.size());
        wav.append("WAVE");
        wav.append("fmt ");
        u32(wav, 16);
        u16(wav, 1);
        u16(wav, 1);
        u32(wav, 8000);
        u32(wav, 8000 * 2);
        u16(wav, 2);
        u16(wav, 16);
        wav.append("data");
        u32(wav, pcm.size());
        wav.append(pcm);
        QFile f(wavPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(wav);
        f.close();
    }
    {
        Settings s;
        FeelService feel(&s);
        feel.openFile(wavPath);
        QTRY_VERIFY(!feel.loading());
        QCOMPARE(feel.mediaKind(), QStringLiteral("audio"));
        QTRY_VERIFY_WITH_TIMEOUT(feel.durationMs() > 0, 5000);
        QVERIFY(feel.renameFile(wavPath, QStringLiteral("renamed.wav")));
        const QString newPath = d.filePath(QStringLiteral("renamed.wav"));
        QVERIFY(QFileInfo::exists(newPath));
        QVERIFY(!QFileInfo::exists(wavPath));
        QVERIFY(FeelService::pathsEqual(feel.filePath(), newPath));
    }
    // Engine released the handle: renaming back succeeds immediately.
    QVERIFY(QFile::rename(d.filePath(QStringLiteral("renamed.wav")), wavPath));
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelPauseWhenWindowHidden()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    QTemporaryDir media;
    QVERIFY(media.isValid());
    const QDir d(media.path());
    const QString wavPath = d.filePath(QStringLiteral("tone.wav"));
    {
        // Minimal 16-bit PCM mono WAV (2 s square wave @ 8 kHz) so the Media
        // Foundation engine really enters the playing state.
        QByteArray pcm;
        pcm.reserve(32000);
        for (int i = 0; i < 16000; ++i) {
            const qint16 sample = ((i / 20) % 2) ? 8000 : -8000;
            pcm.append(reinterpret_cast<const char *>(&sample), 2);
        }
        QByteArray wav;
        auto u32 = [](QByteArray &b, quint32 v) {
            char raw[4];
            std::memcpy(raw, &v, 4);
            b.append(raw, 4);
        };
        auto u16 = [](QByteArray &b, quint16 v) {
            char raw[2];
            std::memcpy(raw, &v, 2);
            b.append(raw, 2);
        };
        wav.append("RIFF");
        u32(wav, 36 + pcm.size());
        wav.append("WAVE");
        wav.append("fmt ");
        u32(wav, 16);
        u16(wav, 1);
        u16(wav, 1);
        u32(wav, 8000);
        u32(wav, 8000 * 2);
        u16(wav, 2);
        u16(wav, 16);
        wav.append("data");
        u32(wav, pcm.size());
        wav.append(pcm);
        QFile f(wavPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(wav);
        f.close();
    }
    {
        Settings s;
        FeelService feel(&s);
        feel.setWindowVisible(true);
        feel.openFile(wavPath);
        QTRY_VERIFY_WITH_TIMEOUT(feel.playing(), 5000);
        // Closing/hiding the window pauses playback.
        feel.setWindowVisible(false);
        QVERIFY(!feel.playing());
        QTest::qWait(250);
        QVERIFY(!feel.playing());
        // Showing the window again must not auto-resume audio.
        feel.setWindowVisible(true);
        QTest::qWait(250);
        QVERIFY(!feel.playing());
        // Explicit resume still works; pausePlayback is idempotent.
        feel.togglePlayback();
        QVERIFY(feel.playing());
        feel.pausePlayback();
        QVERIFY(!feel.playing());
        feel.pausePlayback();
        QVERIFY(!feel.playing());
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::feelRotationFollowsContentAcrossMove()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    QTemporaryDir media;
    QVERIFY(media.isValid());
    const QDir d(media.path());
    const QString first = d.filePath(QStringLiteral("photo.png"));
    {
        QImage img(64, 40, QImage::Format_ARGB32);
        img.fill(Qt::blue);
        QVERIFY(img.save(first));
    }
    {
        Settings s;
        FeelService feel(&s);
        feel.openFile(first);
        QTRY_VERIFY(!feel.loading());
        QCOMPARE(feel.rotation(), 0);
        feel.rotateRight();
        QCOMPARE(feel.rotation(), 90);
    }
    // Move the file to a different folder/location and reopen it: rotation
    // follows the content even though the path changed.
    QVERIFY(d.mkpath(QStringLiteral("moved")));
    const QString moved = d.filePath(QStringLiteral("moved/renamed_photo.png"));
    QVERIFY(QFile::rename(first, moved));
    {
        Settings s;
        FeelService feel(&s);
        feel.openFile(moved);
        QTRY_VERIFY(!feel.loading());
        QCOMPARE(feel.rotation(), 90);
        // Resetting to 0 clears the content-keyed record too.
        feel.setRotation(0);
        QCOMPARE(feel.rotation(), 0);
    }
    const QString copy = d.filePath(QStringLiteral("copy_of_photo.png"));
    QVERIFY(QFile::copy(moved, copy));
    {
        Settings s;
        FeelService feel(&s);
        feel.openFile(copy);
        QTRY_VERIFY(!feel.loading());
        QCOMPARE(feel.rotation(), 0);
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::mediaAssociationApplyRestore()
{
    class FakeMediaRegistry : public MediaRegistry
    {
    public:
        bool keyExists(const QString &subKey) const override
        {
            if (keys.contains(subKey))
                return true;
            const QString prefix = subKey + QLatin1Char('\\');
            for (auto it = keys.constBegin(); it != keys.constEnd(); ++it) {
                if ((*it).startsWith(prefix))
                    return true;
            }
            return false;
        }
        bool readString(const QString &subKey, const QString &name, QString *value,
                        bool *isExpand = nullptr) const override
        {
            const auto kit = values.constFind(subKey);
            if (kit == values.constEnd() || !kit->contains(name))
                return false;
            if (value)
                *value = kit->value(name);
            if (isExpand)
                *isExpand = false;
            return true;
        }
        bool writeString(const QString &subKey, const QString &name, const QString &value,
                         bool expand = false) override
        {
            Q_UNUSED(expand);
            keys.insert(subKey);
            QStringList parts = subKey.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
            QString prefix;
            for (const QString &p : parts) {
                prefix = prefix.isEmpty() ? p : (prefix + QLatin1Char('\\') + p);
                keys.insert(prefix);
            }
            values[subKey].insert(name, value);
            return true;
        }
        bool deleteValue(const QString &subKey, const QString &name) override
        {
            auto it = values.find(subKey);
            if (it != values.end())
                it->remove(name);
            return true;
        }
        bool deleteTree(const QString &subKey) override
        {
            const QString prefix = subKey + QLatin1Char('\\');
            keys.remove(subKey);
            values.remove(subKey);
            QList<QString> doomedKeys;
            for (const QString &k : keys) {
                if (k.startsWith(prefix))
                    doomedKeys.append(k);
            }
            for (const QString &k : doomedKeys)
                keys.remove(k);
            QList<QString> doomedValues;
            for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
                if (it.key().startsWith(prefix))
                    doomedValues.append(it.key());
            }
            for (const QString &k : doomedValues)
                values.remove(k);
            return true;
        }
        bool lastWriteTime(const QString &subKey, quint64 *fileTime) const override
        {
            if (!keys.contains(subKey))
                return false;
            *fileTime = 0x01DD934B2CBE9260ULL;
            return true;
        }

        QSet<QString> keys;
        QHash<QString, QHash<QString, QString>> values;
    };

    QCOMPARE(MediaAssociation::computeLatestHashForCanonical(QStringLiteral(
                 "copyright (c) microsoft. all rights reserved {3822b7ca-c2f4-4889-b8cc-4ce39a8fb81c}"
                 ".pdd01dcb06ea49f32a0b4deb148-0249-44c4-a8d3-5409e822c599msedgepdf"
                 "s-1-5-21-673349297-2269585490-1023937497-500")),
             QStringLiteral("JOBZ2dl4dKM="));

    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    {
        Settings s;
        QCOMPARE(s.feelTakeover(), true);
        QCOMPARE(s.feelTakeoverStatus(), QStringLiteral("disabled"));
        s.setFeelTakeover(false);
        QCOMPARE(s.feelTakeover(), false);
        s.setFeelTakeover(true);
        s.setFeelTakeoverStatus(QStringLiteral("ok"));
        QCOMPARE(s.feelTakeover(), true);
        QCOMPARE(s.feelTakeoverStatus(), QStringLiteral("ok"));
    }
    {
        Settings s2;
        QCOMPARE(s2.feelTakeover(), true);
        QCOMPARE(s2.feelTakeoverStatus(), QStringLiteral("ok"));
        s2.setFeelTakeover(false);
    }

    FakeMediaRegistry reg;
    const QString jpg = QStringLiteral(".jpg");
    const QString png = QStringLiteral(".png");
    // Existing .jpg association: class default + UserChoice; .png has nothing.
    QVERIFY(reg.writeString(MediaAssociation::extSubKey(jpg), QString(),
                            QStringLiteral("AppX.Photos"), false));
    QVERIFY(reg.writeString(MediaAssociation::userChoiceSubKey(jpg), QStringLiteral("ProgId"),
                            QStringLiteral("AppX.Photos"), false));
    QVERIFY(reg.writeString(MediaAssociation::userChoiceSubKey(jpg), QStringLiteral("Hash"),
                            QStringLiteral("hash-123"), false));
    QVERIFY(reg.writeString(MediaAssociation::userChoiceLatestSubKey(jpg), QStringLiteral("Hash"),
                            QStringLiteral("latest-hash"), false));
    QVERIFY(reg.writeString(MediaAssociation::userChoiceLatestProgIdSubKey(jpg),
                            QStringLiteral("ProgId"), QStringLiteral("Applications\\Feel.exe"),
                            false));

    const QString backup = QDir(cfg.path()).filePath(QStringLiteral("media-association.json"));
    MediaAssociation assoc(&reg, QStringLiteral("C:/Apps/Tender.exe"), backup);
    QVERIFY(!MediaAssociation::defaultExtensions().contains(QStringLiteral(".ts")));
    QVERIFY(MediaAssociation::defaultExtensions().contains(QStringLiteral(".webp")));
    QCOMPARE(MediaAssociation::expectedCommand(QStringLiteral("C:/Apps/Tender.exe")),
             QStringLiteral("\"C:\\Apps\\Tender.exe\" --feel-open \"%1\""));

    MediaAssociationResult res = assoc.apply();
    QVERIFY2(res.ok, qPrintable(res.error));
    QCOMPARE(res.status, QStringLiteral("ok"));
    QVERIFY(QFileInfo::exists(backup));
    QString data;
    QVERIFY(reg.readString(MediaAssociation::commandSubKey(), QString(), &data));
    QCOMPARE(data, MediaAssociation::expectedCommand(QStringLiteral("C:/Apps/Tender.exe")));
    for (const QString &ext : MediaAssociation::defaultExtensions()) {
        QVERIFY2(reg.readString(MediaAssociation::extSubKey(ext), QString(), &data),
                 qPrintable(ext));
        QCOMPARE(data, MediaAssociation::progId());
        QVERIFY2(!reg.keyExists(MediaAssociation::userChoiceSubKey(ext)), qPrintable(ext));
        QVERIFY2(reg.readString(MediaAssociation::userChoiceLatestProgIdSubKey(ext),
                                QStringLiteral("ProgId"), &data),
                 qPrintable(ext));
        QCOMPARE(data, MediaAssociation::progId());
        QVERIFY2(reg.readString(MediaAssociation::userChoiceLatestSubKey(ext),
                                QStringLiteral("Hash"), &data),
                 qPrintable(ext));
        QVERIFY2(!data.isEmpty(), qPrintable(ext));
    }
    MediaAssociationResult probe = assoc.probe();
    QVERIFY(probe.ok);
    QCOMPARE(probe.status, QStringLiteral("ok"));

    // User override reappears -> probe detects it; repair re-applies.
    QVERIFY(reg.writeString(MediaAssociation::userChoiceSubKey(jpg), QStringLiteral("ProgId"),
                            QStringLiteral("Other.App"), false));
    QVERIFY(!assoc.probe().ok);
    MediaAssociationResult repaired = assoc.reconcile(true);
    QVERIFY(repaired.ok);
    QCOMPARE(repaired.status, QStringLiteral("repaired"));
    QVERIFY(!reg.keyExists(MediaAssociation::userChoiceSubKey(jpg)));

    res = assoc.restore();
    QVERIFY2(res.ok, qPrintable(res.error));
    QCOMPARE(res.status, QStringLiteral("disabled"));
    QVERIFY(!QFileInfo::exists(backup));
    QVERIFY(reg.readString(MediaAssociation::extSubKey(jpg), QString(), &data));
    QCOMPARE(data, QStringLiteral("AppX.Photos"));
    QVERIFY(reg.readString(MediaAssociation::userChoiceSubKey(jpg), QStringLiteral("ProgId"),
                           &data));
    QCOMPARE(data, QStringLiteral("AppX.Photos"));
    QVERIFY(reg.readString(MediaAssociation::userChoiceSubKey(jpg), QStringLiteral("Hash"),
                           &data));
    QCOMPARE(data, QStringLiteral("hash-123"));
    QVERIFY(reg.readString(MediaAssociation::userChoiceLatestSubKey(jpg), QStringLiteral("Hash"),
                           &data));
    QCOMPARE(data, QStringLiteral("latest-hash"));
    QVERIFY(reg.readString(MediaAssociation::userChoiceLatestProgIdSubKey(jpg),
                           QStringLiteral("ProgId"), &data));
    QCOMPARE(data, QStringLiteral("Applications\\Feel.exe"));
    QVERIFY(!reg.keyExists(MediaAssociation::extSubKey(png)));
    QVERIFY(!reg.keyExists(MediaAssociation::progIdKey()));
    QCOMPARE(assoc.probe().status, QStringLiteral("disabled"));

    // Second apply/restore cycle is clean.
    QVERIFY(assoc.apply().ok);
    QVERIFY(assoc.restore().ok);
    QVERIFY(reg.readString(MediaAssociation::extSubKey(jpg), QString(), &data));
    QCOMPARE(data, QStringLiteral("AppX.Photos"));
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::cursorStateMapping()
{
    const QVector<CursorStateSpec> specs = CursorService::stateSpecs();
    QCOMPARE(specs.size(), 16);
    int official = 0;
    QSet<DWORD> ids;
    QSet<QString> names;
    for (const CursorStateSpec &spec : specs) {
        QVERIFY(!spec.name.isEmpty());
        QVERIFY(!spec.file.isEmpty());
        QVERIFY2(!ids.contains(spec.id), qPrintable(spec.name));
        QVERIFY2(!names.contains(spec.name), qPrintable(spec.name));
        ids.insert(spec.id);
        names.insert(spec.name);
        if (spec.official)
            ++official;
        QCOMPARE(spec.animated, spec.file.endsWith(QStringLiteral(".ani")));
        if (spec.name == QStringLiteral("wait") || spec.name == QStringLiteral("appstarting"))
            QVERIFY(spec.animated);
    }
    QCOMPARE(official, 13);
    for (const char *required : {"arrow", "ibeam", "wait", "appstarting", "cross", "up", "hand",
                                 "no", "sizeall", "sizens", "sizewe", "sizenwse", "sizenesw"}) {
        QVERIFY2(names.contains(QString::fromLatin1(required)), required);
    }
    QCOMPARE(CursorService::specForName(QStringLiteral("arrow"))->hotspot, QPoint(2, 2));
    QCOMPARE(CursorService::specForName(QStringLiteral("hand"))->hotspot, QPoint(13, 3));
    QVERIFY(CursorService::specForName(QStringLiteral("nope")) == nullptr);
}

void TestCore::cursorSettingsAndProbe()
{
    // Settings defaults / persistence.
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    {
        Settings s;
        QCOMPARE(s.cursorCustom(), true);
        QSignalSpy spy(&s, &Settings::cursorChanged);
        s.setCursorCustom(false);
        QCOMPARE(spy.count(), 1);
        s.setCursorCustom(false); // unchanged -> no signal
        QCOMPARE(spy.count(), 1);
    }
    {
        Settings s2;
        QCOMPARE(s2.cursorCustom(), false);
    }
    qunsetenv("TENDER_CONFIG_DIR");

    // Read-only probe must not crash and must expose 16 states.
    const QJsonObject probe = CursorService::probeObject();
    QVERIFY(probe.contains(QStringLiteral("states")));
    QCOMPARE(probe.value(QStringLiteral("states")).toArray().size(), 16);
    QVERIFY(probe.value(QStringLiteral("cursorWidth")).toInt() > 0);
    QVERIFY(probe.contains(QStringLiteral("ownerActive")));
}

void TestCore::magnifierHotkeyPeek()
{
    HotkeyState st;
    // First Ctrl down (not swallowed, passed through to apps) arms the peek.
    auto r = st.onKey(HotkeyState::KeyLControl, true, false);
    QCOMPARE(r.action, QStringLiteral("magnifierCtrlDown"));
    QVERIFY(!r.swallow);
    // Auto-repeat while held must not re-arm.
    r = st.onKey(HotkeyState::KeyLControl, true, false);
    QVERIFY(r.action.isEmpty());
    // Second Ctrl key: still one gesture, and releasing one keeps Ctrl held.
    r = st.onKey(HotkeyState::KeyRControl, true, false);
    QVERIFY(r.action.isEmpty());
    r = st.onKey(HotkeyState::KeyRControl, false, false);
    QVERIFY(r.action.isEmpty());
    QVERIFY(st.ctrlDown());
    r = st.onKey(HotkeyState::KeyLControl, false, false);
    QCOMPARE(r.action, QStringLiteral("magnifierCtrlUp"));
    QVERIFY(!st.ctrlDown());

    // Any other key while Ctrl is held cancels the peek; its release is silent.
    r = st.onKey(HotkeyState::KeyLControl, true, false);
    QCOMPARE(r.action, QStringLiteral("magnifierCtrlDown"));
    r = st.onKey(0x43, true, false); // C
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.cancelMagnifier);
    r = st.onKey(0x43, false, false);
    QVERIFY(r.action.isEmpty());
    r = st.onKey(HotkeyState::KeyLControl, false, false);
    QVERIFY(r.action.isEmpty());

    // Shift held first suppresses the peek; injected Ctrl is ignored.
    r = st.onKey(HotkeyState::KeyLShift, true, false);
    r = st.onKey(HotkeyState::KeyLControl, true, false);
    QVERIFY(r.action.isEmpty());
    st.onKey(HotkeyState::KeyLControl, false, false);
    st.onKey(HotkeyState::KeyLShift, false, false);
    HotkeyState injected;
    QVERIFY(injected.onKey(HotkeyState::KeyLControl, true, true).action.isEmpty());

    // Reset while armed reports the release so the overlay cannot get stuck.
    HotkeyState resetting;
    QCOMPARE(resetting.onKey(HotkeyState::KeyLControl, true, false).action,
             QStringLiteral("magnifierCtrlDown"));
    QCOMPARE(resetting.reset().action, QStringLiteral("magnifierCtrlUp"));
    QVERIFY(resetting.onKey(HotkeyState::KeyLControl, false, false).action.isEmpty());
}

void TestCore::magnifierSettingsAndGeometry()
{
    QTemporaryDir cfg;
    QVERIFY(cfg.isValid());
    qputenv("TENDER_CONFIG_DIR", cfg.path().toUtf8());
    {
        Settings s;
        QCOMPARE(s.magnifierEnabled(), false);
        QCOMPARE(s.magnifierZoom(), 2.5);
        QCOMPARE(s.magnifierSize(), 220);
        QCOMPARE(s.magnifierOffset(), 16);
        QSignalSpy spy(&s, &Settings::magnifierChanged);
        s.setMagnifierZoom(9.0);
        s.setMagnifierSize(20);
        s.setMagnifierOffset(500);
        QCOMPARE(spy.count(), 3);
        QCOMPARE(s.magnifierZoom(), 6.0);
        QCOMPARE(s.magnifierSize(), 120);
        QCOMPARE(s.magnifierOffset(), 80);
        s.setMagnifierZoom(6.0); // unchanged -> no signal
        QCOMPARE(spy.count(), 3);
        const QJsonObject probe = MagnifierService::probeObject();
        QCOMPARE(probe.value(QStringLiteral("enabled")).toBool(), false);
        QCOMPARE(probe.value(QStringLiteral("zoom")).toDouble(), 6.0);
        QCOMPARE(probe.value(QStringLiteral("size")).toInt(), 120);
        QCOMPARE(probe.value(QStringLiteral("offset")).toInt(), 80);
        QCOMPARE(probe.value(QStringLiteral("trigger")).toString(), QStringLiteral("ctrlHold"));
    }
    {
        Settings s2;
        QCOMPARE(s2.magnifierEnabled(), false);
        QCOMPARE(s2.magnifierZoom(), 6.0);
        QCOMPARE(s2.magnifierSize(), 120);
    }
    qunsetenv("TENDER_CONFIG_DIR");

    const QRect screen(0, 0, 1920, 1080);
    QCOMPARE(MagnifierService::overlayPosition(QPointF(960, 540), screen, 220, 16),
             QPoint(976, 556));
    // Near right/bottom edge the lens flips to the opposite side.
    QCOMPARE(MagnifierService::overlayPosition(QPointF(1900, 540), screen, 220, 16),
             QPoint(1664, 556));
    QCOMPARE(MagnifierService::overlayPosition(QPointF(1900, 1070), screen, 220, 16),
             QPoint(1664, 834));
    QCOMPARE(MagnifierService::overlayPosition(QPointF(5, 5), screen, 220, 16),
             QPoint(21, 21));
    // Negative-origin secondary monitor.
    const QRect leftScreen(-1920, 0, 1920, 1080);
    QCOMPARE(MagnifierService::overlayPosition(QPointF(-1900, 540), leftScreen, 220, 16),
             QPoint(-1884, 556));

    QCOMPARE(MagnifierService::grabPhysicalSize(220, 2.5, 1.0), 88);
    QCOMPARE(MagnifierService::grabPhysicalSize(220, 2.5, 1.5), 132);
    QCOMPARE(MagnifierService::grabPhysicalRect(QPoint(400, 300), QRect(0, 0, 1920, 1080), 88),
             QRect(356, 256, 88, 88));
    QCOMPARE(MagnifierService::grabPhysicalRect(QPoint(5, 5), screen, 88),
             QRect(0, 0, 88, 88));
    QCOMPARE(MagnifierService::grabPhysicalRect(QPoint(1915, 1075), screen, 88),
             QRect(1832, 992, 88, 88));
}

void TestCore::batteryAlertSettingsAndState()
{
    // Pure state machine: one alert per discharge, hysteresis recovery, AC and
    // charging resets, no battery, threshold changes.
    {
        BatteryAlertState state;
        QCOMPARE(state.update(false, false, false, 5, 20), false);   // no battery
        QCOMPARE(state.update(true, true, false, 5, 20), false);     // on AC
        QCOMPARE(state.update(true, false, true, 5, 20), false);     // charging
        QCOMPARE(state.update(true, false, false, 21, 20), false);   // above threshold
        QCOMPARE(state.update(true, false, false, 20, 20), true);    // fires once
        QVERIFY(state.notified());
        QCOMPARE(state.update(true, false, false, 19, 20), false);   // no duplicate
        QCOMPARE(state.update(true, false, false, 23, 20), false);   // hysteresis band keeps notified
        QVERIFY(state.notified());
        QCOMPARE(state.update(true, false, false, 24, 20), false);   // threshold + 4 re-arms
        QVERIFY(!state.notified());
        QCOMPARE(state.update(true, false, false, 20, 20), true);
        QCOMPARE(state.update(true, true, false, 20, 20), false);    // AC resets
        QVERIFY(!state.notified());
        QCOMPARE(state.update(true, false, false, 19, 20), true);
        QCOMPARE(state.update(true, false, true, 19, 20), false);    // charging resets
        QCOMPARE(state.update(true, false, false, 19, 20), true);
        BatteryAlertState raised;
        QCOMPARE(raised.update(true, false, false, 25, 20), false);
        QCOMPARE(raised.update(true, false, false, 25, 30), true);   // threshold raised above level
        // Repeated updates after firing stay quiet.
        QCOMPARE(raised.update(true, false, false, 25, 30), false);
        QCOMPARE(raised.update(true, false, false, 24, 30), false);
    }

    // Threshold clamp keeps the alert above the Windows critical level.
    QCOMPARE(BatteryAlertState::minimumForCritical(-1), 5);
    QCOMPARE(BatteryAlertState::minimumForCritical(3), 5);
    QCOMPARE(BatteryAlertState::minimumForCritical(10), 12);
    QCOMPARE(BatteryAlertState::clampThreshold(1, 3), 5);
    QCOMPARE(BatteryAlertState::clampThreshold(19, 3), 19);
    QCOMPARE(BatteryAlertState::clampThreshold(100, 3), 50);
    QCOMPARE(BatteryAlertState::clampThreshold(8, 10), 12);
    QCOMPARE(BatteryAlertState::clampThreshold(50, 49), 50);

    // Settings persistence / clamping and backup JSON round trip in an isolated dir.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    {
        Settings s;
        QCOMPARE(s.batteryTakeover(), true);
        QCOMPARE(s.batteryLowThreshold(), 20);
        QSignalSpy takeoverSpy(&s, &Settings::batteryTakeoverChanged);
        QSignalSpy thresholdSpy(&s, &Settings::batteryLowThresholdChanged);
        s.setBatteryTakeover(false);
        QCOMPARE(takeoverSpy.count(), 1);
        s.setBatteryTakeover(true);
        s.setBatteryTakeover(true); // unchanged -> no signal
        QCOMPARE(takeoverSpy.count(), 2);
        s.setBatteryLowThreshold(3);
        QCOMPARE(s.batteryLowThreshold(), 5);
        s.setBatteryLowThreshold(99);
        QCOMPARE(s.batteryLowThreshold(), 50);
        s.setBatteryLowThreshold(12);
        QCOMPARE(s.batteryLowThreshold(), 12);
        QCOMPARE(thresholdSpy.count(), 3);
    }
    {
        Settings s2;
        QCOMPARE(s2.batteryTakeover(), true);
        QCOMPARE(s2.batteryLowThreshold(), 12);
    }
    QCOMPARE(QFile::exists(BatteryAlertService::backupFilePath()), false);
    QJsonObject backup;
    backup.insert(QStringLiteral("scheme"), QStringLiteral("{381b4222-f694-41f0-9685-ff5bb260df2e}"));
    backup.insert(QStringLiteral("original"), 1);
    QVERIFY(BatteryAlertService::writeBackup(backup));
    QCOMPARE(BatteryAlertService::readBackup().value(QStringLiteral("original")).toInt(), 1);
    QVERIFY(QFile::remove(BatteryAlertService::backupFilePath()));
    QVERIFY(BatteryAlertService::readBackup().isEmpty());
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::modelDownloaderDirectArchiveAndCatalog()
{
    const QList<ModelDownloadItem> face = ModelCatalog::faceItems();
    QCOMPARE(face.size(), 2);
    QCOMPARE(face.first().files.first().size, qint64(232589));
    QCOMPARE(face.at(1).files.first().size, qint64(38696353));
    const QList<ModelDownloadItem> voice = ModelCatalog::voiceItems();
    QCOMPARE(voice.size(), 3);
    QCOMPARE(voice.at(0).files.at(0).size, qint64(237115547));
    QCOMPARE(voice.at(1).files.at(0).size, qint64(75519198));
    QCOMPARE(voice.at(2).files.at(0).size, qint64(643854));
    QVERIFY(ModelCatalog::mirrorUrls(face.first().urls).size() > 1);
    QVERIFY(ModelCatalog::formatBytes(313594493).contains(QStringLiteral("MB")));

    QTemporaryDir presenceDir;
    QVERIFY(presenceDir.isValid());
    ModelDownloadItem smallItem;
    smallItem.label = QStringLiteral("小文件");
    smallItem.tempName = QStringLiteral("small.bin");
    smallItem.files = {ModelFileExpectation{
        QStringLiteral("small/out.bin"), QString(), 5, QString()}};
    QVERIFY(!ModelCatalog::filesPresent(presenceDir.path(), {smallItem}));
    QDir().mkpath(QDir(presenceDir.path()).filePath(QStringLiteral("small")));
    QFile smallFile(QDir(presenceDir.path()).filePath(QStringLiteral("small/out.bin")));
    QVERIFY(smallFile.open(QIODevice::WriteOnly));
    smallFile.write("12345");
    smallFile.close();
    QVERIFY(ModelCatalog::filesPresent(presenceDir.path(), {smallItem}));
    smallFile.open(QIODevice::WriteOnly | QIODevice::Truncate);
    smallFile.write("123");
    smallFile.close();
    QVERIFY(!ModelCatalog::filesPresent(presenceDir.path(), {smallItem}));

    // Local HTTP server serving a direct file and a real tar.bz2 archive.
    QByteArray directBody;
    for (int i = 0; i < 8192; ++i)
        directBody.append(char((i * 37 + 11) & 0xFF));
    const QString directSha = QString::fromLatin1(
        QCryptographicHash::hash(directBody, QCryptographicHash::Sha256).toHex());

    QTemporaryDir archiveSrc;
    QVERIFY(archiveSrc.isValid());
    QDir().mkpath(QDir(archiveSrc.path()).filePath(QStringLiteral("sensevoice")));
    const QByteArray modelBytes = QByteArrayLiteral("voice-model-content-0123456789");
    const QByteArray tokensBytes = QByteArrayLiteral("tok1\ntok2\n");
    {
        QFile f(QDir(archiveSrc.path()).filePath(QStringLiteral("sensevoice/model.bin")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(modelBytes);
    }
    {
        QFile f(QDir(archiveSrc.path()).filePath(QStringLiteral("sensevoice/tokens.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(tokensBytes);
    }
    const QString archivePath = QDir(archiveSrc.path()).filePath(QStringLiteral("voice.tar.bz2"));
    QProcess tar;
    tar.start(QStringLiteral("tar.exe"),
              QStringList{QStringLiteral("-cjf"), archivePath, QStringLiteral("-C"),
                          archiveSrc.path(), QStringLiteral("sensevoice")});
    QVERIFY2(tar.waitForFinished(15000) && tar.exitCode() == 0, "tar.exe failed");
    QFile archiveFile(archivePath);
    QVERIFY(archiveFile.open(QIODevice::ReadOnly));
    const QByteArray archiveBody = archiveFile.readAll();
    QVERIFY(!archiveBody.isEmpty());

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        while (QTcpSocket *sock = server.nextPendingConnection()) {
            auto respond = [sock, directBody, archiveBody]() {
                QByteArray request = sock->property("reqBuf").toByteArray();
                request += sock->readAll();
                sock->setProperty("reqBuf", request);
                if (!request.contains("\r\n\r\n"))
                    return;
                const QByteArray path = request.split(' ').value(1);
                const QByteArray body = path == "/direct.bin" ? directBody : archiveBody;
                QByteArray response = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: "
                    + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                sock->write(response);
                sock->flush();
                sock->disconnectFromHost();
            };
            QObject::connect(sock, &QTcpSocket::readyRead, sock, respond);
            if (sock->bytesAvailable() > 0)
                respond();
        }
    });
    const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());

    auto waitDownload = [](ModelDownloader *downloader, bool *ok) {
        bool finished = false;
        QEventLoop loop;
        QObject::connect(downloader, &ModelDownloader::finished, &loop,
                         [&](bool result) {
                             finished = true;
                             if (ok)
                                 *ok = result;
                             loop.quit();
                         });
        QTimer::singleShot(15000, &loop, &QEventLoop::quit);
        downloader->start();
        loop.exec();
        return finished;
    };

    QTemporaryDir directTarget;
    QVERIFY(directTarget.isValid());
    ModelDownloadItem directItem;
    directItem.label = QStringLiteral("测试模型");
    directItem.tempName = QStringLiteral("direct.bin");
    directItem.urls = QStringList{baseUrl + QStringLiteral("/direct.bin")};
    directItem.files = {ModelFileExpectation{
        QStringLiteral("nested/direct.bin"), QString(), qint64(directBody.size()), directSha}};
    ModelDownloader directDownloader(directTarget.path(), {directItem});
    bool directOk = false;
    QVERIFY(waitDownload(&directDownloader, &directOk));
    QVERIFY(directOk);
    QCOMPARE(directDownloader.state(), QStringLiteral("done"));
    QCOMPARE(directDownloader.progress(), 100);
    QVERIFY(ModelCatalog::filesPresent(directTarget.path(), {directItem}));
    {
        QFile f(QDir(directTarget.path()).filePath(QStringLiteral("nested/direct.bin")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), directBody);
    }

    QTemporaryDir archiveTarget;
    QVERIFY(archiveTarget.isValid());
    ModelDownloadItem archiveItem;
    archiveItem.label = QStringLiteral("归档模型");
    archiveItem.tempName = QStringLiteral("voice.tar.bz2");
    archiveItem.urls = QStringList{baseUrl + QStringLiteral("/voice.tar.bz2")};
    archiveItem.archive = true;
    archiveItem.files = {
        ModelFileExpectation{
            QStringLiteral("sensevoice/model.bin"), QStringLiteral("model.bin"),
            qint64(modelBytes.size()),
            QString::fromLatin1(QCryptographicHash::hash(modelBytes, QCryptographicHash::Sha256).toHex())},
        ModelFileExpectation{
            QStringLiteral("sensevoice/tokens.txt"), QStringLiteral("tokens.txt"),
            qint64(tokensBytes.size()),
            QString::fromLatin1(QCryptographicHash::hash(tokensBytes, QCryptographicHash::Sha256).toHex())},
    };
    ModelDownloader archiveDownloader(archiveTarget.path(), {archiveItem});
    bool archiveOk = false;
    QVERIFY(waitDownload(&archiveDownloader, &archiveOk));
    QVERIFY(archiveOk);
    QVERIFY(ModelCatalog::filesPresent(archiveTarget.path(), {archiveItem}));
    {
        QFile f(QDir(archiveTarget.path()).filePath(QStringLiteral("sensevoice/model.bin")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), modelBytes);
    }
    {
        QFile f(QDir(archiveTarget.path()).filePath(QStringLiteral("sensevoice/tokens.txt")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), tokensBytes);
    }
}


void TestCore::lockFingerprintSettingsAndIdleDefaults()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    {
        LockService lock;
        QVERIFY(lock.fingerprintEnabled());
        QVERIFY(lock.idleLockEnabled());
        QCOMPARE(lock.idleLockTimeoutSec(), 300);
        QVERIFY(lock.completeSetup(QStringLiteral("123456"), QStringLiteral("123456"),
                                   LockService::matrixQuestion(), QStringLiteral("9/4")));
        QVERIFY(lock.addRule(QStringLiteral("exe"),
                             QStringLiteral("C:\\Windows\\System32\\notepad.exe"),
                             QStringLiteral("记事本")));
        lock.setIdleLockTimeoutSec(5);
        QCOMPARE(lock.idleLockTimeoutSec(), 60);
        lock.setIdleLockTimeoutSec(999999);
        QCOMPARE(lock.idleLockTimeoutSec(), 86400);
        lock.setIdleLockTimeoutSec(300);
        QCOMPARE(lock.idleLockTimeoutSec(), 300);
        lock.setIdleLockEnabled(false);
        QVERIFY(!lock.idleLockEnabled());
        lock.setIdleLockEnabled(true);
        QVERIFY(lock.idleLockEnabled());
        lock.setFingerprintEnabled(false);
        QVERIFY(!lock.fingerprintEnabled());
        lock.setFingerprintEnabled(true);
        QVERIFY(lock.fingerprintEnabled());
        QCOMPARE(lock.ruleCount(), 2);
    }
    {
        LockService reloaded;
        QVERIFY(reloaded.configured());
        QVERIFY(reloaded.fingerprintEnabled());
        QVERIFY(reloaded.idleLockEnabled());
        QCOMPARE(reloaded.idleLockTimeoutSec(), 300);
        QCOMPARE(reloaded.ruleCount(), 2);
        QVERIFY(reloaded.verifyPin(QStringLiteral("123456")));
    }
    // Old lock.json lacking fingerprint / idleLock keys loads the defaults and
    // keeps PIN, rules and security question intact.
    {
        const QString path = QDir(dir.path()).filePath(QStringLiteral("lock.json"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        root.remove(QStringLiteral("fingerprint"));
        root.remove(QStringLiteral("idleLock"));
        QVERIFY(writeTestFile(path, QJsonDocument(root).toJson()));
        LockService legacy;
        QVERIFY(legacy.configured());
        QVERIFY(legacy.fingerprintEnabled());
        QVERIFY(legacy.idleLockEnabled());
        QCOMPARE(legacy.idleLockTimeoutSec(), 300);
        QCOMPARE(legacy.ruleCount(), 2);
        QVERIFY(legacy.verifyPin(QStringLiteral("123456")));
        legacy.setIdleLockTimeoutSec(120);
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QJsonObject out = QJsonDocument::fromJson(saved.readAll()).object();
        QVERIFY(out.contains(QStringLiteral("fingerprint")));
        QVERIFY(out.contains(QStringLiteral("idleLock")));
        QCOMPARE(out.value(QStringLiteral("idleLock")).toObject().value(QStringLiteral("timeoutSec")).toInt(), 120);
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::lockIdleGuardAndResetSemantics()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    LockService lock;
    // Keep tests off the real fingerprint sensor.
    lock.setFingerprintEnabled(false);
    QVERIFY(!lock.showIdleLock());
    QVERIFY(!lock.idleLockVisible());
    QVERIFY(lock.completeSetup(QStringLiteral("123456"), QStringLiteral("123456"),
                               LockService::matrixQuestion(), QStringLiteral("9/4")));
    lock.regenerateRecovery();
    const QString recoveryCode = lock.lastRecoveryCode();
    QVERIFY(lock.addRule(QStringLiteral("exe"),
                         QStringLiteral("C:\\Windows\\System32\\notepad.exe"),
                         QStringLiteral("记事本")));
    QString notepadId;
    for (const QVariant &v : lock.rules()) {
        if (v.toMap().value(QStringLiteral("match")).toString().contains(
                QStringLiteral("notepad.exe"), Qt::CaseInsensitive))
            notepadId = v.toMap().value(QStringLiteral("id")).toString();
    }
    QVERIFY(!notepadId.isEmpty());
    QVERIFY(lock.setRulePin(notepadId, QStringLiteral("abc123")));

    // verifyPin("") consumes the one-shot owner grant for face OR fingerprint only.
    QVERIFY(!lock.verifyPin(QString()));
    lock.debugGrantOwnerFace();
    QVERIFY(lock.verifyPin(QString()));
    QVERIFY(!lock.verifyPin(QString()));
    lock.debugGrantOwnerFingerprint();
    QVERIFY(lock.verifyPin(QString()));
    QVERIFY(!lock.verifyPin(QString()));

    // A biometric owner grant clears the shared global PIN cooldown.
    for (int i = 0; i < 5; ++i)
        QVERIFY(!lock.verifyPin(QStringLiteral("000000")));
    QVERIFY(!lock.verifyPin(QStringLiteral("123456"))); // cooldown active
    lock.debugGrantOwnerFingerprint();
    QVERIFY(lock.verifyPin(QString()));
    QVERIFY(lock.verifyPin(QStringLiteral("123456")));

    // Idle lock PIN: wrong stays locked, right hides the surface.
    QVERIFY(lock.showIdleLock());
    QVERIFY(lock.idleLockVisible());
    // The idle lock opens on the quiet cover page; clicking, swiping up or
    // pressing a key is required before the unlock panel appears.
    QVERIFY(!lock.lockScreenRevealed());
    // Unlike the app-lock overlay, showing the idle lock must not auto-start
    // biometric recognition (camera/sensor stay off until the icon is clicked).
    QCOMPARE(lock.faceState(), QStringLiteral("idle"));
    QVERIFY(!lock.faceVerifyActive());
    QCOMPARE(lock.fingerprintState(), QStringLiteral("idle"));
    QVERIFY(!lock.fingerprintVerifyActive());
    // Space on the idle lock screen is the keyboard shortcut for starting
    // recognition (same path as clicking the biometric indicator); auto-repeat
    // must not restart it, and PIN keys still go to the PIN buffer.
    const int verifyStarts = lock.lockScreenVerifyStartCount();
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Space, QStringLiteral(" ")));
    QCOMPARE(lock.lockScreenVerifyStartCount(), verifyStarts + 1);
    // Space reveals the cover and starts recognition in the same key press.
    QVERIFY(lock.lockScreenRevealed());
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Space, QStringLiteral(" "), true));
    QCOMPARE(lock.lockScreenVerifyStartCount(), verifyStarts + 1);
    QCOMPARE(lock.pinFilled(), 0);
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_1, QStringLiteral("1")));
    QCOMPARE(lock.pinFilled(), 1);
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Backspace));
    QCOMPARE(lock.pinFilled(), 0);
    lock.beginLockScreenVerify();
    QCOMPARE(lock.lockScreenVerifyStartCount(), verifyStarts + 2);
    QCOMPARE(lock.faceState(), QStringLiteral("idle"));
    QCOMPARE(lock.fingerprintState(), QStringLiteral("idle"));
    QVERIFY(!lock.simulatePinInput(QStringLiteral("000000")));
    QVERIFY(lock.idleLockVisible());
    QVERIFY(lock.simulatePinInput(QStringLiteral("123456")));
    QVERIFY(!lock.idleLockVisible());
    QVERIFY(!lock.lockScreenRevealed());
    QVERIFY(!lock.simulateLockScreenKey(Qt::Key_Space, QStringLiteral(" ")));

    // Any key on the cover reveals the unlock panel (arrow keys, Enter, ...)
    // and starts recognition right away, like the app-lock overlay; Enter on
    // the cover must not report an incomplete PIN error.
    QVERIFY(lock.showIdleLock());
    QVERIFY(!lock.lockScreenRevealed());
    int starts = lock.lockScreenVerifyStartCount();
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Left));
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts + 1);
    QCOMPARE(lock.pinFilled(), 0);
    QVERIFY(lock.overlayError().isEmpty());
    // Esc on the revealed panel goes back to the quiet cover page.
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Escape));
    QVERIFY(!lock.lockScreenRevealed());
    // Esc on the cover itself stays on the cover and does not start anything.
    starts = lock.lockScreenVerifyStartCount();
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Escape));
    QVERIFY(!lock.lockScreenRevealed());
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts);
    // Directional keys mirror the swipe gestures: Up = swipe up (reveals on
    // the cover), Down = swipe down (collapses the panel). The opposite
    // direction in each state is a no-op and never stands in for the other.
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Down));
    QVERIFY(!lock.lockScreenRevealed());
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts);
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Up));
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts + 1);
    starts = lock.lockScreenVerifyStartCount();
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Up));
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts);
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Down));
    QVERIFY(!lock.lockScreenRevealed());
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts);
    lock.hideIdleLock();
    QVERIFY(lock.showIdleLock());
    QVERIFY(!lock.lockScreenRevealed());
    starts = lock.lockScreenVerifyStartCount();
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Return));
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts + 1);
    QCOMPARE(lock.pinFilled(), 0);
    QVERIFY(lock.overlayError().isEmpty());
    lock.hideIdleLock();
    QVERIFY(!lock.lockScreenRevealed());

    // Click / swipe / wheel reveal path (QML calls revealLockScreen()):
    // revealing starts recognition immediately; collapseLockScreen() (the
    // 返回 button) stops recognition, clears the PIN buffer and returns to
    // the quiet cover page.
    QVERIFY(lock.showIdleLock());
    starts = lock.lockScreenVerifyStartCount();
    lock.revealLockScreen();
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts + 1);
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_1, QStringLiteral("1")));
    QCOMPARE(lock.pinFilled(), 1);
    lock.collapseLockScreen();
    QVERIFY(!lock.lockScreenRevealed());
    QCOMPARE(lock.pinFilled(), 0);
    QVERIFY(lock.overlayError().isEmpty());
    // Typing a PIN straight on the cover reveals the panel without starting
    // recognition (the PIN entry path cancels biometrics anyway).
    lock.hideIdleLock();
    QVERIFY(lock.showIdleLock());
    QVERIFY(!lock.lockScreenRevealed());
    starts = lock.lockScreenVerifyStartCount();
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_1, QStringLiteral("1")));
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.pinFilled(), 1);
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts);
    lock.hideIdleLock();
    QVERIFY(!lock.lockScreenRevealed());
    QCOMPARE(lock.pinFilled(), 0);

    // Reset through the security question on the idle lock resets the main PIN only.
    QVERIFY(lock.showIdleLock());
    QVERIFY(!lock.lockScreenRevealed());
    lock.forgotPin();
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.overlayStage(), QStringLiteral("question"));
    QVERIFY(!lock.simulateLockScreenKey(Qt::Key_Space, QStringLiteral(" ")));
    lock.submitAnswer(QStringLiteral("9/4"));
    QCOMPARE(lock.overlayStage(), QStringLiteral("newpin"));
    lock.submitNewPin(QStringLiteral("654321"), QStringLiteral("654321"));
    QVERIFY(!lock.idleLockVisible());
    QVERIFY(!lock.verifyPin(QStringLiteral("123456")));
    QVERIFY(lock.verifyPin(QStringLiteral("654321")));
    bool stillOwnPin = false;
    for (const QVariant &v : lock.rules()) {
        if (v.toMap().value(QStringLiteral("id")).toString() == notepadId)
            stillOwnPin = v.toMap().value(QStringLiteral("hasOwnPin")).toBool();
    }
    QVERIFY(stillOwnPin);

    // Reset through the recovery code.
    QVERIFY(lock.showIdleLock());
    QVERIFY(!lock.lockScreenRevealed());
    lock.forgotPin();
    QVERIFY(lock.lockScreenRevealed());
    lock.recoveryRequest();
    QCOMPARE(lock.overlayStage(), QStringLiteral("recovery"));
    lock.submitRecovery(recoveryCode);
    QCOMPARE(lock.overlayStage(), QStringLiteral("newpin"));
    lock.submitNewPin(QStringLiteral("111222"), QStringLiteral("111222"));
    QVERIFY(!lock.idleLockVisible());
    QVERIFY(!lock.verifyPin(QStringLiteral("654321")));
    QVERIFY(lock.verifyPin(QStringLiteral("111222")));

    // Back from a reset stage returns to the cover and drops the reset state.
    QVERIFY(lock.showIdleLock());
    lock.forgotPin();
    QCOMPARE(lock.overlayStage(), QStringLiteral("question"));
    QVERIFY(lock.lockScreenRevealed());
    lock.collapseLockScreen();
    QVERIFY(!lock.lockScreenRevealed());
    QCOMPARE(lock.overlayStage(), QStringLiteral("pin"));
    QVERIFY(lock.idleLockVisible());
    lock.hideIdleLock();
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::idleLockDecisionPolicy()
{
    {
        IdleLockInputs in;
        in.idleMs = 179000;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
        in.idleMs = 180000;
        QCOMPARE(decideIdleAction(in), IdleLockAction::EnterStandby);
        in.idleMs = 599999;
        QCOMPARE(decideIdleAction(in), IdleLockAction::EnterStandby);
        in.idleMs = 600000;
        QCOMPARE(decideIdleAction(in), IdleLockAction::EnterIdleLock);
        in.standbyActive = true;
        QCOMPARE(decideIdleAction(in), IdleLockAction::EnterIdleLock);
        in.idleMs = 300000;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
    }
    {
        IdleLockInputs in;
        in.idleMs = 700000;
        in.idleLockEnabled = false;
        QCOMPARE(decideIdleAction(in), IdleLockAction::EnterStandby);
        in.idleLockEnabled = true;
        in.configured = false;
        QCOMPARE(decideIdleAction(in), IdleLockAction::EnterStandby);
        in.standbyEnabled = false;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
        in.configured = true;
        in.standbyEnabled = true;
        in.standbyTimeoutMs = 180000;
        in.idleLockTimeoutMs = 90000;
        in.idleMs = 95000;
        QCOMPARE(decideIdleAction(in), IdleLockAction::EnterIdleLock);
        in.skip = true;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
        in.skip = false;
        in.idleLockActive = true;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
    }
    {
        // Idle lock screen -> standby cover: needs both the curtain timeout
        // since the lock was shown/revealed and real user idleness.
        IdleLockInputs in;
        in.idleLockActive = true;
        in.idleMs = 700000;
        in.lockScreenMs = 0;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
        in.lockScreenMs = 179000;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
        in.lockScreenMs = 180000;
        in.idleMs = 5000; // user just interacted with the lock screen
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
        in.idleMs = 180000;
        QCOMPARE(decideIdleAction(in), IdleLockAction::EnterStandby);
        in.standbyActive = true;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
        in.standbyActive = false;
        in.standbyEnabled = false;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
        in.standbyEnabled = true;
        in.skip = true;
        QCOMPARE(decideIdleAction(in), IdleLockAction::None);
    }
}

void TestCore::lockIdleStandbyCoverSuppressesInput()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    LockService lock;
    lock.setFingerprintEnabled(false);
    QVERIFY(lock.completeSetup(QStringLiteral("123456"), QStringLiteral("123456"),
                               LockService::matrixQuestion(), QStringLiteral("9/4")));
    QVERIFY(lock.showIdleLock());
    QVERIFY(!lock.idleLockStandbyCovered());
    QVERIFY(!lock.lockScreenRevealed());
    lock.revealLockScreen();
    QVERIFY(lock.lockScreenRevealed());

    // Standby covering the lock screen: black curtain swallows keys, starts no
    // recognition, and drops the panel back to the quiet cover + PIN root.
    lock.forgotPin();
    QCOMPARE(lock.overlayStage(), QStringLiteral("question"));
    lock.setIdleLockStandbyCovered(true);
    QVERIFY(lock.idleLockStandbyCovered());
    QCOMPARE(lock.overlayStage(), QStringLiteral("pin"));
    QVERIFY(!lock.lockScreenRevealed());
    const int starts = lock.lockScreenVerifyStartCount();
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_1, QStringLiteral("1")));
    QCOMPARE(lock.pinFilled(), 0);
    QVERIFY(!lock.lockScreenRevealed());
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_Space, QStringLiteral(" ")));
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts);
    lock.beginLockScreenVerify();
    QCOMPARE(lock.lockScreenVerifyStartCount(), starts);
    QVERIFY(!lock.simulatePinInput(QStringLiteral("123456")));
    QVERIFY(lock.idleLockVisible());
    QCOMPARE(lock.pinFilled(), 0);

    // Reveal: the lock stays active and accepts PIN / biometric input again
    // (still on the cover page until the first key reveals the panel).
    lock.setIdleLockStandbyCovered(false);
    QVERIFY(!lock.idleLockStandbyCovered());
    QVERIFY(!lock.lockScreenRevealed());
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_1, QStringLiteral("1")));
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.pinFilled(), 1);
    QVERIFY(lock.simulatePinInput(QStringLiteral("123456")));
    QVERIFY(!lock.idleLockVisible());
    QVERIFY(!lock.idleLockStandbyCovered());

    // A fresh idle lock always starts uncovered and on the cover page.
    QVERIFY(lock.showIdleLock());
    QVERIFY(!lock.lockScreenRevealed());
    lock.revealLockScreen();
    QVERIFY(lock.lockScreenRevealed());
    lock.setIdleLockStandbyCovered(true);
    QVERIFY(lock.idleLockStandbyCovered());
    QVERIFY(!lock.lockScreenRevealed());
    lock.hideIdleLock();
    QVERIFY(!lock.idleLockStandbyCovered());
    QVERIFY(!lock.lockScreenRevealed());
    QVERIFY(lock.showIdleLock());
    QVERIFY(!lock.idleLockStandbyCovered());
    QVERIFY(!lock.lockScreenRevealed());
    // Typing on the cover reveals the unlock panel and fills the PIN buffer.
    QVERIFY(lock.simulateLockScreenKey(Qt::Key_1, QStringLiteral("1")));
    QVERIFY(lock.lockScreenRevealed());
    QCOMPARE(lock.pinFilled(), 1);
    lock.hideIdleLock();
    QVERIFY(!lock.lockScreenRevealed());
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::fingerprintAvailabilityStateMapping()
{
    FingerprintService::Availability a;
    QCOMPARE(FingerprintService::availabilityState(a, false), QStringLiteral("disabled"));
    QCOMPARE(FingerprintService::availabilityState(a, true), QStringLiteral("service_unavailable"));
    a.serviceRunning = true;
    QCOMPARE(FingerprintService::availabilityState(a, true), QStringLiteral("no_device"));
    a.devicePresent = true;
    a.unitCount = 1;
    QCOMPARE(FingerprintService::availabilityState(a, true), QStringLiteral("not_enrolled"));
    a.enrolled = true;
    QCOMPARE(FingerprintService::availabilityState(a, true), QStringLiteral("ready"));
    QCOMPARE(FingerprintService::availabilityState(a, false), QStringLiteral("disabled"));
}

void TestCore::hotkeyLockScreenShortcut()
{
    HotkeyState st;
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyP, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("lockScreen"));
    QVERIFY(r.inject.isEmpty());
    // Auto-repeat while the key is held must not fire a second time.
    r = st.onKey(HotkeyState::KeyP, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(st.onKey(HotkeyState::KeyP, false, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, false, false).swallow);
    // Releasing Win after the combo must not also tap Start.
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    // Plain Win+P (no Shift) keeps the native projection behavior untouched.
    HotkeyState plain;
    QVERIFY(plain.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = plain.onKey(HotkeyState::KeyP, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(!r.inject.isEmpty()); // forwarded as a synthesized Win+P
    QVERIFY(plain.onKey(HotkeyState::KeyP, false, false).swallow);
    QVERIFY(plain.onKey(HotkeyState::KeyLWin, false, false).swallow);

    // While locked, Win+Shift+P is swallowed with no Tender action.
    HotkeyState locked;
    locked.setLocked(true);
    QVERIFY(locked.onKey(HotkeyState::KeyLWin, true, false).swallow);
    locked.onKey(HotkeyState::KeyLShift, true, false);
    r = locked.onKey(HotkeyState::KeyP, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());
    locked.onKey(HotkeyState::KeyP, false, false);
    locked.onKey(HotkeyState::KeyLShift, false, false);
    locked.onKey(HotkeyState::KeyLWin, false, false);
}

void TestCore::hotkeyLockedSwallowsSystemKeysKeepsPin()
{
    HotkeyState st;
    st.setLocked(true);
    // Win and Win combos are swallowed with no Tender action or injection.
    auto r = st.onKey(HotkeyState::KeyLWin, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    r = st.onKey(HotkeyState::KeyR, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());
    QVERIFY(st.onKey(HotkeyState::KeyR, false, false).swallow);
    QVERIFY(st.onKey(HotkeyState::KeyLWin, false, false).swallow);
    // Alt+Tab / Alt+F4 swallowed.
    QVERIFY(st.onKey(HotkeyState::KeyLMenu, true, false).swallow);
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(st.onKey(HotkeyState::KeyTab, false, false).swallow);
    QVERIFY(st.onKey(HotkeyState::KeyLMenu, false, false).swallow);
    QVERIFY(st.onKey(HotkeyState::KeyLMenu, true, false).swallow);
    QVERIFY(st.onKey(0x73, true, false).swallow); // F4
    QVERIFY(st.onKey(0x73, false, false).swallow);
    QVERIFY(st.onKey(HotkeyState::KeyLMenu, false, false).swallow);
    // Ctrl+Esc swallowed (no Start injection); Ctrl key itself passes.
    QVERIFY(!st.onKey(HotkeyState::KeyLControl, true, false).swallow);
    r = st.onKey(HotkeyState::KeyEscape, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());
    QVERIFY(st.onKey(HotkeyState::KeyEscape, false, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLControl, false, false).swallow);
    // Ordinary typing (PIN digits/letters, Backspace, Enter, Esc) passes through.
    for (int vk : {0x31, 0x41, 0x08, 0x0D, HotkeyState::KeyEscape}) {
        r = st.onKey(vk, true, false);
        QVERIFY(!r.swallow);
        QVERIFY(r.action.isEmpty());
        QVERIFY(r.inject.isEmpty());
        r = st.onKey(vk, false, false);
        QVERIFY(!r.swallow);
    }
    // Unlocking restores normal handling (Win tap -> Tender start action).
    st.setLocked(false);
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QCOMPARE(r.action, QStringLiteral("start"));
}


void TestCore::usageServiceIdlePauseState()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    {
        Settings settings;
        UsageService usage(&settings, nullptr);
        QVERIFY(!usage.paused());
        QVERIFY(!usage.idlePaused());
        // Idle pause (standby / lock screen) must not flip the user-facing pause flag.
        usage.setIdlePaused(true);
        QVERIFY(usage.idlePaused());
        QVERIFY(!usage.paused());
        QCOMPARE(usage.statusText(), QStringLiteral("休眠暂停"));
        usage.setIdlePaused(false);
        QVERIFY(!usage.idlePaused());
        QCOMPARE(usage.statusText(), QStringLiteral("正在统计"));
        // A manual pause survives a standby enter/exit cycle.
        usage.setPaused(true);
        QVERIFY(usage.paused());
        usage.setIdlePaused(true);
        usage.setIdlePaused(false);
        QVERIFY(usage.paused());
        usage.setPaused(false);
        QVERIFY(!usage.paused());
    }
    qunsetenv("TENDER_CONFIG_DIR");
}

void TestCore::updateVersionAndReleaseParsing()
{
    auto cmp = [](const QString &a, const QString &b) {
        return UpdateService::compareVersions(a, b);
    };
    QCOMPARE(cmp(QStringLiteral("v0.2.0"), QStringLiteral("0.2.0")), 0);
    QVERIFY(cmp(QStringLiteral("v0.2.1"), QStringLiteral("0.2.0")) > 0);
    QVERIFY(cmp(QStringLiteral("v0.2.0"), QStringLiteral("0.2.1")) < 0);
    QVERIFY(cmp(QStringLiteral("v1.0.0"), QStringLiteral("v0.9.9")) > 0);
    QVERIFY(cmp(QStringLiteral("0.10.0"), QStringLiteral("0.9.0")) > 0);
    QVERIFY(cmp(QStringLiteral("v0.2.0-test.1"), QStringLiteral("0.2.0")) < 0);
    QVERIFY(cmp(QStringLiteral("v0.2.1-test.1"), QStringLiteral("0.2.0")) > 0);
    QVERIFY(cmp(QStringLiteral("v0.2.0-test.2"), QStringLiteral("v0.2.0-test.1")) > 0);
    QVERIFY(cmp(QStringLiteral("v0.2.0"), QStringLiteral("v0.2.0-test.1")) > 0);

    const QByteArray json = R"JSON([
      {"tag_name":"v0.2.0-test.1","name":"t1","draft":false,"prerelease":true,
       "html_url":"https://example/r/t1","body":"notes t1",
       "assets":[{"name":"Tender-0.2.0-test.1-win64.zip","browser_download_url":"https://example/a/t1.zip","size":100}]},
      {"tag_name":"v0.3.0","name":"draft","draft":true,
       "assets":[{"name":"Tender-v0.3.0-win64.zip","browser_download_url":"https://example/a/draft.zip","size":1}]},
      {"tag_name":"v0.2.1","name":"stable","draft":false,
       "html_url":"https://example/r/021","body":"notes 021",
       "assets":[{"name":"checksums.txt","browser_download_url":"https://example/a/sums.txt","size":10},
                 {"name":"Tender-0.2.1-win64.zip","browser_download_url":"https://example/a/021.zip","size":200,
                  "digest":"sha256:abcd0123"}]}
    ])JSON";
    UpdateService::ReleaseInfo info;
    bool available = false;
    QString error;
    QVERIFY(UpdateService::pickRelease(json, QStringLiteral("0.2.0"), &info, &available, &error));
    QVERIFY(available);
    QCOMPARE(info.tag, QStringLiteral("v0.2.1"));
    QCOMPARE(info.assetName, QStringLiteral("Tender-0.2.1-win64.zip"));
    QCOMPARE(info.assetUrl, QStringLiteral("https://example/a/021.zip"));
    QCOMPARE(info.assetDigest, QStringLiteral("sha256:abcd0123"));
    QCOMPARE(info.assetSize, qint64(200));
    QCOMPARE(info.notes, QStringLiteral("notes 021"));

    // Current newer than every release: not available, still picks the newest.
    QVERIFY(UpdateService::pickRelease(json, QStringLiteral("1.0.0"), &info, &available, &error));
    QVERIFY(!available);
    QCOMPARE(info.tag, QStringLiteral("v0.2.1"));

    // Prerelease is not offered to a release of the same base version.
    const QByteArray preOnly = R"JSON([{"tag_name":"v0.2.0-test.2","name":"t2","draft":false,"assets":[{"name":"Tender-0.2.0-test.2-win64.zip","browser_download_url":"https://example/a/t2.zip","size":5}]}])JSON";
    QVERIFY(UpdateService::pickRelease(preOnly, QStringLiteral("0.2.0"), &info, &available,
                                       &error));
    QVERIFY(!available);

    QVERIFY(!UpdateService::pickRelease("not json", QStringLiteral("0.2.0"), &info, &available,
                                        &error));
    QVERIFY(!error.isEmpty());
}

void TestCore::updateApplyCopiesTreeAndVerifies()
{
    EnvGuard configEnv("TENDER_CONFIG_DIR");
    QTemporaryDir configDir;
    QVERIFY(configDir.isValid());
    configEnv.set(configDir.path().toUtf8());
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkpath(QStringLiteral("src/sub")));
    QVERIFY(r.mkpath(QStringLiteral("dst")));
    auto write = [](const QString &path, const QByteArray &data) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(data);
        return true;
    };
    auto read = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    const QString src = QDir::toNativeSeparators(r.filePath(QStringLiteral("src")));
    const QString dst = QDir::toNativeSeparators(r.filePath(QStringLiteral("dst")));
    QVERIFY(write(QDir(src).filePath(QStringLiteral("Tender.exe")), "fake-exe-v2"));
    QVERIFY(write(QDir(src).filePath(QStringLiteral("Qt6Core.dll")), "fake-dll-v2"));
    QVERIFY(write(QDir(src).filePath(QStringLiteral("sub/data.txt")), "nested"));
    QVERIFY(write(QDir(dst).filePath(QStringLiteral("Tender.exe")), "fake-exe-v1"));
    QVERIFY(write(QDir(dst).filePath(QStringLiteral("keep.txt")), "keep"));
    QString error;
    QCOMPARE(UpdateService::applyUpdate(src, dst, 0, true, &error), 0);
    QVERIFY(error.isEmpty());
    QCOMPARE(read(QDir(dst).filePath(QStringLiteral("Tender.exe"))), QByteArray("fake-exe-v2"));
    QCOMPARE(read(QDir(dst).filePath(QStringLiteral("Qt6Core.dll"))), QByteArray("fake-dll-v2"));
    QCOMPARE(read(QDir(dst).filePath(QStringLiteral("sub/data.txt"))), QByteArray("nested"));
    QCOMPARE(read(QDir(dst).filePath(QStringLiteral("keep.txt"))), QByteArray("keep"));

    QVERIFY(r.mkdir(QStringLiteral("empty")));
    error.clear();
    QVERIFY(UpdateService::applyUpdate(QDir::toNativeSeparators(r.filePath(QStringLiteral("empty"))),
                                       dst, 0, true, &error) != 0);
    QVERIFY(!error.isEmpty());
    // Source == target is rejected without touching files.
    QVERIFY(UpdateService::applyUpdate(src, src, 0, true, &error) != 0);
    QVERIFY(!error.isEmpty());
}

void TestCore::updateApplyRollsBackOnFailure()
{
    EnvGuard configEnv("TENDER_CONFIG_DIR");
    QTemporaryDir configDir;
    QVERIFY(configDir.isValid());
    configEnv.set(configDir.path().toUtf8());

    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkpath(QStringLiteral("src/sub")));
    QVERIFY(r.mkpath(QStringLiteral("dst")));
    const QString src = QDir::toNativeSeparators(r.filePath(QStringLiteral("src")));
    const QString dst = QDir::toNativeSeparators(r.filePath(QStringLiteral("dst")));
    QVERIFY(writeTestFile(QDir(src).filePath(QStringLiteral("Tender.exe")), "fake-exe-v2"));
    QVERIFY(writeTestFile(QDir(src).filePath(QStringLiteral("a-first.txt")), "new-a"));
    QVERIFY(writeTestFile(QDir(src).filePath(QStringLiteral("keep.txt")), "updated-keep"));
    QVERIFY(writeTestFile(QDir(src).filePath(QStringLiteral("sub/data.txt")), "nested"));
    QVERIFY(writeTestFile(QDir(dst).filePath(QStringLiteral("Tender.exe")), "fake-exe-v1"));
    QVERIFY(writeTestFile(QDir(dst).filePath(QStringLiteral("keep.txt")), "keep"));
    // A regular file named "sub" blocks mkpath(dst/sub), so copying
    // sub/data.txt fails after earlier files were already replaced.
    QVERIFY(writeTestFile(QDir(dst).filePath(QStringLiteral("sub")), "blocker"));

    QString error;
    QCOMPARE(UpdateService::applyUpdate(src, dst, 0, true, &error), 1);
    QVERIFY(!error.isEmpty());
    auto read = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    QCOMPARE(read(QDir(dst).filePath(QStringLiteral("Tender.exe"))), QByteArray("fake-exe-v1"));
    QCOMPARE(read(QDir(dst).filePath(QStringLiteral("keep.txt"))), QByteArray("keep"));
    QCOMPARE(read(QDir(dst).filePath(QStringLiteral("sub"))), QByteArray("blocker"));
    QVERIFY(!QFileInfo::exists(QDir(dst).filePath(QStringLiteral("a-first.txt"))));
    QVERIFY(!QFileInfo::exists(QDir(dst).filePath(QStringLiteral("sub/data.txt"))));

    // Failure reason is persisted for the next Tender start to surface.
    QFile failed(QDir(configDir.path()).filePath(QStringLiteral("logs/update-failed.txt")));
    QVERIFY(failed.open(QIODevice::ReadOnly));
    const QByteArray content = failed.readAll();
    QVERIFY(content.contains("复制失败"));
    QVERIFY(content.contains("sub"));
}

void TestCore::updateApplyStopsSlowOldProcess()
{
#ifdef Q_OS_WIN
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir r(root.path());
    QVERIFY(r.mkdir(QStringLiteral("dst")));
    const QString pingSrc =
        QDir(qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows")))
            .filePath(QStringLiteral("System32/PING.EXE"));
    if (!QFileInfo::exists(pingSrc))
        QSKIP("System32/PING.EXE not available");
    const QString fakeExe = r.filePath(QStringLiteral("dst/Tender.exe"));
    QVERIFY(QFile::copy(pingSrc, fakeExe));
    QProcess child;
    child.start(fakeExe, {QStringLiteral("-n"), QStringLiteral("30"), QStringLiteral("127.0.0.1")});
    QVERIFY(child.waitForStarted(3000));
    QVERIFY(child.state() == QProcess::Running);
    const qint64 pid = qint64(child.processId());
    const QString expected = QDir::cleanPath(QDir::fromNativeSeparators(fakeExe));
    QString error;
    // Mismatched image path (pid reuse): must not wait or kill.
    QVERIFY(UpdateService::stopOldProcess(
        pid, QDir::cleanPath(r.filePath(QStringLiteral("dst/Other.exe"))), 200, &error));
    QVERIFY(child.state() == QProcess::Running);
    // Matching image path: short timeout force-terminates the old process.
    QElapsedTimer timer;
    timer.start();
    QVERIFY(UpdateService::stopOldProcess(pid, expected, 300, &error));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(child.waitForFinished(5000));
    QVERIFY(timer.elapsed() < 5000);
    QVERIFY(child.state() == QProcess::NotRunning);
#endif
}

void TestCore::updateDownloadResumesAfterMidstreamDisconnect()
{
    EnvGuard configEnv("TENDER_CONFIG_DIR");
    EnvGuard apiEnv("TENDER_UPDATE_API_URL");

    QTemporaryDir configDir;
    QVERIFY(configDir.isValid());
    configEnv.set(configDir.path().toUtf8());

    QByteArray payload;
    payload.reserve(220000);
    for (int i = 0; i < 220000; ++i)
        payload.append(char((i * 31 + 7) & 0xff));
    const int firstChunk = payload.size() / 2;
    const QString tag = QStringLiteral("v99.0.0-test.%1").arg(QCoreApplication::applicationPid());
    const QString assetName = QStringLiteral("Tender-update-resume.zip");
    const QString updateDir =
        QDir(QDir::tempPath()).filePath(QStringLiteral("TenderUpdate-%1").arg(tag));
    QDir(updateDir).removeRecursively();

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    const QByteArray releaseJson =
        QStringLiteral(R"JSON([{"tag_name":"%1","name":"resume test","draft":false,
        "html_url":"%2/release","body":"resume",
        "assets":[{"name":"%3","browser_download_url":"%2/redirect","size":%4}]}])JSON")
            .arg(tag, baseUrl, assetName)
            .arg(payload.size())
            .toUtf8();
    int assetRequests = 0;
    QByteArray seenRange;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        while (QTcpSocket *sock = server.nextPendingConnection()) {
            auto respond = [&, sock]() {
                QByteArray request = sock->property("reqBuf").toByteArray();
                request += sock->readAll();
                sock->setProperty("reqBuf", request);
                if (!request.contains("\r\n\r\n"))
                    return;
                const QList<QByteArray> lines =
                    request.left(request.indexOf("\r\n\r\n")).split('\n');
                const QByteArray path = lines.value(0).trimmed().split(' ').value(1);
                QByteArray range;
                for (int i = 1; i < lines.size(); ++i) {
                    const QByteArray line = lines.at(i).trimmed();
                    if (line.toLower().startsWith("range:"))
                        range = line.mid(6).trimmed();
                }
                if (path == "/redirect") {
                    sock->write("HTTP/1.1 302 Found\r\nLocation: /asset\r\nContent-Length: 0\r\n"
                                "Connection: close\r\n\r\n");
                    sock->flush();
                    sock->disconnectFromHost();
                    return;
                }
                if (path == "/releases") {
                    const QByteArray response =
                        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                        + QByteArray::number(releaseJson.size())
                        + "\r\nConnection: close\r\n\r\n" + releaseJson;
                    sock->write(response);
                    sock->flush();
                    sock->disconnectFromHost();
                    return;
                }
                if (path == "/asset") {
                    ++assetRequests;
                    if (range.isEmpty()) {
                        QByteArray response =
                            "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n"
                            "Content-Length: "
                            + QByteArray::number(payload.size())
                            + "\r\nConnection: close\r\n\r\n";
                        response += payload.left(firstChunk);
                        sock->write(response);
                        sock->flush();
                        sock->disconnectFromHost();
                        return;
                    }
                    seenRange = range;
                    const QByteArray prefix = "bytes=";
                    bool ok = false;
                    const qint64 start =
                        range.mid(prefix.size()).split('-').value(0).toLongLong(&ok);
                    if (!range.startsWith(prefix) || !ok || start < 0
                        || start >= payload.size()) {
                        sock->write("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\n"
                                    "Connection: close\r\n\r\n");
                        sock->flush();
                        sock->disconnectFromHost();
                        return;
                    }
                    const QByteArray remaining = payload.mid(int(start));
                    QByteArray response =
                        "HTTP/1.1 206 Partial Content\r\nContent-Type: application/octet-stream\r\n"
                        "Content-Range: bytes "
                        + QByteArray::number(start) + "-"
                        + QByteArray::number(payload.size() - 1) + "/"
                        + QByteArray::number(payload.size()) + "\r\nContent-Length: "
                        + QByteArray::number(remaining.size())
                        + "\r\nConnection: close\r\n\r\n";
                    response += remaining;
                    sock->write(response);
                    sock->flush();
                    sock->disconnectFromHost();
                    return;
                }
                sock->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                sock->flush();
                sock->disconnectFromHost();
            };
            QObject::connect(sock, &QTcpSocket::readyRead, sock, respond);
            QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            if (sock->bytesAvailable() > 0)
                respond();
        }
    });

    apiEnv.set((baseUrl + QStringLiteral("/releases")).toUtf8());
    Settings settings;
    UpdateService service(&settings);
    service.checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(!service.checking(), 5000);
    QVERIFY2(service.updateAvailable(), qPrintable(service.error()));
    QCOMPARE(service.assetSize(), qint64(payload.size()));
    service.installUpdate();
    QTRY_VERIFY_WITH_TIMEOUT(!service.downloading() && !service.installing(), 12000);
    QVERIFY2(!service.error().isEmpty(), "expected extraction failure for dummy payload");
    QCOMPARE(assetRequests, 2);
    QCOMPARE(seenRange, QByteArrayLiteral("bytes=") + QByteArray::number(firstChunk) + "-");
    const QString zipPath = QDir(updateDir).filePath(assetName);
    {
        QFile f(zipPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), payload);
    }
    {
        QFile f(QDir(Settings::configDir()).filePath(QStringLiteral("logs/update.log")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray log = f.readAll();
        QVERIFY(log.contains("downloadAttempt"));
        QVERIFY(log.contains("attemptFinished"));
        QVERIFY(log.contains("downloadComplete"));
    }
    QDir(updateDir).removeRecursively();
}

void TestCore::windowsAutoLockSettingsAndRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray prevConfig = qgetenv("TENDER_CONFIG_DIR");
    qputenv("TENDER_CONFIG_DIR", dir.path().toUtf8());
    {
        Settings s;
        QVERIFY(s.replaceWindowsAutoLock());
        QCOMPARE(s.windowsAutoLockPrevAc(), -1);
        QCOMPARE(s.windowsAutoLockPrevDc(), -1);
        QVERIFY(!s.windowsAutoLockDeclined());
        s.setReplaceWindowsAutoLock(false);
        QVERIFY(!s.replaceWindowsAutoLock());
        s.setWindowsAutoLockPrev(1, 0);
        QCOMPARE(s.windowsAutoLockPrevAc(), 1);
        QCOMPARE(s.windowsAutoLockPrevDc(), 0);
        s.setWindowsAutoLockDeclined(true);
        QVERIFY(s.windowsAutoLockDeclined());
    }
    {
        Settings s;
        QVERIFY(!s.replaceWindowsAutoLock());
        QCOMPARE(s.windowsAutoLockPrevAc(), 1);
        QCOMPARE(s.windowsAutoLockPrevDc(), 0);
        QVERIFY(s.windowsAutoLockDeclined());
    }
    int ac = -1;
    int dc = -1;
    QVERIFY(WindowsAutoLock::parsePair(QStringLiteral("0"), &ac, &dc));
    QCOMPARE(ac, 0);
    QCOMPARE(dc, 0);
    QVERIFY(WindowsAutoLock::parsePair(QStringLiteral("1"), &ac, &dc));
    QCOMPARE(ac, 1);
    QCOMPARE(dc, 1);
    QVERIFY(WindowsAutoLock::parsePair(QStringLiteral("1,0"), &ac, &dc));
    QCOMPARE(ac, 1);
    QCOMPARE(dc, 0);
    QVERIFY(!WindowsAutoLock::parsePair(QStringLiteral("2"), &ac, &dc));
    QVERIFY(!WindowsAutoLock::parsePair(QStringLiteral("0,2"), &ac, &dc));
    QVERIFY(!WindowsAutoLock::parsePair(QString(), &ac, &dc));
    const WindowsAutoLock::State st = WindowsAutoLock::read();
    QVERIFY(st.ok);
    QVERIFY(st.ac == 0 || st.ac == 1);
    QVERIFY(st.dc == 0 || st.dc == 1);
    if (prevConfig.isEmpty())
        qunsetenv("TENDER_CONFIG_DIR");
    else
        qputenv("TENDER_CONFIG_DIR", prevConfig);
}

void TestCore::markdownRendererBasics()
{
    using MarkdownRenderer::Style;
    using MarkdownRenderer::toHtml;
    using MarkdownRenderer::toPreviewText;

    Style style;
    style.codeColor = QStringLiteral("#D0BCFF");
    style.codeBackground = QStringLiteral("#1C1B1F");
    style.quoteColor = QStringLiteral("#CAC4D0");
    style.linkColor = QStringLiteral("#D0BCFF");
    style.baseFontSize = 14;

    QVERIFY(toHtml(QString(), style).isEmpty());
    QVERIFY(toHtml(QStringLiteral("  \n\n  "), style).isEmpty());

    // Raw HTML is escaped everywhere.
    QString html = toHtml(QStringLiteral("<script>alert(1)</script>"), style);
    QVERIFY(!html.contains(QStringLiteral("<script")));
    QVERIFY(html.contains(QStringLiteral("&lt;script&gt;alert(1)&lt;/script&gt;")));

    // Heading (with closing hashes stripped), emphasis, inline code never parsed.
    html = toHtml(QStringLiteral("# Title ##\n\n**bold** *it* ~~gone~~ `**raw**`"), style);
    QVERIFY(html.contains(QStringLiteral("<h1 style=\"font-size:22px")));
    QVERIFY(html.contains(QStringLiteral(">Title</h1>")));
    QVERIFY(html.contains(QStringLiteral("<b>bold</b>")));
    QVERIFY(html.contains(QStringLiteral("<i>it</i>")));
    QVERIFY(html.contains(QStringLiteral("<s>gone</s>")));
    QVERIFY(html.contains(QStringLiteral(
        "<span style=\"font-family:'Cascadia Mono';font-size:12px;color:#D0BCFF\">**raw**</span>")));

    // Single newline inside a paragraph → <br>.
    html = toHtml(QStringLiteral("line1\nline2"), style);
    QVERIFY(html.contains(QStringLiteral("line1<br>line2")));

    // Fenced code keeps newlines, escapes HTML and never parses markdown.
    html = toHtml(QStringLiteral("```cpp\nint a = 1 < 2;\n**not bold**\n```"), style);
    QVERIFY(html.contains(QStringLiteral(
        "<pre style=\"font-family:'Cascadia Mono';font-size:12px;margin:0;background-color:#1C1B1F\">")));
    QVERIFY(html.contains(QStringLiteral("int a = 1 &lt; 2;\n**not bold**</pre>")));
    QVERIFY(!html.contains(QStringLiteral("<b>")));

    // Unordered list with task checkboxes.
    html = toHtml(QStringLiteral("- one\n- two\n- [ ] todo\n- [x] done"), style);
    QVERIFY(html.contains(QStringLiteral("<ul>")));
    QVERIFY(html.contains(QStringLiteral("<li>one</li>")));
    QVERIFY(html.contains(QStringLiteral("<li>two</li>")));
    QVERIFY(html.contains(QStringLiteral("<li>☐ todo</li>")));
    QVERIFY(html.contains(QStringLiteral("<li>☑ done</li>")));
    QVERIFY(html.contains(QStringLiteral("</ul>")));

    // Ordered list honours the start number.
    html = toHtml(QStringLiteral("3. three\n4. four"), style);
    QVERIFY(html.contains(QStringLiteral("<ol start=\"3\">")));
    QVERIFY(html.contains(QStringLiteral("<li>three</li><li>four</li></ol>")));

    // Blockquote with theme colour and inline markdown.
    html = toHtml(QStringLiteral("> quoted **text**"), style);
    QVERIFY(html.contains(QStringLiteral("<blockquote style=\"color:#CAC4D0;margin-left:12px\">")));
    QVERIFY(html.contains(QStringLiteral("quoted <b>text</b></blockquote>")));

    // Pipe table with alignment.
    html = toHtml(QStringLiteral("| A | B |\n| --- | ---: |\n| 1 | 2 |"), style);
    QVERIFY(html.contains(QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\">")));
    QVERIFY(html.contains(QStringLiteral("<th>A</th><th align=\"right\">B</th>")));
    QVERIFY(html.contains(QStringLiteral("<td>1</td><td align=\"right\">2</td>")));

    // Links: safe schemes become <a>, unsafe schemes collapse to plain label;
    // link labels are escaped, autolinks work, images become links.
    html = toHtml(QStringLiteral(
        "[ok](https://example.com/a_(b)) [bad](javascript:alert(1)) [<b>](https://e.com) "
        "<mailto:a@b.c> ![alt](https://example.com/a.png)"), style);
    QVERIFY(html.contains(QStringLiteral(
        "<a href=\"https://example.com/a_(b)\" style=\"color:#D0BCFF\">ok</a>")));
    QVERIFY(!html.contains(QStringLiteral("javascript:")));
    QVERIFY(html.contains(QStringLiteral(">bad</a>")) == false);
    QVERIFY(html.contains(QStringLiteral(" bad ")));
    QVERIFY(html.contains(QStringLiteral("href=\"https://e.com\" style=\"color:#D0BCFF\">&lt;b&gt;</a>")));
    QVERIFY(html.contains(QStringLiteral(
        "<a href=\"mailto:a@b.c\" style=\"color:#D0BCFF\">mailto:a@b.c</a>")));
    QVERIFY(html.contains(QStringLiteral(
        "<a href=\"https://example.com/a.png\" style=\"color:#D0BCFF\">[图片] alt</a>")));

    // Unsafe image destination never produces a link.
    html = toHtml(QStringLiteral("![x](javascript:alert(1))"), style);
    QVERIFY(!html.contains(QStringLiteral("<a ")));
    QVERIFY(!html.contains(QStringLiteral("javascript:")));

    // Horizontal rule.
    QCOMPARE(toHtml(QStringLiteral("---"), style), QStringLiteral("<hr>"));

    // Compact preview: must be plain text with Markdown syntax removed and no
    // line breaks, so QML Text can elide it.
    QVERIFY(toPreviewText(QStringLiteral("  \n\n  ")).isEmpty());
    QString preview = toPreviewText(QStringLiteral(
        "# Title\n\n- **a** `code`\n- [x] done\n\n```\nx < y\n```\n\n> quote\n\n"
        "| A | B |\n| --- | --- |\n| 1 | 2 |\n\n---\n\n<script>alert(1)</script>"));
    QVERIFY(!preview.contains(QLatin1Char('\n')));
    QVERIFY(preview.contains(QStringLiteral("<script>alert(1)</script>")));
    QVERIFY(!preview.contains(QStringLiteral("<b>")));
    QVERIFY(!preview.contains(QStringLiteral("**")));
    QVERIFY(!preview.contains(QStringLiteral("```")));
    QVERIFY(preview.startsWith(QStringLiteral("Title ")));
    QVERIFY(preview.contains(QStringLiteral("• a code")));
    QVERIFY(preview.contains(QStringLiteral("☑ done")));
    QVERIFY(preview.contains(QStringLiteral("x < y")));
    QVERIFY(preview.contains(QStringLiteral(" quote ")));
    QVERIFY(preview.contains(QStringLiteral("A | B 1 | 2")));

    preview = toPreviewText(QStringLiteral("[bad](javascript:alert(1)) [ok](https://e.com) ![alt](https://e.com/a.png)"));
    QVERIFY(!preview.contains(QStringLiteral("javascript:")));
    QVERIFY(preview.contains(QStringLiteral("bad ok [图片] alt")));
}


// ===========================================================================
// InTend phone bridge (SPEC-INTEND §11.1)
// ===========================================================================

namespace {

struct IntendResp {
    int status = 0;
    QHash<QString, QString> headers;
    QByteArray body;
};

bool intendReadResponse(QTcpSocket &sock, IntendResp *out, int timeoutMs = 20000)
{
    QByteArray raw;
    QElapsedTimer timer;
    timer.start();
    while (raw.indexOf("\r\n\r\n") < 0 && timer.elapsed() < timeoutMs) {
        if (sock.bytesAvailable() > 0) {
            raw += sock.readAll();
            continue;
        }
        if (sock.waitForReadyRead(200))
            raw += sock.readAll();
        else if (sock.state() != QAbstractSocket::ConnectedState)
            break;
    }
    const int sep = raw.indexOf("\r\n\r\n");
    if (sep < 0)
        return false;
    const QByteArray head = raw.left(sep);
    const QList<QByteArray> lines = head.split('\n');
    if (lines.isEmpty())
        return false;
    const QList<QByteArray> statusParts = lines.at(0).trimmed().split(' ');
    if (statusParts.size() >= 2)
        out->status = statusParts.at(1).toInt();
    for (int i = 1; i < lines.size(); ++i) {
        QByteArray line = lines.at(i).trimmed();
        const int colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        out->headers.insert(QString::fromLatin1(line.left(colon)).trimmed().toLower(),
                            QString::fromLatin1(line.mid(colon + 1)).trimmed());
    }
    QByteArray data = raw.mid(sep + 4);
    qint64 contentLength = -1;
    if (out->headers.contains(QStringLiteral("content-length")))
        contentLength = out->headers.value(QStringLiteral("content-length")).toLongLong();
    while (timer.elapsed() < timeoutMs) {
        if (contentLength >= 0 && data.size() >= contentLength)
            break;
        if (sock.bytesAvailable() > 0) {
            data += sock.readAll();
            continue;
        }
        if (sock.waitForReadyRead(200)) {
            data += sock.readAll();
            continue;
        }
        if (sock.state() != QAbstractSocket::ConnectedState)
            break;
    }
    out->body = data;
    return true;
}

IntendResp intendRequest(quint16 port, const QByteArray &method, const QByteArray &target,
                         const QList<QPair<QByteArray, QByteArray>> &headers = {},
                         const QByteArray &body = {}, int timeoutMs = 20000)
{
    IntendResp out;
    QTcpSocket sock;
    sock.setProxy(QNetworkProxy::NoProxy);
    sock.connectToHost(QHostAddress::LocalHost, port);
    if (!sock.waitForConnected(3000))
        return out;
    QByteArray req = method + ' ' + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
    for (const auto &h : headers)
        req += h.first + ": " + h.second + "\r\n";
    if (method == "POST" || !body.isEmpty())
        req += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    req += "Connection: close\r\n\r\n" + body;
    sock.write(req);
    sock.flush();
    intendReadResponse(sock, &out, timeoutMs);
    return out;
}

/// Like intendRequest, but pumps the test thread's event loop while a worker
/// thread waits for the response. Needed whenever the server's reply depends
/// on queued GUI-thread work (AwayService /requests job completion).
IntendResp intendRequestPumped(quint16 port, const QByteArray &method, const QByteArray &target,
                               const QList<QPair<QByteArray, QByteArray>> &headers = {},
                               const QByteArray &body = {}, int timeoutMs = 20000)
{
    struct State {
        IntendResp resp;
        std::atomic<bool> done{false};
        std::thread thread;
    };
    auto state = std::make_shared<State>();
    state->thread = std::thread([state, port, method, target, headers, body, timeoutMs]() {
        state->resp = intendRequest(port, method, target, headers, body, timeoutMs);
        state->done.store(true);
    });
    QElapsedTimer timer;
    timer.start();
    while (!state->done.load() && timer.elapsed() < timeoutMs + 3000)
        QTest::qWait(30);
    state->thread.join();
    return state->resp;
}

QJsonObject intendJson(const IntendResp &r)
{
    return QJsonDocument::fromJson(r.body).object();
}

QList<QJsonObject> intendNdjson(const QByteArray &body)
{
    QList<QJsonObject> out;
    for (const QByteArray &line : body.split('\n')) {
        const QByteArray trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        const QJsonDocument doc = QJsonDocument::fromJson(trimmed);
        if (doc.isObject())
            out.append(doc.object());
    }
    return out;
}

QJsonObject intendSendJson(quint16 port, const QByteArray &method, const QByteArray &target,
                           const QJsonObject &body,
                           const QList<QPair<QByteArray, QByteArray>> &extraHeaders = {})
{
    QList<QPair<QByteArray, QByteArray>> headers = extraHeaders;
    headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
    return intendJson(intendRequest(port, method, target, headers,
                                    QJsonDocument(body).toJson(QJsonDocument::Compact)));
}

QByteArray intendTestBytes(int size, quint32 seed)
{
    QByteArray data(size, Qt::Uninitialized);
    quint32 state = seed;
    for (int i = 0; i < size; ++i) {
        state = state * 1664525u + 1013904223u;
        data[i] = char(state >> 24);
    }
    return data;
}

void intendWaitFor(const std::function<bool()> &condition, int timeoutMs = 8000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeoutMs)
        QTest::qWait(40);
}

quint16 intendFreePort()
{
    QTcpServer probe;
    if (!probe.listen(QHostAddress::LocalHost, 0))
        return 0;
    const quint16 port = probe.serverPort();
    probe.close();
    return port;
}

/// Sends raw request bytes; reads only the status line + headers, then closes.
int intendRawStatus(quint16 port, const QByteArray &target, QByteArray *headersOut = nullptr)
{
    QTcpSocket sock;
    sock.setProxy(QNetworkProxy::NoProxy);
    sock.connectToHost(QHostAddress::LocalHost, port);
    if (!sock.waitForConnected(3000))
        return 0;
    sock.write("GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
    sock.flush();
    QByteArray raw;
    QElapsedTimer timer;
    timer.start();
    while (raw.indexOf("\r\n\r\n") < 0 && timer.elapsed() < 5000) {
        if (sock.bytesAvailable() > 0)
            raw += sock.readAll();
        else if (!sock.waitForReadyRead(200) && sock.state() != QAbstractSocket::ConnectedState)
            break;
    }
    const int sep = raw.indexOf("\r\n\r\n");
    if (sep < 0)
        return 0;
    if (headersOut)
        *headersOut = raw.left(sep);
    const QList<QByteArray> parts = raw.left(sep).split('\n').value(0).trimmed().split(' ');
    return parts.size() >= 2 ? parts.at(1).toInt() : 0;
}

struct IntendFixture {
    QTemporaryDir root;
    QString cfgDir;
    QString inboxDir;
    EnvGuard cfgEnv{"TENDER_CONFIG_DIR"};
    EnvGuard listenEnv{"TENDER_AWAY_NO_LISTEN"};
    EnvGuard firewallEnv{"TENDER_INTEND_NO_FIREWALL"};
    std::unique_ptr<Settings> settings;
    std::unique_ptr<AwayService> away;
    std::unique_ptr<LockService> lock;
    std::unique_ptr<IntendHttpServer> server;
    quint16 port = 0;

    bool init(bool awayEnabled, bool createAway, bool startServer = true,
              bool createLock = false)
    {
        if (!root.isValid())
            return false;
        cfgDir = QDir(root.path()).filePath(QStringLiteral("cfg"));
        inboxDir = QDir(root.path()).filePath(QStringLiteral("inbox"));
        if (!QDir().mkpath(cfgDir) || !QDir().mkpath(inboxDir))
            return false;
        cfgEnv.set(cfgDir.toUtf8());
        listenEnv.set("1");
        firewallEnv.set("1");
        writeConfig(awayEnabled);
        settings = std::make_unique<Settings>();
        if (createLock)
            lock = std::make_unique<LockService>();
        if (createAway) {
            away = std::make_unique<AwayService>(settings.get());
            QTest::qWait(150); // let the constructor's queued start run
        }
        port = intendFreePort();
        if (port == 0)
            return false;
        server = makeServer();
        server->setPortOverride(int(port));
        if (startServer)
            server->start();
        return !startServer || server->isRunning();
    }

    std::unique_ptr<IntendHttpServer> makeServer()
    {
        // /lock* handlers run on LockService's thread; in tests that is the
        // test thread (pumped by intendRequestPumped) and the lock action just
        // enters the idle lock screen directly (no ShellController needed).
        std::function<void()> lockNow;
        if (lock)
            lockNow = [this]() { lock->showIdleLock(); };
        return std::make_unique<IntendHttpServer>(settings.get(), away.get(), lock.get(),
                                                  std::move(lockNow));
    }

    void writeConfig(bool awayEnabled)
    {
        QSettings ini(QDir(cfgDir).filePath(QStringLiteral("config.ini")), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.enabled"), awayEnabled);
        ini.setValue(QStringLiteral("away.hotspotFallback"), false);
        ini.setValue(QStringLiteral("away.receiveDir"), inboxDir);
        ini.sync();
    }

    void setAwayEnabled(bool on)
    {
        writeConfig(on);
        if (settings)
            settings->setAwayEnabled(on);
    }

    bool restartServer()
    {
        if (server)
            server->stop();
        server.reset();
        port = intendFreePort();
        if (port == 0)
            return false;
        server = makeServer();
        server->setPortOverride(int(port));
        server->start();
        return server->isRunning();
    }

    QByteArray token() const
    {
        return server ? server->token().toLatin1() : QByteArray();
    }

    QList<QPair<QByteArray, QByteArray>> auth() const
    {
        return {{QByteArrayLiteral("Authorization"), QByteArrayLiteral("Bearer ") + token()}};
    }

    QString auditPath() const
    {
        return QDir(cfgDir).filePath(QStringLiteral("inten-audit.jsonl"));
    }

    QList<QJsonObject> auditLines() const
    {
        QList<QJsonObject> out;
        QFile file(auditPath());
        if (!file.open(QIODevice::ReadOnly))
            return out;
        for (const QByteArray &line : file.readAll().split('\n')) {
            const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed());
            if (doc.isObject())
                out.append(doc.object());
        }
        return out;
    }

    ~IntendFixture()
    {
        if (server)
            server->stop();
        server.reset();
        lock.reset();
        away.reset();
        settings.reset();
    }
};

} // namespace

void TestCore::intendRangeParse()
{
    using IntendRange::Result;
    auto parse = [](const QByteArray &header, quint64 size) {
        return IntendRange::parseRange(header, size);
    };

    QVERIFY(parse("", 100).kind == Result::Kind::Full);
    QVERIFY(parse("   ", 100).kind == Result::Kind::Full);

    {
        const auto r = parse("bytes=0-9", 100);
        QVERIFY(r.kind == Result::Kind::Partial);
        QCOMPARE(r.start, quint64(0));
        QCOMPARE(r.end, quint64(9));
    }
    {
        const auto r = parse("bytes=10-", 100);
        QVERIFY(r.kind == Result::Kind::Partial);
        QCOMPARE(r.start, quint64(10));
        QCOMPARE(r.end, quint64(99));
    }
    {
        const auto r = parse("bytes=90-95", 100);
        QVERIFY(r.kind == Result::Kind::Partial);
        QCOMPARE(r.start, quint64(90));
        QCOMPARE(r.end, quint64(95));
    }
    { // End clamped to size - 1.
        const auto r = parse("bytes=50-9999", 100);
        QVERIFY(r.kind == Result::Kind::Partial);
        QCOMPARE(r.start, quint64(50));
        QCOMPARE(r.end, quint64(99));
    }
    // Start at/after size -> 416.
    QVERIFY(parse("bytes=100-", 100).kind == Result::Kind::Unsatisfiable);
    QVERIFY(parse("bytes=200-300", 100).kind == Result::Kind::Unsatisfiable);
    QVERIFY(parse("bytes=100-100", 100).kind == Result::Kind::Unsatisfiable);
    // Empty file.
    QVERIFY(parse("", 0).kind == Result::Kind::Full);
    QVERIFY(parse("bytes=0-", 0).kind == Result::Kind::Unsatisfiable);
    QVERIFY(parse("bytes=0-0", 0).kind == Result::Kind::Unsatisfiable);
    // Single byte.
    {
        const auto r = parse("bytes=0-0", 1);
        QVERIFY(r.kind == Result::Kind::Partial);
        QCOMPARE(r.start, quint64(0));
        QCOMPARE(r.end, quint64(0));
    }
    // Ignored forms -> full body (RFC 9110 allows ignoring).
    QVERIFY(parse("bytes=0-1,4-5", 100).kind == Result::Kind::Full);
    QVERIFY(parse("bytes=-5", 100).kind == Result::Kind::Full);
    QVERIFY(parse("items=0-1", 100).kind == Result::Kind::Full);
    QVERIFY(parse("bytes=9-3", 100).kind == Result::Kind::Full);
    QVERIFY(parse("bytes=abc", 100).kind == Result::Kind::Full);
    QVERIFY(parse("bytes=", 100).kind == Result::Kind::Full);
    QVERIFY(parse("bytes=1", 100).kind == Result::Kind::Full);
    QVERIFY(parse("bytes=--", 100).kind == Result::Kind::Full);
    {
        const auto r = parse("Bytes=5-6", 100);
        QVERIFY(r.kind == Result::Kind::Partial);
        QCOMPARE(r.start, quint64(5));
        QCOMPARE(r.end, quint64(6));
    }
}

void TestCore::intendQrCodec()
{
    QFile file(QDir(QStringLiteral(TENDER_SOURCE_DIR))
                   .filePath(QStringLiteral("tests/data/intend_qr_expected.json")));
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
    const QJsonObject expected = QJsonDocument::fromJson(file.readAll()).object();
    QVERIFY(expected.contains(QStringLiteral("URL_AUTO_MASK")));

    auto matrixString = [](const QVector<QVector<bool>> &matrix) {
        QStringList rows;
        rows.reserve(matrix.size());
        for (const auto &row : matrix) {
            QString text;
            text.reserve(row.size());
            for (bool cell : row)
                text += cell ? QLatin1Char('1') : QLatin1Char('0');
            rows << text;
        }
        return rows.join(QLatin1Char('/'));
    };
    const QString url = QStringLiteral(
        "http://192.168.1.100:47658/m?t=abcdefghijklmnopqrstuvwxyz0123456789ABCDEFG");
    const QString longText = url + url.left(40);
    const QList<QPair<QString, QString>> texts = {
        {QStringLiteral("HELLO"), QStringLiteral("HELLO")},
        {QStringLiteral("URL"), url},
        {QStringLiteral("LONG"), longText},
    };
    int compared = 0;
    for (const auto &item : texts) {
        for (int mask = 0; mask < 8; ++mask) {
            const QString key = item.first + QLatin1Char('_') + QString::number(mask);
            if (!expected.contains(key))
                continue;
            QString error;
            const auto matrix = QrCodec::matrix(item.second, &error, mask);
            QVERIFY2(!matrix.isEmpty(), qPrintable(error));
            QCOMPARE(matrixString(matrix), expected.value(key).toString());
            ++compared;
        }
    }
    QVERIFY(compared >= 12);

    // Auto mask selection matches segno for the URL (lowest penalty -> mask 4).
    QString error;
    const auto autoMatrix = QrCodec::matrix(url, &error);
    QVERIFY2(!autoMatrix.isEmpty(), qPrintable(error));
    const int segnoMask = int(expected.value(QStringLiteral("URL_AUTO_MASK")).toDouble());
    QCOMPARE(matrixString(autoMatrix),
             expected.value(QStringLiteral("URL_%1").arg(segnoMask)).toString());

    const QImage image = QrCodec::render(QStringLiteral("HELLO"), 4);
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize((21 + 8) * 4, (21 + 8) * 4));
    QCOMPARE(image.pixelColor(0, 0), QColor(Qt::white));

    const auto tooLong = QrCodec::matrix(QString(400, QLatin1Char('a')), &error);
    QVERIFY(tooLong.isEmpty());
    QVERIFY(!error.isEmpty());
}

void TestCore::intendHttpBasics()
{
    IntendFixture fx;
    QVERIFY(fx.init(false, true));

    // Unknown route, wrong method, JSON error shape, Connection: close.
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/nope");
        QCOMPARE(r.status, 404);
        const QJsonObject o = intendJson(r);
        QCOMPARE(o.value("ok").toBool(true), false);
        QCOMPARE(o.value("code").toString(), QStringLiteral("unknown_route"));
        QVERIFY(!o.value("error").toString().isEmpty());
        QCOMPARE(r.headers.value("connection"), QStringLiteral("close"));
        QCOMPARE(r.headers.value("cache-control"), QStringLiteral("no-store"));
        // CORS: the phone WebView calls from http://localhost, so every
        // response (errors included) must be readable cross-origin.
        QCOMPARE(r.headers.value("access-control-allow-origin"), QStringLiteral("*"));
    }
    {
        const IntendResp r = intendRequest(fx.port, "POST", "/ping", {}, QByteArray("{}"));
        QCOMPARE(r.status, 405);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("method_not_allowed"));
    }
    {
        const IntendResp r = intendRequest(fx.port, "PUT", "/sessions");
        QCOMPARE(r.status, 405);
    }
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/");
        QCOMPARE(r.status, 404);
    }

    // CORS preflight: answered before auth, on every path, without a token
    // (a preflight never carries Authorization; it lists it in
    // Access-Control-Request-Headers instead).
    fx.server->setRequireTokenForTests(true);
    for (const char *target : {"/ping", "/messages", "/events?sessionId=x",
                               "/upload?sid=a&offset=0&size=1", "/download?path=C%3A%2Fx",
                               "/files/abc", "/m"}) {
        const IntendResp r = intendRequest(
            fx.port, "OPTIONS", target,
            {{"Origin", "http://localhost"},
             {"Access-Control-Request-Method", "POST"},
             {"Access-Control-Request-Headers", "authorization, content-type"}});
        QCOMPARE(r.status, 204);
        QCOMPARE(r.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        const QString methods = r.headers.value("access-control-allow-methods");
        QVERIFY(methods.contains("GET") && methods.contains("POST") && methods.contains("OPTIONS"));
        const QString allowHeaders = r.headers.value("access-control-allow-headers").toLower();
        for (const char *h : {"authorization", "content-type", "range", "x-session-id",
                              "x-intend-filename", "x-intend-sha256"}) {
            QVERIFY2(allowHeaders.contains(QLatin1String(h)), h);
        }
        QVERIFY(r.headers.value("access-control-max-age").toInt() > 0);
        QVERIFY(r.body.isEmpty());
    }
    // 403 responses stay unreadable to the wrong token, but carry CORS headers
    // so the client can parse the JSON error instead of a network TypeError.
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/ping",
                                           {{"Origin", "http://localhost"}});
        QCOMPARE(r.status, 403);
        QCOMPARE(r.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("unauthorized"));
    }
    fx.server->setRequireTokenForTests(false);

    // Static /m assets need no token (even when tokens are enforced).
    fx.server->setRequireTokenForTests(true);
    {
        const IntendResp html = intendRequest(fx.port, "GET", "/m");
        QCOMPARE(html.status, 200);
        QVERIFY(html.headers.value("content-type").contains("text/html"));
        QCOMPARE(html.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        QVERIFY(html.body.contains("InTend"));
        const IntendResp js = intendRequest(fx.port, "GET", "/m.js");
        QCOMPARE(js.status, 200);
        QVERIFY(js.headers.value("content-type").contains("javascript"));
        QVERIFY(js.body.contains("/messages"));
        const IntendResp css = intendRequest(fx.port, "GET", "/m.css");
        QCOMPARE(css.status, 200);
        QVERIFY(css.headers.value("content-type").contains("text/css"));
        QVERIFY(!css.body.isEmpty());
    }
    // Data route without token -> 403 JSON (auth happens before body parsing).
    {
        const IntendResp r = intendRequest(fx.port, "POST", "/messages",
                                           {{"Content-Type", "application/json"}}, "{}");
        QCOMPARE(r.status, 403);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("unauthorized"));
    }
    fx.server->setRequireTokenForTests(false);

    // Oversized JSON body -> 413 (rejected from Content-Length before reading).
    {
        QTcpSocket sock;
        sock.setProxy(QNetworkProxy::NoProxy);
        sock.connectToHost(QHostAddress::LocalHost, fx.port);
        QVERIFY(sock.waitForConnected(3000));
        sock.write("POST /messages HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
                   "Content-Length: 65537\r\nConnection: close\r\n\r\n");
        sock.flush();
        IntendResp r;
        QVERIFY(intendReadResponse(sock, &r, 5000));
        QCOMPARE(r.status, 413);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("body_too_large"));
    }
    // Oversized upload window -> 413 window_too_large.
    {
        QTcpSocket sock;
        sock.setProxy(QNetworkProxy::NoProxy);
        sock.connectToHost(QHostAddress::LocalHost, fx.port);
        QVERIFY(sock.waitForConnected(3000));
        sock.write("POST /upload?sid=big&offset=0&size=20000000 HTTP/1.1\r\nHost: x\r\n"
                   "X-Intend-Filename: big.bin\r\nContent-Length: 16777217\r\n"
                   "Connection: close\r\n\r\n");
        sock.flush();
        IntendResp r;
        QVERIFY(intendReadResponse(sock, &r, 5000));
        QCOMPARE(r.status, 413);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("window_too_large"));
    }
    // Garbage request line -> 400.
    {
        QTcpSocket sock;
        sock.setProxy(QNetworkProxy::NoProxy);
        sock.connectToHost(QHostAddress::LocalHost, fx.port);
        QVERIFY(sock.waitForConnected(3000));
        sock.write("GARBAGE\r\n\r\n");
        sock.flush();
        IntendResp r;
        QVERIFY(intendReadResponse(sock, &r, 5000));
        QCOMPARE(r.status, 400);
    }

    // NDJSON headers on /events (use a fresh session; courier off -> immediate done).
    const QJsonObject posted = intendSendJson(
        fx.port, "POST", "/messages",
        QJsonObject{{QStringLiteral("text"), QStringLiteral("你好")}});
    QVERIFY(posted.value("ok").toBool());
    const QString sessionId = posted.value("sessionId").toString();
    {
        const IntendResp r =
            intendRequest(fx.port, "GET", "/events?sessionId=" + sessionId.toLatin1());
        QCOMPARE(r.status, 200);
        QVERIFY(r.headers.value("content-type").contains("application/x-ndjson"));
        QCOMPARE(r.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        QCOMPARE(r.headers.value("connection"), QStringLiteral("close"));
        const auto events = intendNdjson(r.body);
        QCOMPARE(events.size(), 2);
        QCOMPARE(events.at(0).value("type").toString(), QStringLiteral("sessionId"));
        QCOMPARE(events.at(0).value("content").toString(), sessionId);
        QCOMPARE(events.at(1).value("type").toString(), QStringLiteral("done"));
        QVERIFY(events.at(1).value("content").isNull());
    }
    // /files with an invalid/unknown id -> 404 unknown_ticket.
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/files/0000000000000000");
        QCOMPARE(r.status, 404);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("unknown_ticket"));
    }
    // Probe JSON: keys present, never contains the token.
    {
        const QJsonObject probe = fx.server->probeJson();
        for (const char *key : {"enabled", "listening", "port", "hasPairedPhone", "lastPhoneSeen",
                                "apiConfigured", "awayEnabled", "trustedPeerCount"}) {
            QVERIFY2(probe.contains(QString::fromLatin1(key)), key);
        }
        QVERIFY(!probe.contains(QStringLiteral("token")));
        QVERIFY(!QString::fromUtf8(QJsonDocument(probe).toJson()).contains(fx.token()));
        QCOMPARE(probe.value("listening").toBool(), true);
        QCOMPARE(probe.value("port").toInt(), int(fx.port));
    }
}

void TestCore::intendAuthTokenAndRevoke()
{
    IntendFixture fx;
    QVERIFY(fx.init(false, true));

    const QByteArray token1 = fx.token();
    QVERIFY(token1.size() >= 43); // >= 32 random bytes, base64url (43 chars)
    QVERIFY(!token1.contains('+') && !token1.contains('/')); // base64url alphabet

    // Loopback is token-free by default.
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/ping");
        QCOMPARE(r.status, 200);
        QVERIFY(intendJson(r).value("ok").toBool());
    }

    fx.server->setRequireTokenForTests(true);
    // Missing token -> 403 + pair_fail audit line.
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/ping");
        QCOMPARE(r.status, 403);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("unauthorized"));
    }
    // Wrong tokens -> 403.
    {
        const IntendResp r = intendRequest(
            fx.port, "GET", "/ping",
            {{"Authorization", "Bearer wrong-token"}});
        QCOMPARE(r.status, 403);
    }
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/ping?t=wrong");
        QCOMPARE(r.status, 403);
    }
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/ping?t=" + token1);
        QCOMPARE(r.status, 200);
    }
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/ping", fx.auth());
        QCOMPARE(r.status, 200);
        QVERIFY(intendJson(r).value("ok").toBool());
        QVERIFY(r.body.contains("\"apiConfigured\""));
        QVERIFY(r.body.contains("\"trustedPeerCount\""));
    }
    // Authorized remote access records lastPhoneSeen.
    QVERIFY(!fx.server->lastPhoneSeen().isEmpty());

    // Rotate: old token 403 immediately, new token 200.
    QString newToken;
    {
        const QByteArray oldToken = token1;
        IntendStore store(fx.cfgDir);
        QString rotated;
        QVERIFY(store.rotateToken(&rotated));
        fx.server->refresh();
        const QByteArray newTok = rotated.toLatin1();
        QVERIFY(newTok != oldToken);
        {
            const IntendResp r = intendRequest(
                fx.port, "GET", "/ping", {{"Authorization", "Bearer " + oldToken}});
            QCOMPARE(r.status, 403);
        }
        {
            const IntendResp r = intendRequest(
                fx.port, "GET", "/ping", {{"Authorization", "Bearer " + newTok}});
            QCOMPARE(r.status, 200);
        }
        {
            const IntendResp r = intendRequest(fx.port, "GET", "/ping?t=" + newTok);
            QCOMPARE(r.status, 200);
        }
        newToken = rotated;
    }
    // Audit: pair_fail + token_reset present, no token plaintext anywhere.
    {
        QFile file(fx.auditPath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray auditBytes = file.readAll();
        QVERIFY(!auditBytes.contains(token1));
        QVERIFY(!auditBytes.contains(newToken.toUtf8()));
        const auto lines = fx.auditLines();
        bool sawPairFail = false;
        bool sawTokenReset = false;
        for (const QJsonObject &line : lines) {
            const QString op = line.value("op").toString();
            if (op == QLatin1String("pair_fail"))
                sawPairFail = true;
            if (op == QLatin1String("token_reset"))
                sawTokenReset = true;
            QCOMPARE(line.value("channel").toString(), QStringLiteral("intend"));
        }
        QVERIFY(sawPairFail);
        QVERIFY(sawTokenReset);
    }
    // Token persists across server restart.
    QVERIFY(fx.restartServer());
    QCOMPARE(fx.server->token(), newToken);
    {
        const IntendResp r = intendRequest(fx.port, "GET", "/ping");
        QCOMPARE(r.status, 200); // new server: loopback free again
    }
}

void TestCore::intendUploadWindows()
{
    IntendFixture fx;
    QVERIFY(fx.init(false, true));
    const quint16 port = fx.port;

    // Capability probe.
    {
        const IntendResp r = intendRequest(port, "GET", "/upload");
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("parts").toBool(), true);
        QCOMPARE(qint64(o.value("min_part").toDouble()), qint64(4194304));
    }

    const QByteArray data = intendTestBytes(1000, 71);
    const QString name = QStringLiteral("测试 文件.bin");
    const QByteArray nameHeader = QUrl::toPercentEncoding(name);
    auto uploadWindow = [&](const QByteArray &sid, qint64 offset, qint64 total,
                            const QByteArray &filename, const QByteArray &chunk,
                            const QByteArray &extraSha = {}, const QByteArray &sessionId = {}) {
        QList<QPair<QByteArray, QByteArray>> headers{
            {QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/octet-stream")},
            {QByteArrayLiteral("X-Intend-Filename"), filename},
        };
        if (!extraSha.isEmpty())
            headers.append({QByteArrayLiteral("X-Intend-Sha256"), extraSha});
        if (!sessionId.isEmpty())
            headers.append({QByteArrayLiteral("X-Session-Id"), sessionId});
        const QByteArray target = "/upload?sid=" + QUrl::toPercentEncoding(QString::fromLatin1(sid))
                                  + "&offset=" + QByteArray::number(offset)
                                  + "&size=" + QByteArray::number(total);
        return intendRequest(fx.port, "POST", target, headers, chunk);
    };

    // Out-of-order windows + duplicate window does not double count.
    {
        IntendResp r = uploadWindow("u1", 500, 1000, nameHeader, data.mid(500));
        QCOMPARE(r.status, 200);
        QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("done").toBool(), false);
        QCOMPARE(qint64(o.value("received").toDouble()), qint64(500));
        QCOMPARE(o.value("missing").toArray().size(), 1);
        QCOMPARE(qint64(o.value("missing").toArray().at(0).toArray().at(0).toDouble()), qint64(0));
        QCOMPARE(qint64(o.value("missing").toArray().at(0).toArray().at(1).toDouble()), qint64(500));
        // Duplicate window.
        r = uploadWindow("u1", 500, 1000, nameHeader, data.mid(500));
        QCOMPARE(r.status, 200);
        o = intendJson(r);
        QCOMPARE(qint64(o.value("received").toDouble()), qint64(500));
        // GET status matches.
        const IntendResp st = intendRequest(port, "GET", "/upload?sid=u1");
        QCOMPARE(st.status, 200);
        QCOMPARE(qint64(intendJson(st).value("received").toDouble()), qint64(500));
        // Part file exists while in flight.
        QVERIFY(QFileInfo::exists(QDir(fx.inboxDir).filePath(".intend-parts/u1.part")));
        // Complete with the missing window.
        r = uploadWindow("u1", 0, 1000, nameHeader, data.mid(0, 500));
        QCOMPARE(r.status, 200);
        o = intendJson(r);
        QVERIFY(o.value("done").toBool());
        QVERIFY(o.value("first").toBool());
        const QString path = o.value("path").toString();
        QCOMPARE(QFileInfo(path).fileName(), QStringLiteral("测试 文件.bin"));
        QCOMPARE(QFileInfo(path).absolutePath(),
                 QDir(fx.inboxDir).absolutePath());
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), data);
        saved.close();
        // Session + sidecar cleaned up after landing.
        QVERIFY(!QFileInfo::exists(QDir(fx.inboxDir).filePath(".intend-parts/u1.part")));
        QVERIFY(!QFileInfo::exists(QDir(fx.inboxDir).filePath(".intend-parts/u1.json")));
        // Landed name shows up on the inbox.
        QCOMPARE(intendJson(intendRequest(port, "GET", "/upload?sid=u1")).value("ok").toBool(),
                 false); // session forgotten after landing -> 404
    }
    // Conflict at landing: keepBothName -> "(2)".
    {
        const IntendResp r = uploadWindow("u2", 0, 1000, nameHeader, data);
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("done").toBool());
        QCOMPARE(QFileInfo(o.value("path").toString()).fileName(),
                 QStringLiteral("测试 文件 (2).bin"));
    }
    // Missing bytes keep the final name absent.
    {
        const QByteArray partName = QUrl::toPercentEncoding(QStringLiteral("部分.bin"));
        const QByteArray partData = intendTestBytes(1000, 99);
        const IntendResp r = uploadWindow("u3", 700, 1000, partName, partData.mid(700));
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QCOMPARE(o.value("done").toBool(), false);
        const QJsonArray missing = o.value("missing").toArray();
        QCOMPARE(missing.size(), 1);
        QCOMPARE(qint64(missing.at(0).toArray().at(0).toDouble()), qint64(0));
        QCOMPARE(qint64(missing.at(0).toArray().at(1).toDouble()), qint64(700));
        QVERIFY(!QFileInfo::exists(QDir(fx.inboxDir).filePath(QStringLiteral("部分.bin"))));
        QVERIFY(QFileInfo::exists(QDir(fx.inboxDir).filePath(".intend-parts/u3.part")));
    }
    // sid metadata mismatch -> 409.
    {
        const QByteArray a = QUrl::toPercentEncoding(QStringLiteral("a.bin"));
        const QByteArray b = QUrl::toPercentEncoding(QStringLiteral("b.bin"));
        const IntendResp first = uploadWindow("u4", 0, 1000, a, intendTestBytes(10, 1));
        QCOMPARE(first.status, 200);
        const IntendResp badName = uploadWindow("u4", 10, 1000, b, intendTestBytes(10, 2));
        QCOMPARE(badName.status, 409);
        QCOMPARE(intendJson(badName).value("code").toString(), QStringLiteral("sid_mismatch"));
        const IntendResp badTotal = uploadWindow("u4", 10, 999, a, intendTestBytes(10, 2));
        QCOMPARE(badTotal.status, 409);
        QCOMPARE(intendJson(badTotal).value("code").toString(), QStringLiteral("sid_mismatch"));
    }
    // Invalid sid -> 400 (never falls back to a whole-file upload).
    {
        const IntendResp r = uploadWindow("bad sid!", 0, 10, nameHeader, intendTestBytes(10, 3));
        QCOMPARE(r.status, 400);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("invalid_sid"));
        const IntendResp g = intendRequest(port, "GET", "/upload?sid=bad%20sid");
        QCOMPARE(g.status, 400);
    }
    // Missing filename header -> 400.
    {
        const IntendResp r = intendRequest(
            port, "POST", "/upload?sid=u5&offset=0&size=10",
            {{"X-Intend-Filename", ""}}, intendTestBytes(10, 4));
        QCOMPARE(r.status, 400);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("invalid_filename"));
    }
    // Invalid window arithmetic -> 400.
    {
        const IntendResp r = uploadWindow("u5", 0, 10, nameHeader, intendTestBytes(11, 4));
        QCOMPARE(r.status, 400);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("invalid_window"));
        const IntendResp r2 = uploadWindow("u5", 10, 10, nameHeader, intendTestBytes(1, 4));
        QCOMPARE(r2.status, 400);
    }
    // sha256 mismatch -> 422 and part removed.
    {
        const QByteArray wrongSha(64, '0');
        const QByteArray smallBytes = intendTestBytes(500, 5);
        const IntendResp r = uploadWindow("u6", 0, 500, nameHeader, smallBytes, wrongSha);
        QCOMPARE(r.status, 422);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("sha256_mismatch"));
        QVERIFY(!QFileInfo::exists(QDir(fx.inboxDir).filePath(".intend-parts/u6.part")));
        QVERIFY(!QFileInfo::exists(QDir(fx.inboxDir).filePath(".intend-parts/u6.json")));
        QCOMPARE(intendRequest(port, "GET", "/upload?sid=u6").status, 404);
    }
    // Declared sha256 that matches -> lands.
    {
        const QByteArray payload = intendTestBytes(800, 6);
        const QByteArray sha = QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex();
        const QByteArray fname = QUrl::toPercentEncoding(QStringLiteral("校验.bin"));
        IntendResp r = uploadWindow("u7", 300, 800, fname, payload.mid(300), sha);
        QCOMPARE(r.status, 200);
        QCOMPARE(intendJson(r).value("done").toBool(), false);
        r = uploadWindow("u7", 0, 800, fname, payload.mid(0, 300), sha);
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("done").toBool());
        QFile file(o.value("path").toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), payload);
    }
    // Landing with a legacy X-Session-Id lands in the inbox only: no upload
    // system line is appended to the session (phone also filters old rows).
    {
        const QJsonObject post = intendSendJson(
            port, "POST", "/messages",
            QJsonObject{{QStringLiteral("text"), QStringLiteral("准备上传")},
                        {QStringLiteral("phoneName"), QStringLiteral("上传手机")}});
        QVERIFY(post.value("ok").toBool());
        QCOMPARE(post.value("courier").toBool(), false);
        const QString sessionId = post.value("sessionId").toString();
        const QByteArray payload = intendTestBytes(300, 8);
        const QByteArray fname = QUrl::toPercentEncoding(QStringLiteral("上传落行.txt"));
        IntendResp r = uploadWindow("u8", 0, 300, fname, payload, {}, sessionId.toLatin1());
        QCOMPARE(r.status, 200);
        QVERIFY(intendJson(r).value("done").toBool());
        QCOMPARE(QFileInfo(intendJson(r).value("path").toString()).fileName(),
                 QStringLiteral("上传落行.txt"));
        const IntendResp sr = intendRequest(
            port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
        const QJsonArray messages = intendJson(sr).value("messages").toArray();
        QCOMPARE(messages.size(), 1);
        QCOMPARE(messages.at(0).toObject().value("text").toString(),
                 QStringLiteral("准备上传"));
        QCOMPARE(intendJson(sr).value("total").toInt(), 1);
    }
    // Sidecar resume across a server restart, then TTL sweep.
    {
        const QByteArray payload = intendTestBytes(1000, 12);
        const QByteArray fname = QUrl::toPercentEncoding(QStringLiteral("续传.bin"));
        IntendResp r = uploadWindow("u9", 0, 1000, fname, payload.mid(0, 600));
        QCOMPARE(r.status, 200);
        QCOMPARE(intendJson(r).value("done").toBool(), false);
        QVERIFY(fx.restartServer());
        const quint16 newPort = fx.port;
        const IntendResp st = intendRequest(newPort, "GET", "/upload?sid=u9");
        QCOMPARE(st.status, 200);
        const QJsonObject so = intendJson(st);
        QCOMPARE(qint64(so.value("received").toDouble()), qint64(600));
        QCOMPARE(qint64(so.value("missing").toArray().at(0).toArray().at(0).toDouble()),
                 qint64(600));
        const QByteArray target = "/upload?sid=u9&offset=600&size=1000";
        r = intendRequest(newPort, "POST", target,
                          {{"Content-Type", "application/octet-stream"},
                           {"X-Intend-Filename", fname}},
                          payload.mid(600));
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("done").toBool());
        QFile file(o.value("path").toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), payload);
    }
    {
        // Older-than-7-days part is swept when a new server starts.
        const QByteArray payload = intendTestBytes(500, 13);
        const QByteArray fname = QUrl::toPercentEncoding(QStringLiteral("过期.bin"));
        const IntendResp r = uploadWindow("u10", 0, 500, fname, payload.mid(0, 100));
        QCOMPARE(r.status, 200);
        const QString sidecarPath = QDir(fx.inboxDir).filePath(".intend-parts/u10.json");
        QVERIFY(QFileInfo::exists(sidecarPath));
        QFile file(sidecarPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject sidecar = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        const QDateTime old = QDateTime::currentDateTimeUtc().addDays(-8);
        sidecar.insert(QStringLiteral("createdAt"), old.toString(Qt::ISODate));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QJsonDocument(sidecar).toJson(QJsonDocument::Compact));
        file.close();
        QVERIFY(fx.restartServer());
        QVERIFY(!QFileInfo::exists(sidecarPath));
        QVERIFY(!QFileInfo::exists(QDir(fx.inboxDir).filePath(".intend-parts/u10.part")));
    }
    // Audit records the upload landing.
    {
        const auto lines = fx.auditLines();
        bool sawUpload = false;
        for (const QJsonObject &line : lines) {
            if (line.value("op").toString() == QLatin1String("upload")
                && line.value("status").toString() == QLatin1String("ok")) {
                sawUpload = true;
                QVERIFY(!line.value("path").toString().isEmpty());
            }
        }
        QVERIFY(sawUpload);
    }
}

void TestCore::intendDownloadDirect()
{
    IntendFixture fx;
    QVERIFY(fx.init(false, true));
    const quint16 port = fx.port;

    const QByteArray content = intendTestBytes(100000, 21);
    const QString fileName = QStringLiteral("测试 文档.txt");
    const QString filePath = QDir(fx.root.path()).filePath(fileName);
    QVERIFY(writeTestFile(filePath, content));
    const QByteArray encodedPath = QUrl::toPercentEncoding(filePath);

    // ?meta=1
    {
        const IntendResp r = intendRequest(port, "GET", "/download?path=" + encodedPath + "&meta=1");
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("name").toString(), fileName);
        QCOMPARE(qint64(o.value("size").toDouble()), qint64(content.size()));
        QVERIFY(qint64(o.value("mtimeMs").toDouble()) > 0);
    }
    // Full 200 body.
    {
        const IntendResp r = intendRequest(port, "GET", "/download?path=" + encodedPath);
        QCOMPARE(r.status, 200);
        QCOMPARE(r.body, content);
        QCOMPARE(r.headers.value("accept-ranges"), QStringLiteral("bytes"));
        QCOMPARE(r.headers.value("content-type"), QStringLiteral("text/plain; charset=utf-8"));
        QCOMPARE(r.headers.value("cache-control"), QStringLiteral("no-store"));
        QCOMPARE(r.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        QVERIFY(r.headers.value("access-control-expose-headers")
                    .toLower()
                    .contains(QStringLiteral("content-range")));
        QCOMPARE(qint64(r.headers.value("content-length").toLongLong()), qint64(content.size()));
        const QString disposition = r.headers.value("content-disposition");
        QVERIFY(disposition.startsWith(QStringLiteral("attachment; filename=\"")));
        QVERIFY(disposition.contains(QStringLiteral("filename*=UTF-8''")
                                     + QString::fromLatin1(QUrl::toPercentEncoding(fileName))));
    }
    // 206 range with Content-Range.
    {
        const IntendResp r = intendRequest(
            port, "GET", "/download?path=" + encodedPath, {{"Range", "bytes=100-199"}});
        QCOMPARE(r.status, 206);
        QCOMPARE(r.headers.value("content-range"),
                 QStringLiteral("bytes 100-199/100000"));
        QCOMPARE(qint64(r.headers.value("content-length").toLongLong()), qint64(100));
        QCOMPARE(r.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        QVERIFY(r.headers.value("access-control-expose-headers")
                    .toLower()
                    .contains(QStringLiteral("content-range")));
        QCOMPARE(r.body, content.mid(100, 100));
    }
    // Open-ended range.
    {
        const IntendResp r = intendRequest(
            port, "GET", "/download?path=" + encodedPath, {{"Range", "bytes=99990-"}});
        QCOMPARE(r.status, 206);
        QCOMPARE(r.headers.value("content-range"),
                 QStringLiteral("bytes 99990-99999/100000"));
        QCOMPARE(r.body, content.mid(99990));
    }
    // Start past end -> 416, no body.
    {
        const IntendResp r = intendRequest(
            port, "GET", "/download?path=" + encodedPath, {{"Range", "bytes=100000-"}});
        QCOMPARE(r.status, 416);
        QCOMPARE(r.headers.value("content-range"), QStringLiteral("bytes */100000"));
        QCOMPARE(r.headers.value("content-length"), QStringLiteral("0"));
        QCOMPARE(r.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        QVERIFY(r.body.isEmpty());
    }
    // Ignored range forms serve the full body.
    for (const char *range : {"bytes=0-1,4-5", "bytes=-5", "bytes=9-3", "items=0-1"}) {
        const IntendResp r = intendRequest(
            port, "GET", "/download?path=" + encodedPath, {{"Range", range}});
        QCOMPARE(r.status, 200);
        QCOMPARE(r.body.size(), content.size());
    }
    // Missing path / nonexistent / directory.
    {
        const IntendResp r = intendRequest(port, "GET", "/download");
        QCOMPARE(r.status, 400);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("invalid_path"));
    }
    {
        const IntendResp r = intendRequest(
            port, "GET",
            "/download?path=" + QUrl::toPercentEncoding(QDir(fx.root.path()).filePath("nope.bin")));
        QCOMPARE(r.status, 404);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("not_found"));
    }
    {
        const IntendResp r = intendRequest(
            port, "GET", "/download?path=" + QUrl::toPercentEncoding(fx.root.path()));
        QCOMPARE(r.status, 404);
    }
    // OS access denied -> 403 (hold the file with exclusive sharing mode).
    {
        const QString lockedPath = QDir(fx.root.path()).filePath(QStringLiteral("locked.bin"));
        QVERIFY(writeTestFile(lockedPath, "locked"));
        const std::wstring wide = QDir::toNativeSeparators(lockedPath).toStdWString();
        HANDLE handle = CreateFileW(wide.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(handle != INVALID_HANDLE_VALUE);
        const IntendResp r = intendRequest(
            port, "GET", "/download?path=" + QUrl::toPercentEncoding(lockedPath));
        CloseHandle(handle);
        QCOMPARE(r.status, 403);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("access_denied"));
    }

    // Audit lines: download entries with status/path/bytes/range, never content.
    {
        const auto lines = fx.auditLines();
        QSet<QString> statuses;
        bool sawRange = false;
        for (const QJsonObject &line : lines) {
            if (line.value("op").toString() != QLatin1String("download"))
                continue;
            statuses.insert(line.value("status").toString());
            if (!line.value("range").toString().isEmpty())
                sawRange = true;
        }
        for (const QString &expected : {QStringLiteral("200"), QStringLiteral("206"),
                                        QStringLiteral("416"), QStringLiteral("404"),
                                        QStringLiteral("403"), QStringLiteral("400")}) {
            QVERIFY2(statuses.contains(expected), qPrintable(expected));
        }
        QVERIFY(sawRange);
        QFile audit(fx.auditPath());
        QVERIFY(audit.open(QIODevice::ReadOnly));
        QVERIFY(!audit.readAll().contains(content.mid(1000, 40)));
    }

    // Concurrency cap: 4 slow downloads hold the slots, the 5th gets 429.
    {
        const QString bigPath = QDir(fx.root.path()).filePath(QStringLiteral("big.bin"));
        QFile big(bigPath);
        QVERIFY(big.open(QIODevice::WriteOnly));
        QVERIFY(big.resize(64 * 1024 * 1024));
        big.close();
        const QByteArray encodedBig = QUrl::toPercentEncoding(bigPath);
        const QByteArray requestBytes =
            "GET /download?path=" + encodedBig + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
        QVector<QTcpSocket *> holders;
        for (int i = 0; i < 4; ++i) {
            auto *sock = new QTcpSocket();
            sock->setProxy(QNetworkProxy::NoProxy);
            sock->connectToHost(QHostAddress::LocalHost, port);
            QVERIFY(sock->waitForConnected(3000));
            sock->write(requestBytes);
            sock->flush();
            QByteArray got;
            QElapsedTimer timer;
            timer.start();
            while (got.indexOf("\r\n\r\n") < 0 && timer.elapsed() < 5000) {
                if (sock->bytesAvailable() > 0)
                    got += sock->readAll();
                else if (!sock->waitForReadyRead(200)
                         && sock->state() != QAbstractSocket::ConnectedState)
                    break;
            }
            QVERIFY2(got.contains("200 OK"), got.left(60).constData());
            holders.push_back(sock);
        }
        const int fifth = intendRawStatus(
            port, "/download?path=" + encodedBig);
        QCOMPARE(fifth, 429);
        for (QTcpSocket *sock : holders) {
            sock->abort();
            delete sock;
        }
        // Slots free up once the client sockets are gone.
        int recovered = 0;
        intendWaitFor(
            [&]() {
                recovered = intendRawStatus(port, "/download?path=" + encodedBig);
                return recovered != 429 && recovered != 0;
            },
            6000);
        QVERIFY2(recovered == 200 || recovered == 206, QByteArray::number(recovered).constData());
    }
}

void TestCore::intendTickets()
{
    IntendFixture fx;
    // Start with the courier off: AwayService disables away.enabled at
    // startup when no trusted device is paired yet. Enable it after setup.
    QVERIFY(fx.init(false, true));
    fx.setAwayEnabled(true);
    const quint16 port = fx.port;

    const QByteArray payload = intendTestBytes(5000, 31);
    const QString srcName = QStringLiteral("报告 草稿.txt");
    const QString srcPath = QDir(fx.root.path()).filePath(srcName);
    QVERIFY(writeTestFile(srcPath, payload));
    const QByteArray expectedSha =
        QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex();

    fx.away->setTestLlmTransport([srcPath](const QJsonObject &body) -> AwayLlmResponse {
        AwayLlmResponse response;
        response.ok = true;
        response.httpStatus = 200;
        bool hasToolResult = false;
        for (const QJsonValue &value : body.value(QStringLiteral("messages")).toArray()) {
            if (value.toObject().value(QStringLiteral("role")).toString() == QLatin1String("tool"))
                hasToolResult = true;
        }
        if (!hasToolResult) {
            QJsonObject args;
            args.insert(QStringLiteral("paths"), QJsonArray{srcPath});
            QJsonObject fn;
            fn.insert(QStringLiteral("name"), QStringLiteral("send_files"));
            fn.insert(QStringLiteral("arguments"),
                      QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
            QJsonObject call;
            call.insert(QStringLiteral("id"), QStringLiteral("call_ticket_1"));
            call.insert(QStringLiteral("type"), QStringLiteral("function"));
            call.insert(QStringLiteral("function"), fn);
            response.toolCalls.append(call);
        } else {
            response.content = QStringLiteral("已发送文件");
        }
        return response;
    });

    QTest::qWait(120);
    const QJsonObject posted = intendSendJson(
        port, "POST", "/messages",
        QJsonObject{{QStringLiteral("text"), QStringLiteral("把文件发我")},
                    {QStringLiteral("phoneName"), QStringLiteral("票据手机")}});
    QVERIFY(posted.value("ok").toBool());
    QCOMPARE(posted.value("courier").toBool(), true);
    const QString sessionId = posted.value("sessionId").toString();

    QString ticketId;
    QString messageId;
    QJsonObject courierMessage;
    intendWaitFor(
        [&]() {
            const IntendResp r = intendRequest(
                port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
            const QJsonArray messages = intendJson(r).value("messages").toArray();
            for (const QJsonValue &value : messages) {
                const QJsonObject m = value.toObject();
                if (m.value("via").toString() == QLatin1String("courier")) {
                    courierMessage = m;
                    messageId = m.value("id").toString();
                    return true;
                }
            }
            return false;
        },
        10000);
    QVERIFY2(!messageId.isEmpty(), "courier reply did not arrive");
    QCOMPARE(courierMessage.value("sender").toString(), QStringLiteral("me"));
    QCOMPARE(courierMessage.value("status").toString(), QStringLiteral("delivered"));
    const QJsonArray tickets = courierMessage.value("tickets").toArray();
    QCOMPARE(tickets.size(), 1);
    ticketId = tickets.at(0).toObject().value("id").toString();
    QVERIFY(IntendProtocol::isValidTicketId(ticketId));
    QCOMPARE(tickets.at(0).toObject().value("name").toString(), srcName);
    QCOMPARE(qint64(tickets.at(0).toObject().value("size").toDouble()), qint64(payload.size()));

    // Ticket audit entry.
    {
        const auto lines = fx.auditLines();
        bool sawCreate = false;
        for (const QJsonObject &line : lines) {
            if (line.value("op").toString() == QLatin1String("ticket_create"))
                sawCreate = true;
        }
        QVERIFY(sawCreate);
    }

    // Background sha256 finishes and shows up in meta.
    QString sha;
    intendWaitFor(
        [&]() {
            const IntendResp r =
                intendRequest(port, "GET", "/files/" + ticketId.toLatin1() + "?meta=1");
            const QJsonObject o = intendJson(r);
            if (o.value("sha256").isString() && !o.value("sha256").toString().isEmpty()) {
                sha = o.value("sha256").toString();
                return true;
            }
            return false;
        },
        8000);
    QCOMPARE(sha, QString::fromLatin1(expectedSha));
    {
        const IntendResp r =
            intendRequest(port, "GET", "/files/" + ticketId.toLatin1() + "?meta=1");
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QCOMPARE(o.value("name").toString(), srcName);
        QCOMPARE(qint64(o.value("size").toDouble()), qint64(payload.size()));
    }
    // Partial range does not complete the ticket.
    {
        const IntendResp r = intendRequest(
            port, "GET", "/files/" + ticketId.toLatin1(), {{"Range", "bytes=2-5"}});
        QCOMPARE(r.status, 206);
        QCOMPARE(r.headers.value("content-range"),
                 QStringLiteral("bytes 2-5/%1").arg(payload.size()));
        QCOMPARE(r.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        const QString exposed = r.headers.value("access-control-expose-headers").toLower();
        QVERIFY(exposed.contains(QStringLiteral("content-range")));
        QVERIFY(exposed.contains(QStringLiteral("x-intend-sha256")));
        QCOMPARE(r.body, payload.mid(2, 4));
        QCOMPARE(r.headers.value("x-intend-sha256"), QString::fromLatin1(expectedSha));
        const IntendResp sr = intendRequest(
            port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
        for (const QJsonValue &value : intendJson(sr).value("messages").toArray()) {
            if (value.toObject().value("id").toString() == messageId)
                QVERIFY(value.toObject().value("transfers").toArray().isEmpty());
        }
    }
    // Full download completes + records the transfer exactly once.
    auto transferCount = [&]() -> int {
        const IntendResp sr = intendRequest(
            port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
        for (const QJsonValue &value : intendJson(sr).value("messages").toArray()) {
            const QJsonObject m = value.toObject();
            if (m.value("id").toString() == messageId)
                return int(m.value("transfers").toArray().size());
        }
        return -1;
    };
    for (int round = 0; round < 2; ++round) {
        // round 0 = first download; round 1 = repeat (allowed, no duplicate accounting).
        const IntendResp r = intendRequest(port, "GET", "/files/" + ticketId.toLatin1());
        QCOMPARE(r.status, 200);
        QCOMPARE(r.body, payload);
        QCOMPARE(r.headers.value("content-length").toLongLong(), qint64(payload.size()));
        // The server books the ticket download + transfer after streaming the
        // body, so the very next request can race the write; wait for it.
        if (round == 0)
            intendWaitFor([&]() { return transferCount() == 1; }, 3000);
        QCOMPARE(transferCount(), 1);
        if (round == 0) {
            const IntendResp sr = intendRequest(
                port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
            for (const QJsonValue &value : intendJson(sr).value("messages").toArray()) {
                const QJsonObject m = value.toObject();
                if (m.value("id").toString() != messageId)
                    continue;
                const QJsonObject t = m.value("transfers").toArray().at(0).toObject();
                QCOMPARE(t.value("direction").toString(), QStringLiteral("out"));
                QCOMPARE(t.value("name").toString(), srcName);
                QCOMPARE(qint64(t.value("size").toDouble()), qint64(payload.size()));
                QCOMPARE(t.value("sha256").toString(), QString::fromLatin1(expectedSha));
                QCOMPARE(QFileInfo(t.value("path").toString()).canonicalFilePath(),
                         QFileInfo(srcPath).canonicalFilePath());
                QCOMPARE(t.value("status").toString(), QStringLiteral("done"));
            }
        }
    }
    // Unknown ticket -> 404; expired -> 410.
    {
        const IntendResp r = intendRequest(port, "GET", "/files/0000000000000000");
        QCOMPARE(r.status, 404);
        QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("unknown_ticket"));
    }
    {
        const QString ticketsPath = QDir(fx.cfgDir).filePath(QStringLiteral("inten-tickets.json"));
        QFile file(ticketsPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        QJsonArray array = root.value(QStringLiteral("tickets")).toArray();
        for (int i = 0; i < array.size(); ++i) {
            QJsonObject tick = array.at(i).toObject();
            if (tick.value(QStringLiteral("id")).toString() == ticketId) {
                tick.insert(QStringLiteral("expiresAt"),
                            QDateTime::currentDateTimeUtc().addSecs(-3600).toString(Qt::ISODate));
                array[i] = tick;
            }
        }
        root.insert(QStringLiteral("tickets"), array);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        file.close();
        const IntendResp meta =
            intendRequest(port, "GET", "/files/" + ticketId.toLatin1() + "?meta=1");
        QCOMPARE(meta.status, 410);
        QCOMPARE(intendJson(meta).value("code").toString(), QStringLiteral("expired"));
        const IntendResp body = intendRequest(port, "GET", "/files/" + ticketId.toLatin1());
        QCOMPARE(body.status, 410);
    }
}

void TestCore::intendMessagesAndCourierParity()
{
    {
        IntendFixture fx;
        QVERIFY(fx.init(false, true));
        const quint16 port = fx.port;

        // Create a phone session (courier off -> no auto reply).
        const QJsonObject first = intendSendJson(
            port, "POST", "/messages",
            QJsonObject{{QStringLiteral("text"), QStringLiteral("你好")},
                        {QStringLiteral("phoneName"), QStringLiteral("测试手机")}});
        QVERIFY(first.value("ok").toBool());
        QCOMPARE(first.value("courier").toBool(), false);
        const QString sessionId = first.value("sessionId").toString();
        QVERIFY(AwayProtocol::isValidId(sessionId));
        QVERIFY(AwayProtocol::isValidId(first.value("messageId").toString()));

        // /sessions lists only phone-channel sessions, lightweight shape.
        {
            const IntendResp r = intendRequest(port, "GET", "/sessions");
            QCOMPARE(r.status, 200);
            const QJsonObject o = intendJson(r);
            QVERIFY(o.value("ok").toBool());
            const QJsonArray sessions = o.value("sessions").toArray();
            QCOMPARE(sessions.size(), 1);
            const QJsonObject s = sessions.at(0).toObject();
            QCOMPARE(s.value("id").toString(), sessionId);
            QCOMPARE(s.value("peerDeviceId").toString(), QStringLiteral("phone:owner"));
            QCOMPARE(s.value("peerName").toString(), QStringLiteral("测试手机"));
            QCOMPARE(s.value("channel").toString(), QStringLiteral("http"));
            QCOMPARE(s.value("lastText").toString(), QStringLiteral("你好"));
            QCOMPARE(s.value("messageCount").toInt(), 1);
            QCOMPARE(s.value("unreadCount").toInt(), 1);
            QVERIFY(!s.contains(QStringLiteral("messages")));
        }
        // /session messages shape + after cursor validation.
        {
            const IntendResp r =
                intendRequest(port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
            QCOMPARE(r.status, 200);
            const QJsonObject o = intendJson(r);
            QCOMPARE(o.value("total").toInt(), 1);
            const QJsonObject m = o.value("messages").toArray().at(0).toObject();
            QCOMPARE(m.value("sender").toString(), QStringLiteral("peer"));
            QCOMPARE(m.value("via").toString(), QStringLiteral("human"));
            QCOMPARE(m.value("status").toString(), QStringLiteral("delivered"));
            QCOMPARE(m.value("unread").toBool(), true);
            QCOMPARE(m.value("text").toString(), QStringLiteral("你好"));
            const IntendResp after = intendRequest(
                port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=1");
            QCOMPARE(intendJson(after).value("messages").toArray().size(), 0);
            QCOMPARE(intendJson(after).value("total").toInt(), 1);
            QCOMPARE(intendRequest(port, "GET",
                                   "/session?id=" + sessionId.toLatin1() + "&after=-1").status,
                     400);
            QCOMPARE(intendRequest(port, "GET",
                                   "/session?id=" + sessionId.toLatin1() + "&after=abc").status,
                     400);
            QCOMPARE(intendRequest(port, "GET", "/session?id=0000000000000000").status, 404);
        }
        // Append + msgId idempotency.
        {
            const QJsonObject second = intendSendJson(
                port, "POST", "/messages",
                QJsonObject{{QStringLiteral("sessionId"), sessionId},
                            {QStringLiteral("text"), QStringLiteral("第二条")}});
            QVERIFY(second.value("ok").toBool());
            QCOMPARE(second.value("sessionId").toString(), sessionId);

            const QString msgId = QStringLiteral("0123456789abcdef");
            const QJsonObject a = intendSendJson(
                port, "POST", "/messages",
                QJsonObject{{QStringLiteral("sessionId"), sessionId},
                            {QStringLiteral("text"), QStringLiteral("幂等")},
                            {QStringLiteral("msgId"), msgId}});
            QVERIFY(a.value("ok").toBool());
            QCOMPARE(a.value("messageId").toString(), msgId);
            const QJsonObject b = intendSendJson(
                port, "POST", "/messages",
                QJsonObject{{QStringLiteral("sessionId"), sessionId},
                            {QStringLiteral("text"), QStringLiteral("幂等")},
                            {QStringLiteral("msgId"), msgId}});
            QVERIFY(b.value("ok").toBool());
            QCOMPARE(b.value("messageId").toString(), msgId);
            QCOMPARE(b.value("duplicate").toBool(), true);
            QCOMPARE(b.value("courier").toBool(), false);
            const IntendResp r =
                intendRequest(port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
            QCOMPARE(intendJson(r).value("total").toInt(), 3);
        }
        // Validation errors.
        {
            QCOMPARE(intendSendJson(port, "POST", "/messages",
                                    QJsonObject{{QStringLiteral("text"), QStringLiteral("   ")}})
                         .value("code").toString(),
                     QStringLiteral("invalid_text"));
            QCOMPARE(intendSendJson(
                         port, "POST", "/messages",
                         QJsonObject{{QStringLiteral("text"), QString(8001, QLatin1Char('a'))}})
                         .value("code").toString(),
                     QStringLiteral("text_too_long"));
            QCOMPARE(intendSendJson(
                         port, "POST", "/messages",
                         QJsonObject{{QStringLiteral("sessionId"), sessionId},
                                     {QStringLiteral("text"), QStringLiteral("x")},
                                     {QStringLiteral("msgId"), QStringLiteral("xyz")}})
                         .value("code").toString(),
                     QStringLiteral("invalid_msgid"));
            const IntendResp unknown = intendRequest(
                port, "POST", "/messages",
                {{"Content-Type", "application/json"}},
                QJsonDocument(QJsonObject{{QStringLiteral("sessionId"),
                                           QStringLiteral("feedfacefeedface")},
                                          {QStringLiteral("text"), QStringLiteral("x")}})
                    .toJson(QJsonDocument::Compact));
            QCOMPARE(unknown.status, 404);
            // Invalid JSON body.
            const IntendResp badJson = intendRequest(
                port, "POST", "/messages", {{"Content-Type", "application/json"}},
                QByteArray("{not json"));
            QCOMPARE(badJson.status, 400);
            QCOMPARE(intendJson(badJson).value("code").toString(), QStringLiteral("invalid_json"));
        }
        // A PC peer session is invisible to the phone endpoints.
        {
            const QString pcSessionId = QStringLiteral("abcdef0123456789");
            // Seed a non-phone session via away.json under the shared file mutex.
            {
                AwayStore store(fx.cfgDir);
                QString warning;
                store.load(&warning);
                AwayChatSession session;
                session.id = pcSessionId;
                session.peerDeviceId = QStringLiteral("pc-peer-1");
                session.peerName = QStringLiteral("PC-B");
                session.createdAt = QStringLiteral("2027-01-02T00:00:00Z");
                session.updatedAt = session.createdAt;
                store.upsertSession(session);
                store.save();
            }
            QCOMPARE(intendRequest(port, "GET", "/session?id=" + pcSessionId.toLatin1()).status,
                     404);
            const QJsonObject posted = intendSendJson(
                port, "POST", "/messages",
                QJsonObject{{QStringLiteral("sessionId"), pcSessionId},
                            {QStringLiteral("text"), QStringLiteral("x")}});
            QCOMPARE(posted.value("ok").toBool(), false);
            QCOMPARE(posted.value("code").toString(), QStringLiteral("unknown_session"));
            QCOMPARE(intendJson(intendRequest(port, "GET", "/sessions"))
                         .value("sessions").toArray().size(),
                     1);
        }
        // Courier off: no courier reply appears for the human message.
        QTest::qWait(300);
        {
            const IntendResp r =
                intendRequest(port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
            for (const QJsonValue &value : intendJson(r).value("messages").toArray()) {
                QVERIFY(value.toObject().value("via").toString() != QStringLiteral("courier"));
            }
        }
        // Courier on + fake LLM: HTTP message triggers the same courier path.
        fx.setAwayEnabled(true);
        fx.away->setTestLlmTransport([](const QJsonObject &) -> AwayLlmResponse {
            AwayLlmResponse response;
            response.ok = true;
            response.httpStatus = 200;
            response.content = QStringLiteral("信使已收到");
            return response;
        });
        QTest::qWait(60);
        const QJsonObject third = intendSendJson(
            port, "POST", "/messages",
            QJsonObject{{QStringLiteral("sessionId"), sessionId},
                        {QStringLiteral("text"), QStringLiteral("帮我看看桌面")}});
        QVERIFY(third.value("ok").toBool());
        QCOMPARE(third.value("courier").toBool(), true);
        bool courierReplied = false;
        QString courierId;
        intendWaitFor(
            [&]() {
                const IntendResp r =
                    intendRequest(port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
                for (const QJsonValue &value : intendJson(r).value("messages").toArray()) {
                    const QJsonObject m = value.toObject();
                    if (m.value("via").toString() == QLatin1String("courier")) {
                        courierId = m.value("id").toString();
                        if (m.value("text").toString() == QStringLiteral("信使已收到")) {
                            courierReplied = true;
                            return true;
                        }
                    }
                }
                return false;
            },
            10000);
        QVERIFY2(courierReplied, "courier reply not stored");
        // via=courier never self-triggers another turn.
        QTest::qWait(400);
        {
            const IntendResp r =
                intendRequest(port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
            int courierCount = 0;
            int total = 0;
            for (const QJsonValue &value : intendJson(r).value("messages").toArray()) {
                ++total;
                if (value.toObject().value("via").toString() == QLatin1String("courier"))
                    ++courierCount;
            }
            QCOMPARE(courierCount, 1);
            QCOMPARE(total, 5); // 你好, 第二条, 幂等, 帮我看看桌面, courier
        }
        // Audit entries for messages exist.
        {
            int count = 0;
            for (const QJsonObject &line : fx.auditLines()) {
                if (line.value("op").toString() == QLatin1String("messages"))
                    ++count;
            }
            QVERIFY(count >= 4);
        }
    }

    // Paired phone satisfies the away.enabled "trusted device" precondition.
    {
        IntendFixture fx;
        QVERIFY(fx.init(false, true));
        fx.settings->setAwayApiUrl(QStringLiteral("http://127.0.0.1:9/v1/chat/completions"));
        fx.settings->setAwayModel(QStringLiteral("test-model"));
        QVERIFY(fx.away->saveApiKey(QStringLiteral("test-key")));

        // No nearby peers and no paired phone yet -> rejected.
        fx.away->setEnabled(true);
        QCOMPARE(fx.away->enabled(), false);
        QVERIFY(fx.away->error().contains(QStringLiteral("InTend")));

        // Enabled + lastPhoneSeen non-empty -> counts as a paired phone.
        IntendStore store(fx.cfgDir);
        QVERIFY(store.setEnabled(true));
        QVERIFY(store.recordPhoneSeen(QStringLiteral("手机A")));
        QVERIFY(store.hasPairedPhone());
        fx.away->setEnabled(true);
        QCOMPARE(fx.away->enabled(), true);
        QVERIFY(fx.away->error().isEmpty());
        fx.away->setEnabled(false);
    }
}

void TestCore::intendEventsTape()
{
    {
        IntendFixture fx;
        QVERIFY(fx.init(false, true));
        fx.setAwayEnabled(true);
        const quint16 port = fx.port;

        const QString srcPath = QDir(fx.root.path()).filePath(QStringLiteral("事件附件.txt"));
        QVERIFY(writeTestFile(srcPath, "tape-attach"));
        fx.away->setTestLlmTransport([srcPath](const QJsonObject &body) -> AwayLlmResponse {
            AwayLlmResponse response;
            response.ok = true;
            response.httpStatus = 200;
            bool hasToolResult = false;
            for (const QJsonValue &value : body.value(QStringLiteral("messages")).toArray()) {
                if (value.toObject().value(QStringLiteral("role")).toString()
                    == QLatin1String("tool"))
                    hasToolResult = true;
            }
            if (!hasToolResult) {
                QJsonObject args;
                args.insert(QStringLiteral("paths"), QJsonArray{srcPath});
                QJsonObject fn;
                fn.insert(QStringLiteral("name"), QStringLiteral("send_files"));
                fn.insert(QStringLiteral("arguments"),
                          QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
                QJsonObject call;
                call.insert(QStringLiteral("id"), QStringLiteral("call_tape_1"));
                call.insert(QStringLiteral("type"), QStringLiteral("function"));
                call.insert(QStringLiteral("function"), fn);
                response.toolCalls.append(call);
                return response;
            }
            // Slow final so the /events follower sees live events first.
            QThread::msleep(450);
            response.content = QStringLiteral("事件流完成");
            return response;
        });
        QTest::qWait(100);
        const QJsonObject posted = intendSendJson(
            port, "POST", "/messages",
            QJsonObject{{QStringLiteral("text"), QStringLiteral("把附件发我")},
                        {QStringLiteral("phoneName"), QStringLiteral("事件手机")}});
        QVERIFY(posted.value("ok").toBool());
        QCOMPARE(posted.value("courier").toBool(), true);
        const QString sessionId = posted.value("sessionId").toString();

        // Open /events and read incrementally: the first NDJSON line must
        // arrive before the slow final (no whole-stream buffering).
        QTcpSocket sock;
        sock.setProxy(QNetworkProxy::NoProxy);
        sock.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(sock.waitForConnected(3000));
        sock.write("GET /events?sessionId=" + sessionId.toLatin1()
                   + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
        sock.flush();
        QByteArray raw;
        qint64 firstLineMs = -1;
        QElapsedTimer timer;
        timer.start();
        QList<QJsonObject> events;
        QByteArray head;
        while (timer.elapsed() < 15000) {
            if (sock.bytesAvailable() > 0) {
                raw += sock.readAll();
                if (head.isEmpty()) {
                    const int sep = raw.indexOf("\r\n\r\n");
                    if (sep >= 0) {
                        head = raw.left(sep);
                        raw = raw.mid(sep + 4);
                    }
                }
                if (!head.isEmpty()) {
                    int nl;
                    while ((nl = raw.indexOf('\n')) >= 0) {
                        const QByteArray line = raw.left(nl).trimmed();
                        raw = raw.mid(nl + 1);
                        if (line.isEmpty())
                            continue;
                        const QJsonDocument doc = QJsonDocument::fromJson(line);
                        if (!doc.isObject())
                            continue;
                        if (firstLineMs < 0)
                            firstLineMs = timer.elapsed();
                        events.append(doc.object());
                    }
                }
                // Stop once the stream ended (done event observed).
                if (!events.isEmpty()
                    && events.last().value("type").toString() == QLatin1String("done"))
                    break;
            } else if (!sock.waitForReadyRead(150)
                       && sock.state() != QAbstractSocket::ConnectedState) {
                break;
            }
        }
        QVERIFY(!head.isEmpty());
        QVERIFY(head.contains("application/x-ndjson"));
        QVERIFY(head.contains("Connection: close"));
        QVERIFY2(firstLineMs >= 0 && firstLineMs < 400,
                 QByteArray::number(firstLineMs).constData());
        QVERIFY(events.size() >= 4);
        QCOMPARE(events.first().value("type").toString(), QStringLiteral("sessionId"));
        QCOMPARE(events.first().value("content").toString(), sessionId);
        QCOMPARE(events.last().value("type").toString(), QStringLiteral("done"));
        QVERIFY(events.last().value("content").isNull());
        int firstLive = -1;
        int messageIndex = -1;
        for (int i = 0; i < events.size(); ++i) {
            const QString type = events.at(i).value("type").toString();
            if (type == QLatin1String("live") && firstLive < 0)
                firstLive = i;
            if (type == QLatin1String("message") && messageIndex < 0)
                messageIndex = i;
        }
        QVERIFY2(firstLive >= 0, "no live event on tape");
        QVERIFY2(messageIndex > firstLive, "message event must follow live events");
        const QJsonObject messageEvent = events.at(messageIndex).value("content").toObject();
        QCOMPARE(messageEvent.value("via").toString(), QStringLiteral("courier"));
        QCOMPARE(messageEvent.value("text").toString(), QStringLiteral("事件流完成"));
        QCOMPARE(messageEvent.value("tickets").toArray().size(), 1);
        const QJsonObject liveEvent = events.at(firstLive).value("content").toObject();
        QVERIFY(liveEvent.contains(QStringLiteral("messageId")));
        QVERIFY(liveEvent.contains(QStringLiteral("text")));
        QVERIFY(liveEvent.contains(QStringLiteral("reasoning")));
        QVERIFY(liveEvent.contains(QStringLiteral("actions")));

        // Reconnect within the 60s grace: tape replays the same turn.
        {
            const IntendResp replay = intendRequest(
                port, "GET", "/events?sessionId=" + sessionId.toLatin1());
            QCOMPARE(replay.status, 200);
            const auto replayed = intendNdjson(replay.body);
            QVERIFY(replayed.size() >= 4);
            QCOMPARE(replayed.first().value("type").toString(), QStringLiteral("sessionId"));
            QCOMPARE(replayed.last().value("type").toString(), QStringLiteral("done"));
            int messageCount = 0;
            for (const QJsonObject &ev : replayed) {
                if (ev.value("type").toString() == QLatin1String("message"))
                    ++messageCount;
            }
            QCOMPARE(messageCount, 1);
        }
        // Unknown / missing sessionId -> JSON errors, not streams.
        {
            const IntendResp r = intendRequest(port, "GET", "/events?sessionId=0000000000000000");
            QCOMPARE(r.status, 404);
            QCOMPARE(intendJson(r).value("code").toString(), QStringLiteral("unknown_session"));
            const IntendResp missing = intendRequest(port, "GET", "/events");
            QCOMPARE(missing.status, 400);
        }
    }
    // Session without an active turn / tape: /events confirms and closes at once.
    {
        IntendFixture fx;
        QVERIFY(fx.init(false, true));
        const quint16 port = fx.port;
        const QJsonObject posted = intendSendJson(
            port, "POST", "/messages",
            QJsonObject{{QStringLiteral("text"), QStringLiteral("普通消息")}});
        QVERIFY(posted.value("ok").toBool());
        const QString sessionId = posted.value("sessionId").toString();
        const IntendResp r =
            intendRequest(port, "GET", "/events?sessionId=" + sessionId.toLatin1());
        QCOMPARE(r.status, 200);
        const auto events = intendNdjson(r.body);
        QCOMPARE(events.size(), 2);
        QCOMPARE(events.at(0).value("type").toString(), QStringLiteral("sessionId"));
        QCOMPARE(events.at(1).value("type").toString(), QStringLiteral("done"));
        // /session?after=N cursor only returns newer rows.
        const IntendResp single =
            intendRequest(port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=0");
        QCOMPARE(intendJson(single).value("messages").toArray().size(), 1);
        const IntendResp empty =
            intendRequest(port, "GET", "/session?id=" + sessionId.toLatin1() + "&after=1");
        QCOMPARE(intendJson(empty).value("messages").toArray().size(), 0);
        QCOMPARE(intendJson(empty).value("total").toInt(), 1);
    }
}

void TestCore::intendRequestsRelay()
{
    IntendFixture fx;
    QVERIFY(fx.init(false, true));
    const quint16 port = fx.port;

    // No API configured and no fake transport: plain forwarding path fails
    // fast with the existing "not trusted" error, streamed as status/result/done.
    {
        const IntendResp r = intendRequestPumped(
            port, "POST", "/requests",
            {{"Content-Type", "application/json"}},
            QJsonDocument(QJsonObject{{QStringLiteral("peer"), QStringLiteral("unknown-pc")},
                                      {QStringLiteral("text"), QStringLiteral("看看文件")}})
                .toJson(QJsonDocument::Compact));
        QCOMPARE(r.status, 200);
        const auto events = intendNdjson(r.body);
        QVERIFY(events.size() >= 3);
        QCOMPARE(events.first().value("type").toString(), QStringLiteral("status"));
        QCOMPARE(events.last().value("type").toString(), QStringLiteral("done"));
        bool sawResult = false;
        for (const QJsonObject &ev : events) {
            if (ev.value("type").toString() != QLatin1String("result"))
                continue;
            sawResult = true;
            const QJsonObject result = ev.value("content").toObject();
            QCOMPARE(result.value("ok").toBool(), false);
            QVERIFY(result.value("error").toString().contains(QStringLiteral("信任列表")));
            QVERIFY(result.contains(QStringLiteral("summary")));
            QVERIFY(result.contains(QStringLiteral("exchangeId")));
        }
        QVERIFY(sawResult);
    }

    // Validation errors.
    {
        auto post = [&](const QJsonObject &body) {
            return intendRequest(port, "POST", "/requests",
                                 {{"Content-Type", "application/json"}},
                                 QJsonDocument(body).toJson(QJsonDocument::Compact));
        };
        QCOMPARE(post(QJsonObject{{"peer", ""}, {"text", "x"}}).status, 400);
        QCOMPARE(post(QJsonObject{{"peer", "p"}, {"text", "  "}}).status, 400);
        QCOMPARE(post(QJsonObject{{"peer", QString(200, 'p')}, {"text", "x"}}).status, 400);
        const IntendResp bad = intendRequest(port, "POST", "/requests",
                                             {{"Content-Type", "application/json"}},
                                             QByteArray("{oops"));
        QCOMPARE(bad.status, 400);
    }

    // With a fake LLM: requester asks the (untrusted) peer via ask_peer; the
    // error surfaces in the result event. Slow tool call also lets a second
    // concurrent /requests hit 409 busy.
    std::atomic<bool> slow{false};
    std::atomic<int> askCalls{0};
    fx.away->setTestLlmTransport([&](const QJsonObject &body) -> AwayLlmResponse {
        AwayLlmResponse response;
        response.ok = true;
        response.httpStatus = 200;
        bool askPeerTool = false;
        for (const QJsonValue &value : body.value(QStringLiteral("tools")).toArray()) {
            if (value.toObject().value(QStringLiteral("function")).toObject()
                    .value(QStringLiteral("name")).toString()
                == QLatin1String("ask_peer"))
                askPeerTool = true;
        }
        bool hasToolResult = false;
        for (const QJsonValue &value : body.value(QStringLiteral("messages")).toArray()) {
            if (value.toObject().value(QStringLiteral("role")).toString() == QLatin1String("tool"))
                hasToolResult = true;
        }
        if (askPeerTool && !hasToolResult) {
            if (slow.load())
                QThread::msleep(900);
            QJsonObject args;
            args.insert(QStringLiteral("peer"), QString());
            args.insert(QStringLiteral("text"), QStringLiteral("帮我看看文件"));
            QJsonObject fn;
            fn.insert(QStringLiteral("name"), QStringLiteral("ask_peer"));
            fn.insert(QStringLiteral("arguments"),
                      QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)));
            QJsonObject call;
            call.insert(QStringLiteral("id"),
                        QStringLiteral("call_ask_%1").arg(++askCalls));
            call.insert(QStringLiteral("type"), QStringLiteral("function"));
            call.insert(QStringLiteral("function"), fn);
            response.toolCalls.append(call);
        } else {
            response.content = QStringLiteral("已转告对方");
        }
        return response;
    });
    QTest::qWait(60);

    {
        const IntendResp r = intendRequestPumped(
            port, "POST", "/requests",
            {{"Content-Type", "application/json"}},
            QJsonDocument(QJsonObject{{QStringLiteral("peer"), QStringLiteral("另一台PC")},
                                      {QStringLiteral("text"), QStringLiteral("查看桌面")}})
                .toJson(QJsonDocument::Compact));
        QCOMPARE(r.status, 200);
        const auto events = intendNdjson(r.body);
        bool sawResult = false;
        for (const QJsonObject &ev : events) {
            if (ev.value("type").toString() != QLatin1String("result"))
                continue;
            sawResult = true;
            const QJsonObject result = ev.value("content").toObject();
            QCOMPARE(result.value("ok").toBool(), false);
            QVERIFY(result.value("error").toString().contains(QStringLiteral("信任列表")));
        }
        QVERIFY(sawResult);
        QVERIFY(askCalls.load() >= 1);
    }

    // busy -> 409 JSON (no stream).
    {
        slow.store(true);
        IntendResp firstResp;
        std::atomic<bool> done{false};
        std::thread first([&]() {
            firstResp = intendRequest(
                port, "POST", "/requests",
                {{"Content-Type", "application/json"}},
                QJsonDocument(QJsonObject{{QStringLiteral("peer"), QStringLiteral("另一台PC")},
                                          {QStringLiteral("text"), QStringLiteral("慢请求")}})
                    .toJson(QJsonDocument::Compact),
                20000);
            done.store(true);
        });
        QTest::qWait(220);
        const IntendResp busy = intendRequest(
            port, "POST", "/requests",
            {{"Content-Type", "application/json"}},
            QJsonDocument(QJsonObject{{QStringLiteral("peer"), QStringLiteral("另一台PC")},
                                      {QStringLiteral("text"), QStringLiteral("第二个请求")}})
                .toJson(QJsonDocument::Compact));
        QCOMPARE(busy.status, 409);
        QCOMPARE(intendJson(busy).value("code").toString(), QStringLiteral("busy"));
        QVERIFY(!intendJson(busy).value("ok").toBool(true));
        QElapsedTimer timer;
        timer.start();
        while (!done.load() && timer.elapsed() < 15000)
            QTest::qWait(40);
        first.join();
        QCOMPARE(firstResp.status, 200);
        const auto events = intendNdjson(firstResp.body);
        QVERIFY(events.size() >= 3);
        QCOMPARE(events.last().value("type").toString(), QStringLiteral("done"));
    }
    // After completion the relay accepts another request.
    {
        slow.store(false);
        const IntendResp r = intendRequestPumped(
            port, "POST", "/requests",
            {{"Content-Type", "application/json"}},
            QJsonDocument(QJsonObject{{QStringLiteral("peer"), QStringLiteral("另一台PC")},
                                      {QStringLiteral("text"), QStringLiteral("恢复后")}})
                .toJson(QJsonDocument::Compact));
        QCOMPARE(r.status, 200);
    }
    // Audit entries for requests.
    {
        int count = 0;
        for (const QJsonObject &line : fx.auditLines()) {
            if (line.value("op").toString() == QLatin1String("requests"))
                ++count;
        }
        QVERIFY(count >= 3);
    }
}

void TestCore::intendSessionManage()
{
    IntendFixture fx;
    QVERIFY(fx.init(false, true));
    const quint16 port = fx.port;

    // Seed two phone sessions (courier off -> no auto reply).
    const QJsonObject first = intendSendJson(
        port, "POST", "/messages",
        QJsonObject{{QStringLiteral("text"), QStringLiteral("第一条")},
                    {QStringLiteral("phoneName"), QStringLiteral("我的手机")}});
    QVERIFY(first.value("ok").toBool());
    const QString sid1 = first.value("sessionId").toString();
    const QJsonObject second = intendSendJson(
        port, "POST", "/messages",
        QJsonObject{{QStringLiteral("text"), QStringLiteral("另一个会话")},
                    {QStringLiteral("phoneName"), QStringLiteral("我的手机")}});
    QVERIFY(second.value("ok").toBool());
    const QString sid2 = second.value("sessionId").toString();
    QVERIFY(!sid1.isEmpty());
    QVERIFY(sid1 != sid2);
    QTest::qWait(80); // let queued emitChatUpdated refresh Away.sessions

    auto findSessionJson = [&](const QString &id) -> QJsonObject {
        const IntendResp r = intendRequest(port, "GET", "/sessions");
        for (const QJsonValue &v : intendJson(r).value("sessions").toArray()) {
            if (v.toObject().value("id").toString() == id)
                return v.toObject();
        }
        return {};
    };
    auto postJson = [&](const char *path, const QJsonObject &body) {
        return intendRequest(port, "POST", path, {{"Content-Type", "application/json"}},
                             QJsonDocument(body).toJson(QJsonDocument::Compact));
    };

    // /sessions exposes favorite/title defaults; QML map matches.
    {
        const QJsonObject s = findSessionJson(sid1);
        QVERIFY(!s.isEmpty());
        QCOMPARE(s.value("favorite").toBool(), false);
        QCOMPARE(s.value("title").toString(), QString());
        bool saw = false;
        for (const QVariant &v : fx.away->sessions()) {
            const QVariantMap m = v.toMap();
            if (m.value("id").toString() != sid1)
                continue;
            saw = true;
            QCOMPARE(m.value("favorite").toBool(), false);
            QCOMPARE(m.value("title").toString(), QString());
        }
        QVERIFY(saw);
    }

    const QString updatedBefore = findSessionJson(sid1).value("updatedAt").toString();

    // favorite true/false, idempotent, never touches updatedAt.
    {
        const IntendResp r =
            postJson("/session/favorite", QJsonObject{{"id", sid1}, {"favorite", true}});
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("id").toString(), sid1);
        QCOMPARE(o.value("favorite").toBool(), true);
        QCOMPARE(findSessionJson(sid1).value("favorite").toBool(), true);
        QCOMPARE(findSessionJson(sid1).value("updatedAt").toString(), updatedBefore);

        const IntendResp again =
            postJson("/session/favorite", QJsonObject{{"id", sid1}, {"favorite", true}});
        QCOMPARE(again.status, 200);
        QCOMPARE(intendJson(again).value("favorite").toBool(), true);

        const IntendResp off =
            postJson("/session/favorite", QJsonObject{{"id", sid1}, {"favorite", false}});
        QCOMPARE(off.status, 200);
        QCOMPARE(intendJson(off).value("favorite").toBool(), false);
        QCOMPARE(findSessionJson(sid1).value("favorite").toBool(), false);

        const IntendResp badValue = postJson(
            "/session/favorite",
            QJsonObject{{"id", sid1}, {"favorite", QStringLiteral("yes")}});
        QCOMPARE(badValue.status, 400);
        QCOMPARE(intendJson(badValue).value("code").toString(),
                 QStringLiteral("invalid_favorite"));
        QCOMPARE(postJson("/session/favorite", QJsonObject{{"favorite", true}}).status, 400);
        const IntendResp missingFavorite =
            postJson("/session/favorite", QJsonObject{{"id", sid1}});
        QCOMPARE(missingFavorite.status, 400);
        QCOMPARE(intendJson(missingFavorite).value("code").toString(),
                 QStringLiteral("invalid_favorite"));
        const IntendResp unknown = postJson(
            "/session/favorite",
            QJsonObject{{"id", QStringLiteral("0000000000000000")}, {"favorite", true}});
        QCOMPARE(unknown.status, 404);
        QCOMPARE(intendJson(unknown).value("code").toString(),
                 QStringLiteral("unknown_session"));
        const IntendResp badJson = intendRequest(
            port, "POST", "/session/favorite", {{"Content-Type", "application/json"}},
            QByteArray("not-json"));
        QCOMPARE(badJson.status, 400);
        QCOMPARE(intendJson(badJson).value("code").toString(),
                 QStringLiteral("invalid_session"));
        QCOMPARE(intendRequest(port, "GET", "/session/favorite").status, 405);
        QCOMPARE(intendRequest(port, "GET", "/session/rename").status, 405);
        QCOMPARE(intendRequest(port, "GET", "/session/delete").status, 405);
    }

    // rename: trims, truncates at 64, empty clears, never touches updatedAt.
    {
        const IntendResp r = postJson(
            "/session/rename",
            QJsonObject{{"id", sid1}, {"title", QStringLiteral("  工作群  ")}});
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("id").toString(), sid1);
        QCOMPARE(o.value("title").toString(), QStringLiteral("工作群"));
        QCOMPARE(findSessionJson(sid1).value("title").toString(), QStringLiteral("工作群"));
        QCOMPARE(findSessionJson(sid1).value("updatedAt").toString(), updatedBefore);

        const QString longTitle = QStringLiteral("长").repeated(90);
        const IntendResp trunc =
            postJson("/session/rename", QJsonObject{{"id", sid1}, {"title", longTitle}});
        QCOMPARE(trunc.status, 200);
        QCOMPARE(intendJson(trunc).value("title").toString().size(), 64);
        QCOMPARE(findSessionJson(sid1).value("title").toString().size(), 64);

        const IntendResp cleared = postJson(
            "/session/rename",
            QJsonObject{{"id", sid1}, {"title", QStringLiteral("   ")}});
        QCOMPARE(cleared.status, 200);
        QCOMPARE(intendJson(cleared).value("title").toString(), QString());
        QCOMPARE(findSessionJson(sid1).value("title").toString(), QString());

        const IntendResp missingTitle =
            postJson("/session/rename", QJsonObject{{"id", sid1}});
        QCOMPARE(missingTitle.status, 400);
        QCOMPARE(intendJson(missingTitle).value("code").toString(),
                 QStringLiteral("invalid_title"));
        const IntendResp unknown = postJson(
            "/session/rename",
            QJsonObject{{"id", QStringLiteral("0000000000000000")},
                        {"title", QStringLiteral("x")}});
        QCOMPARE(unknown.status, 404);
        QCOMPARE(intendJson(unknown).value("code").toString(),
                 QStringLiteral("unknown_session"));
    }

    // Persistence in away.json + PC-side invokables share the same fields.
    {
        QCOMPARE(postJson("/session/favorite", QJsonObject{{"id", sid2}, {"favorite", true}})
                     .status,
                 200);
        QCOMPARE(postJson("/session/rename",
                          QJsonObject{{"id", sid2}, {"title", QStringLiteral("待办")}})
                     .status,
                 200);
        AwayStore store(fx.cfgDir);
        QString warning;
        store.load(&warning);
        const AwayChatSession *persisted = store.findSession(sid2);
        QVERIFY(persisted);
        QCOMPARE(persisted->favorite, true);
        QCOMPARE(persisted->title, QStringLiteral("待办"));

        QVERIFY(fx.away->setSessionFavorite(sid1, true));
        QVERIFY(fx.away->renameSession(sid1, QStringLiteral("  PC 改名  ")));
        bool saw = false;
        for (const QVariant &v : fx.away->sessions()) {
            const QVariantMap m = v.toMap();
            if (m.value("id").toString() != sid1)
                continue;
            saw = true;
            QCOMPARE(m.value("favorite").toBool(), true);
            QCOMPARE(m.value("title").toString(), QStringLiteral("PC 改名"));
        }
        QVERIFY(saw);
    }

    // delete: gone from /sessions and /session; second delete -> 404.
    {
        const IntendResp del = postJson("/session/delete", QJsonObject{{"id", sid1}});
        QCOMPARE(del.status, 200);
        QVERIFY(intendJson(del).value("ok").toBool());
        QCOMPARE(intendJson(del).value("id").toString(), sid1);
        QVERIFY(findSessionJson(sid1).isEmpty());
        QCOMPARE(intendRequest(port, "GET", "/session?id=" + sid1.toLatin1() + "&after=0").status,
                 404);
        QCOMPARE(findSessionJson(sid2).value("id").toString(), sid2);
        const IntendResp again = postJson("/session/delete", QJsonObject{{"id", sid1}});
        QCOMPARE(again.status, 404);
        QCOMPARE(intendJson(again).value("code").toString(), QStringLiteral("unknown_session"));
        QCOMPARE(postJson("/session/delete", QJsonObject{}).status, 400);
        // PC invokable delete.
        QVERIFY(fx.away->deleteSession(sid2));
        for (const QVariant &v : fx.away->sessions())
            QVERIFY(v.toMap().value("id").toString() != sid2);
    }

    // Audit entries for all three operations.
    {
        bool sawFavorite = false;
        bool sawRename = false;
        bool sawDelete = false;
        for (const QJsonObject &line : fx.auditLines()) {
            const QString op = line.value("op").toString();
            if (op == QLatin1String("session_favorite"))
                sawFavorite = true;
            else if (op == QLatin1String("session_rename"))
                sawRename = true;
            else if (op == QLatin1String("session_delete"))
                sawDelete = true;
        }
        QVERIFY(sawFavorite);
        QVERIFY(sawRename);
        QVERIFY(sawDelete);
    }
}

void TestCore::intendFsList()
{
    IntendFixture fx;
    QVERIFY(fx.init(false, true));
    const quint16 port = fx.port;

    // Root: drive letter list.
    {
        const IntendResp r = intendRequest(port, "GET", "/fs");
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("path").toString(), QString());
        const QJsonArray entries = o.value("entries").toArray();
        QVERIFY(!entries.isEmpty());
        bool sawC = false;
        for (const QJsonValue &v : entries) {
            const QJsonObject e = v.toObject();
            QCOMPARE(e.value("dir").toBool(), true);
            const QString p = e.value("path").toString();
            QCOMPARE(e.value("name").toString(), p);
            QVERIFY(p.endsWith(QStringLiteral(":\\")));
            if (p.compare(QStringLiteral("C:\\"), Qt::CaseInsensitive) == 0)
                sawC = true;
        }
        QVERIFY(sawC);
    }

    // Temp tree: CJK dir + files, nested file.
    const QString base = QDir(fx.root.path()).filePath(QStringLiteral("fs树"));
    QVERIFY(QDir().mkpath(base + QStringLiteral("/子目录")));
    QVERIFY(writeTestFile(base + QStringLiteral("/a.txt"), QByteArray("hello")));
    QVERIFY(writeTestFile(base + QStringLiteral("/报表.xlsx"), QByteArray(10, 'x')));
    QVERIFY(writeTestFile(base + QStringLiteral("/子目录/inner.md"), QByteArray("md")));
    const QString normBase = QDir::toNativeSeparators(QFileInfo(base).absoluteFilePath());
    const QString normSub = QDir::toNativeSeparators(
        QFileInfo(base + QStringLiteral("/子目录")).absoluteFilePath());
    auto fsGet = [&](const QString &path) {
        const QByteArray target =
            path.isEmpty() ? QByteArrayLiteral("/fs")
                           : QByteArrayLiteral("/fs?path=") + QUrl::toPercentEncoding(path);
        return intendRequest(port, "GET", target);
    };

    // Directory listing: dirs first, files after, case-insensitive names, sizes.
    {
        const IntendResp r = fsGet(normBase + QStringLiteral("\\")); // trailing slash normalized
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("path").toString(), normBase);
        QCOMPARE(o.value("truncated").toBool(), false);
        const QJsonArray entries = o.value("entries").toArray();
        QCOMPARE(entries.size(), 3);
        const QJsonObject d0 = entries.at(0).toObject();
        QCOMPARE(d0.value("name").toString(), QStringLiteral("子目录"));
        QCOMPARE(d0.value("dir").toBool(), true);
        QCOMPARE(d0.value("path").toString(), normSub);
        QVERIFY(!d0.contains(QStringLiteral("size")));
        const QJsonObject f1 = entries.at(1).toObject();
        QCOMPARE(f1.value("name").toString(), QStringLiteral("a.txt"));
        QCOMPARE(f1.value("dir").toBool(), false);
        QCOMPARE(qint64(f1.value("size").toDouble()), qint64(5));
        QCOMPARE(f1.value("path").toString(),
                 QDir::toNativeSeparators(QFileInfo(base + QStringLiteral("/a.txt"))
                                              .absoluteFilePath()));
        const QJsonObject f2 = entries.at(2).toObject();
        QCOMPARE(f2.value("name").toString(), QStringLiteral("报表.xlsx"));
        QCOMPARE(qint64(f2.value("size").toDouble()), qint64(10));
    }

    // Nested directory listing.
    {
        const IntendResp r = fsGet(normSub);
        QCOMPARE(r.status, 200);
        const QJsonArray entries = intendJson(r).value("entries").toArray();
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.at(0).toObject().value("name").toString(),
                 QStringLiteral("inner.md"));
        QCOMPARE(qint64(entries.at(0).toObject().value("size").toDouble()), qint64(2));
    }

    // Errors: 404 for missing / non-directory, 400 for malformed paths, 405.
    {
        const IntendResp missing = fsGet(normBase + QStringLiteral("\\不存在"));
        QCOMPARE(missing.status, 404);
        QCOMPARE(intendJson(missing).value("code").toString(), QStringLiteral("not_found"));
        const IntendResp fileAsDir = fsGet(normBase + QStringLiteral("\\a.txt"));
        QCOMPARE(fileAsDir.status, 404);
        QCOMPARE(intendJson(fileAsDir).value("code").toString(),
                 QStringLiteral("not_found"));
        const QStringList badPaths{QStringLiteral("relative\\dir"), QStringLiteral("?"),
                                   QStringLiteral("C:relative")};
        for (const QString &bad : badPaths) {
            const IntendResp r = fsGet(bad);
            QCOMPARE(r.status, 400);
            QCOMPARE(intendJson(r).value("code").toString(),
                     QStringLiteral("invalid_path"));
        }
        QCOMPARE(intendRequest(port, "POST", "/fs").status, 405);
    }

    // @desktop alias resolves the Windows Desktop folder (default PC root).
    {
        const IntendResp r = fsGet(QStringLiteral("@desktop"));
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        const QString resolved = o.value("path").toString();
        QVERIFY(QFileInfo(resolved).isAbsolute());
        QString expected = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
        if (expected.trimmed().isEmpty())
            expected = QDir::home().filePath(QStringLiteral("Desktop"));
        QCOMPARE(QFileInfo(resolved).canonicalFilePath(),
                 QFileInfo(expected).canonicalFilePath());
        QVERIFY(o.value("entries").isArray());
        QVERIFY(o.contains(QStringLiteral("truncated")));
    }

    // >500 entries: capped at 500 with truncated=true.
    {
        const QString many = QDir(fx.root.path()).filePath(QStringLiteral("many"));
        QVERIFY(QDir().mkpath(many));
        for (int i = 0; i < 505; ++i) {
            QVERIFY(writeTestFile(
                many + QStringLiteral("/f%1.txt").arg(i, 3, 10, QLatin1Char('0')),
                QByteArray("x")));
        }
        const IntendResp r =
            fsGet(QDir::toNativeSeparators(QFileInfo(many).absoluteFilePath()));
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QCOMPARE(o.value("truncated").toBool(), true);
        QCOMPARE(o.value("entries").toArray().size(), 500);
    }

    // Audit recorded.
    {
        bool saw = false;
        for (const QJsonObject &line : fx.auditLines()) {
            if (line.value("op").toString() == QLatin1String("fs_list")
                && line.value("status").toString() == QLatin1String("ok"))
                saw = true;
        }
        QVERIFY(saw);
    }
}

void TestCore::intendLockBridge()
{
    // No LockService wired (CLI probe / legacy fixtures): every /lock* route
    // degrades to 500 unavailable instead of crashing.
    {
        IntendFixture fx;
        QVERIFY(fx.init(false, false));
        const IntendResp state = intendRequest(fx.port, "GET", "/lock/state");
        QCOMPARE(state.status, 500);
        QCOMPARE(intendJson(state).value("code").toString(), QStringLiteral("unavailable"));
        const IntendResp lockNowResp = intendRequest(
            fx.port, "POST", "/lock", {{"Content-Type", "application/json"}}, "{}");
        QCOMPARE(lockNowResp.status, 500);
        QCOMPARE(intendJson(lockNowResp).value("code").toString(),
                 QStringLiteral("unavailable"));
    }

    IntendFixture fx;
    QVERIFY(fx.init(false, false, true, true));
    const quint16 port = fx.port;
    LockService &lock = *fx.lock;
    const QString mainPin = QStringLiteral("Ab3dE9");
    const QString wrongPin = QStringLiteral("Wp2Lm7");
    const QString ownPin = QStringLiteral("Zx9Qw4");

    // The handlers hop to the lock's (GUI) thread with a blocking queued
    // invocation, so requests must run on a worker thread while the test
    // thread keeps pumping its event loop.
    auto getState = [&]() { return intendRequestPumped(port, "GET", "/lock/state"); };
    auto post = [&](const char *path, const QJsonObject &body) {
        return intendRequestPumped(port, "POST", path,
                                   {{"Content-Type", "application/json"}},
                                   QJsonDocument(body).toJson(QJsonDocument::Compact));
    };
    auto rawPost = [&](const char *path, const QByteArray &raw) {
        return intendRequestPumped(port, "POST", path,
                                   {{"Content-Type", "application/json"}}, raw);
    };
    auto readLockJson = [&]() -> QJsonObject {
        QFile file(QDir(fx.cfgDir).filePath(QStringLiteral("lock.json")));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QJsonDocument::fromJson(file.readAll()).object();
    };
    auto diskRule = [&](const QString &id) -> QJsonObject {
        for (const QJsonValue &value : readLockJson().value("rules").toArray()) {
            if (value.toObject().value("id").toString() == id)
                return value.toObject();
        }
        return {};
    };
    const QStringList stateRuleKeys{QStringLiteral("enabled"), QStringLiteral("hasFace"),
                                    QStringLiteral("hasOwnPin"), QStringLiteral("id"),
                                    QStringLiteral("kind"), QStringLiteral("match"),
                                    QStringLiteral("name")};
    const QStringList stateFaceKeys{QStringLiteral("cameraAvailable"), QStringLiteral("enabled"),
                                    QStringLiteral("mainEnrolled"), QStringLiteral("modelReady")};

    // Unconfigured: configured=false, default Taskmgr rule still listed with
    // exactly the seven public fields; /lock is a no-op (locked=false).
    {
        const IntendResp r = getState();
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("configured").toBool(), false);
        const QJsonArray rules = o.value("rules").toArray();
        QVERIFY(!rules.isEmpty());
        for (const QJsonValue &value : rules)
            QCOMPARE(value.toObject().keys(), stateRuleKeys);
        const QJsonObject face = o.value("face").toObject();
        QCOMPARE(face.keys(), stateFaceKeys);
        QCOMPARE(face.value("enabled").toBool(), lock.faceEnabled());
        QCOMPARE(face.value("mainEnrolled").toBool(), false);
        QCOMPARE(face.value("cameraAvailable").toBool(), lock.faceCameraAvailable());
        QCOMPARE(face.value("modelReady").toBool(), lock.faceModelReady());
        const IntendResp lockResp = post("/lock", QJsonObject{});
        QCOMPARE(lockResp.status, 200);
        const QJsonObject lockO = intendJson(lockResp);
        QVERIFY(lockO.value("ok").toBool());
        QCOMPARE(lockO.value("locked").toBool(), false);
        QVERIFY(!lock.idleLockVisible());
    }

    // Configure master PIN + two rules (one disabled, neither has its own PIN).
    QVERIFY(lock.completeSetup(mainPin, mainPin, LockService::matrixQuestion(),
                               QStringLiteral("9/4")));
    QVERIFY(lock.addRule(QStringLiteral("exe"),
                         QStringLiteral("C:\\Windows\\System32\\notepad.exe"),
                         QStringLiteral("记事本")));
    QVERIFY(lock.addRule(QStringLiteral("package"), QStringLiteral("Contoso.App_123!App"),
                         QStringLiteral("商店应用")));
    QString ruleA;
    QString ruleB;
    for (const QVariant &value : lock.rules()) {
        const QVariantMap map = value.toMap();
        if (map.value(QStringLiteral("match")).toString().contains(
                QStringLiteral("notepad.exe"), Qt::CaseInsensitive))
            ruleA = map.value(QStringLiteral("id")).toString();
        else if (map.value(QStringLiteral("kind")).toString() == QLatin1String("package"))
            ruleB = map.value(QStringLiteral("id")).toString();
    }
    QVERIFY(!ruleA.isEmpty());
    QVERIFY(!ruleB.isEmpty());
    QVERIFY(lock.setRuleEnabled(ruleB, false));

    // GET /lock/state: configured=true, rules in LockService order with only
    // the seven public fields plus the face block (no pin/hash/blob/template
    // or derived face* leak).
    {
        const IntendResp r = getState();
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("configured").toBool(), true);
        const QJsonObject face = o.value("face").toObject();
        QCOMPARE(face.keys(), stateFaceKeys);
        QCOMPARE(face.value("enabled").toBool(), true);
        QCOMPARE(face.value("mainEnrolled").toBool(), false);
        QCOMPARE(face.value("cameraAvailable").toBool(), lock.faceCameraAvailable());
        QCOMPARE(face.value("modelReady").toBool(), lock.faceModelReady());
        const QJsonArray rules = o.value("rules").toArray();
        QCOMPARE(rules.size(), 3); // default Taskmgr + 记事本 + 商店应用
        bool sawA = false;
        bool sawB = false;
        for (const QJsonValue &value : rules) {
            const QJsonObject rule = value.toObject();
            QCOMPARE(rule.keys(), stateRuleKeys);
            const QString id = rule.value(QStringLiteral("id")).toString();
            if (id == ruleA) {
                sawA = true;
                QCOMPARE(rule.value(QStringLiteral("kind")).toString(), QStringLiteral("exe"));
                QVERIFY(rule.value(QStringLiteral("match")).toString().endsWith(
                    QStringLiteral("notepad.exe"), Qt::CaseInsensitive));
                QCOMPARE(rule.value(QStringLiteral("name")).toString(),
                         QStringLiteral("记事本"));
                QCOMPARE(rule.value(QStringLiteral("enabled")).toBool(), true);
                QCOMPARE(rule.value(QStringLiteral("hasOwnPin")).toBool(), false);
                QCOMPARE(rule.value(QStringLiteral("hasFace")).toBool(), false);
            } else if (id == ruleB) {
                sawB = true;
                QCOMPARE(rule.value(QStringLiteral("kind")).toString(),
                         QStringLiteral("package"));
                QCOMPARE(rule.value(QStringLiteral("match")).toString(),
                         QStringLiteral("Contoso.App_123!App"));
                QCOMPARE(rule.value(QStringLiteral("name")).toString(),
                         QStringLiteral("商店应用"));
                QCOMPARE(rule.value(QStringLiteral("enabled")).toBool(), false);
                QCOMPARE(rule.value(QStringLiteral("hasOwnPin")).toBool(), false);
                QCOMPARE(rule.value(QStringLiteral("hasFace")).toBool(), false);
            }
        }
        QVERIFY(sawA);
        QVERIFY(sawB);
        QVERIFY(!r.body.contains("\"pin\""));
        QVERIFY(!r.body.contains("blob"));
        QVERIFY(!r.body.contains("templates"));
        QVERIFY(!r.body.contains("faceUsable"));
        QVERIFY(!r.body.contains("faceInherited"));
        QVERIFY(!r.body.contains("salt"));
        QVERIFY(!r.body.contains("hash"));
    }

    // Wrong methods -> 405 method_not_allowed.
    QCOMPARE(intendRequestPumped(port, "POST", "/lock/state",
                                 {{"Content-Type", "application/json"}}, "{}")
                 .status,
             405);
    QCOMPARE(intendRequestPumped(port, "GET", "/lock").status, 405);
    QCOMPARE(intendRequestPumped(port, "GET", "/lock/rule/enabled").status, 405);
    QCOMPARE(intendRequestPumped(port, "GET", "/lock/rule/pin").status, 405);
    QCOMPARE(intendRequestPumped(port, "GET", "/lock/rule/delete").status, 405);
    QCOMPARE(intendRequestPumped(port, "GET", "/lock/face/enabled").status, 405);
    QCOMPARE(intendRequestPumped(port, "GET", "/lock/face/delete").status, 405);

    // POST /lock: configured -> enters the idle lock screen, locked=true.
    {
        const IntendResp r = post("/lock", QJsonObject{});
        QCOMPARE(r.status, 200);
        const QJsonObject o = intendJson(r);
        QVERIFY(o.value("ok").toBool());
        QCOMPARE(o.value("locked").toBool(), true);
        QVERIFY(lock.idleLockVisible());
        lock.hideIdleLock();
        QVERIFY(!lock.idleLockVisible());
        // Empty body is accepted too (request body is ignored).
        const IntendResp empty = intendRequestPumped(port, "POST", "/lock");
        QCOMPARE(empty.status, 200);
        QCOMPARE(intendJson(empty).value("locked").toBool(), true);
        lock.hideIdleLock();
    }

    // POST /lock/rule/enabled: enabling needs no PIN at all; disabling needs
    // the master PIN; unknown rules 404 before PIN verification.
    {
        const IntendResp missingId = post("/lock/rule/enabled", QJsonObject{});
        QCOMPARE(missingId.status, 400);
        QCOMPARE(intendJson(missingId).value("code").toString(), QStringLiteral("invalid_rule"));
        QCOMPARE(intendJson(post("/lock/rule/enabled",
                                 QJsonObject{{"id", 7}, {"enabled", true}}))
                     .value("code").toString(),
                 QStringLiteral("invalid_rule"));
        QCOMPARE(intendJson(post("/lock/rule/enabled",
                                 QJsonObject{{"id", ruleA}, {"enabled", QStringLiteral("true")}}))
                     .value("code").toString(),
                 QStringLiteral("invalid_rule"));
        const IntendResp badJson = rawPost("/lock/rule/enabled", "not-json");
        QCOMPARE(badJson.status, 400);
        QCOMPARE(intendJson(badJson).value("code").toString(), QStringLiteral("invalid_json"));

        const IntendResp unknown = post(
            "/lock/rule/enabled",
            QJsonObject{{"id", QStringLiteral("0000000000000000")},
                        {"enabled", false},
                        {"pin", mainPin}});
        QCOMPARE(unknown.status, 404);
        QCOMPARE(intendJson(unknown).value("code").toString(), QStringLiteral("unknown_rule"));
        QCOMPARE(intendJson(unknown).value("error").toString(), QStringLiteral("规则不存在"));

        // Disabling without a PIN is rejected before any LockService call.
        const IntendResp noPin =
            post("/lock/rule/enabled", QJsonObject{{"id", ruleA}, {"enabled", false}});
        QCOMPARE(noPin.status, 400);
        QCOMPARE(intendJson(noPin).value("code").toString(), QStringLiteral("invalid_pin"));
        QCOMPARE(diskRule(ruleA).value(QStringLiteral("enabled")).toBool(), true);

        // Wrong master PIN -> 403 bad_pin with LockService's own message.
        const IntendResp bad =
            post("/lock/rule/enabled",
                 QJsonObject{{"id", ruleA}, {"enabled", false}, {"pin", wrongPin}});
        QCOMPARE(bad.status, 403);
        const QJsonObject badO = intendJson(bad);
        QCOMPARE(badO.value("code").toString(), QStringLiteral("bad_pin"));
        QVERIFY(badO.value("error").toString().contains(QStringLiteral("PIN")));
        QCOMPARE(diskRule(ruleA).value(QStringLiteral("enabled")).toBool(), true);

        // Correct master PIN -> disabled, persisted in lock.json.
        const IntendResp off =
            post("/lock/rule/enabled",
                 QJsonObject{{"id", ruleA}, {"enabled", false}, {"pin", mainPin}});
        QCOMPARE(off.status, 200);
        const QJsonObject offO = intendJson(off);
        QVERIFY(offO.value("ok").toBool());
        QCOMPARE(offO.value("id").toString(), ruleA);
        QCOMPARE(offO.value("enabled").toBool(), false);
        QVERIFY(!offO.contains(QStringLiteral("pin")));
        QCOMPARE(diskRule(ruleA).value(QStringLiteral("enabled")).toBool(), false);

        // Enabling requires no PIN (and ignores any pin sent).
        const IntendResp on =
            post("/lock/rule/enabled", QJsonObject{{"id", ruleA}, {"enabled", true}});
        QCOMPARE(on.status, 200);
        QCOMPARE(intendJson(on).value("enabled").toBool(), true);
        QCOMPARE(diskRule(ruleA).value(QStringLiteral("enabled")).toBool(), true);
        const IntendResp onIdempotent =
            post("/lock/rule/enabled", QJsonObject{{"id", ruleA}, {"enabled", true}});
        QCOMPARE(onIdempotent.status, 200);
        const IntendResp onIgnoredPin =
            post("/lock/rule/enabled",
                 QJsonObject{{"id", ruleB}, {"enabled", true}, {"pin", wrongPin}});
        QCOMPARE(onIgnoredPin.status, 200);
        QCOMPARE(intendJson(onIgnoredPin).value("enabled").toBool(), true);
        QCOMPARE(diskRule(ruleB).value(QStringLiteral("enabled")).toBool(), true);
    }

    // POST /lock/rule/pin: master PIN gate, 6-char alnum own PIN, "" clears.
    {
        const IntendResp bad =
            post("/lock/rule/pin",
                 QJsonObject{{"id", ruleA}, {"pin", wrongPin}, {"value", ownPin}});
        QCOMPARE(bad.status, 403);
        QCOMPARE(intendJson(bad).value("code").toString(), QStringLiteral("bad_pin"));
        QVERIFY(!diskRule(ruleA).contains(QStringLiteral("pin")));

        const IntendResp shortPin =
            post("/lock/rule/pin",
                 QJsonObject{{"id", ruleA}, {"pin", mainPin}, {"value", QStringLiteral("12345")}});
        QCOMPARE(shortPin.status, 400);
        const QJsonObject shortO = intendJson(shortPin);
        QCOMPARE(shortO.value("code").toString(), QStringLiteral("invalid_pin"));
        QCOMPARE(shortO.value("error").toString(),
                 QStringLiteral("独立 PIN 需为 6 位数字或英文字母"));
        QVERIFY(!diskRule(ruleA).contains(QStringLiteral("pin")));

        const IntendResp setPin =
            post("/lock/rule/pin",
                 QJsonObject{{"id", ruleA}, {"pin", mainPin}, {"value", ownPin}});
        QCOMPARE(setPin.status, 200);
        const QJsonObject setO = intendJson(setPin);
        QVERIFY(setO.value("ok").toBool());
        QCOMPARE(setO.value("id").toString(), ruleA);
        QCOMPARE(setO.value("hasOwnPin").toBool(), true);
        QVERIFY(diskRule(ruleA).contains(QStringLiteral("pin")));
        QVERIFY(!QJsonDocument(readLockJson()).toJson().contains(ownPin.toUtf8()));
        {
            const IntendResp r = getState();
            QCOMPARE(r.status, 200);
            bool saw = false;
            for (const QJsonValue &value : intendJson(r).value("rules").toArray()) {
                const QJsonObject rule = value.toObject();
                if (rule.value("id").toString() == ruleA) {
                    saw = true;
                    QCOMPARE(rule.value("hasOwnPin").toBool(), true);
                }
            }
            QVERIFY(saw);
        }

        // Empty value clears the rule's own PIN.
        const IntendResp clear =
            post("/lock/rule/pin",
                 QJsonObject{{"id", ruleA}, {"pin", mainPin}, {"value", QString()}});
        QCOMPARE(clear.status, 200);
        QCOMPARE(intendJson(clear).value("hasOwnPin").toBool(), false);
        QVERIFY(!diskRule(ruleA).contains(QStringLiteral("pin")));

        // Field validation.
        const IntendResp missingValue =
            post("/lock/rule/pin", QJsonObject{{"id", ruleA}, {"pin", mainPin}});
        QCOMPARE(missingValue.status, 400);
        QCOMPARE(intendJson(missingValue).value("code").toString(), QStringLiteral("invalid_pin"));
        QCOMPARE(intendJson(post("/lock/rule/pin",
                                 QJsonObject{{"id", ruleA}, {"pin", mainPin}, {"value", 123}}))
                     .value("code").toString(),
                 QStringLiteral("invalid_pin"));
        QCOMPARE(intendJson(post("/lock/rule/pin",
                                 QJsonObject{{"value", ownPin}, {"pin", mainPin}}))
                     .value("code").toString(),
                 QStringLiteral("invalid_rule"));
        QCOMPARE(intendJson(post("/lock/rule/pin",
                                 QJsonObject{{"id", ruleA}, {"value", ownPin}}))
                     .value("code").toString(),
                 QStringLiteral("invalid_pin"));

        // Unknown rule -> 404 even with a valid master PIN.
        const IntendResp unknown =
            post("/lock/rule/pin",
                 QJsonObject{{"id", QStringLiteral("0000000000000000")},
                             {"pin", mainPin},
                             {"value", ownPin}});
        QCOMPARE(unknown.status, 404);
        QCOMPARE(intendJson(unknown).value("code").toString(), QStringLiteral("unknown_rule"));
    }

    // POST /lock/rule/delete: master PIN gate, rule disappears, /lock still works.
    {
        const IntendResp bad =
            post("/lock/rule/delete", QJsonObject{{"id", ruleB}, {"pin", wrongPin}});
        QCOMPARE(bad.status, 403);
        QCOMPARE(intendJson(bad).value("code").toString(), QStringLiteral("bad_pin"));
        QVERIFY(!diskRule(ruleB).isEmpty());
        QCOMPARE(intendJson(post("/lock/rule/delete", QJsonObject{{"id", ruleB}}))
                     .value("code").toString(),
                 QStringLiteral("invalid_pin"));
        QCOMPARE(intendJson(post("/lock/rule/delete", QJsonObject{{"pin", mainPin}}))
                     .value("code").toString(),
                 QStringLiteral("invalid_rule"));

        const IntendResp del =
            post("/lock/rule/delete", QJsonObject{{"id", ruleB}, {"pin", mainPin}});
        QCOMPARE(del.status, 200);
        const QJsonObject delO = intendJson(del);
        QVERIFY(delO.value("ok").toBool());
        QCOMPARE(delO.value("id").toString(), ruleB);
        QVERIFY(diskRule(ruleB).isEmpty());

        const IntendResp state = getState();
        QCOMPARE(state.status, 200);
        for (const QJsonValue &value : intendJson(state).value("rules").toArray()) {
            QVERIFY(value.toObject().value("id").toString() != ruleB);
        }

        const IntendResp again =
            post("/lock/rule/delete", QJsonObject{{"id", ruleB}, {"pin", mainPin}});
        QCOMPARE(again.status, 404);
        QCOMPARE(intendJson(again).value("code").toString(), QStringLiteral("unknown_rule"));

        const IntendResp lockResp = post("/lock", QJsonObject{});
        QCOMPARE(lockResp.status, 200);
        QCOMPARE(intendJson(lockResp).value("locked").toBool(), true);
        lock.hideIdleLock();
    }

    // POST /lock/face/enabled: neither direction checks the master PIN
    // (mirrors PC LockPage); any pin sent is ignored.
    {
        QCOMPARE(intendJson(rawPost("/lock/face/enabled", "not-json")).value("code").toString(),
                 QStringLiteral("invalid_json"));
        const IntendResp missing = post("/lock/face/enabled", QJsonObject{});
        QCOMPARE(missing.status, 400);
        QCOMPARE(intendJson(missing).value("code").toString(), QStringLiteral("invalid_face"));
        const IntendResp wrongType =
            post("/lock/face/enabled", QJsonObject{{"enabled", QStringLiteral("false")}});
        QCOMPARE(wrongType.status, 400);
        QCOMPARE(intendJson(wrongType).value("code").toString(), QStringLiteral("invalid_face"));

        const IntendResp off = post("/lock/face/enabled", QJsonObject{{"enabled", false}});
        QCOMPARE(off.status, 200);
        const QJsonObject offO = intendJson(off);
        QVERIFY(offO.value("ok").toBool());
        QCOMPARE(offO.value("enabled").toBool(), false);
        QVERIFY(!lock.faceEnabled());
        QCOMPARE(readLockJson().value("face").toObject().value("enabled").toBool(), false);

        const IntendResp on = post(
            "/lock/face/enabled", QJsonObject{{"enabled", true}, {"pin", wrongPin}});
        QCOMPARE(on.status, 200);
        QCOMPARE(intendJson(on).value("enabled").toBool(), true);
        QVERIFY(lock.faceEnabled());
        QCOMPARE(readLockJson().value("face").toObject().value("enabled").toBool(), true);
    }

    // POST /lock/face/delete: master PIN gate; omitted/"" target clears the
    // main face, a rule id clears that rule's own face; idempotent.
    {
        QVector<float> e1(128, 0.0f);
        e1[0] = 1.0f;
        QVector<float> e2(128, 0.0f);
        e2[1] = 1.0f;
        QVERIFY(lock.setFaceTemplates(QString(), {e1}));
        QVERIFY(lock.setFaceTemplates(ruleA, {e2}));
        QVERIFY(lock.faceMainEnrolled());
        {
            const IntendResp r = getState();
            QCOMPARE(r.status, 200);
            const QJsonObject o = intendJson(r);
            QCOMPARE(o.value("face").toObject().value("mainEnrolled").toBool(), true);
            for (const QJsonValue &value : o.value("rules").toArray()) {
                const QJsonObject rule = value.toObject();
                QCOMPARE(rule.keys(), stateRuleKeys);
                if (rule.value("id").toString() == ruleA)
                    QCOMPARE(rule.value("hasFace").toBool(), true);
                else
                    QCOMPARE(rule.value("hasFace").toBool(), false);
            }
            QVERIFY(!r.body.contains("blob"));
            QVERIFY(!r.body.contains("templates"));
            QVERIFY(!r.body.contains("faceUsable"));
            QVERIFY(!r.body.contains("faceInherited"));
        }
        QVERIFY(readLockJson().value("face").toObject().contains("blob"));
        QVERIFY(!diskRule(ruleA).value(QStringLiteral("face")).toString().isEmpty());

        QCOMPARE(intendJson(rawPost("/lock/face/delete", "not-json")).value("code").toString(),
                 QStringLiteral("invalid_json"));
        const IntendResp noPin = post("/lock/face/delete", QJsonObject{{"target", ruleA}});
        QCOMPARE(noPin.status, 400);
        QCOMPARE(intendJson(noPin).value("code").toString(), QStringLiteral("invalid_pin"));
        const IntendResp emptyPin =
            post("/lock/face/delete", QJsonObject{{"target", ruleA}, {"pin", QString()}});
        QCOMPARE(emptyPin.status, 400);
        QCOMPARE(intendJson(emptyPin).value("code").toString(), QStringLiteral("invalid_pin"));
        const IntendResp badTarget =
            post("/lock/face/delete", QJsonObject{{"target", 7}, {"pin", mainPin}});
        QCOMPARE(badTarget.status, 400);
        QCOMPARE(intendJson(badTarget).value("code").toString(), QStringLiteral("invalid_face"));

        // Unknown rule -> 404 before PIN verification.
        const IntendResp unknown = post(
            "/lock/face/delete",
            QJsonObject{{"target", QStringLiteral("0000000000000000")}, {"pin", wrongPin}});
        QCOMPARE(unknown.status, 404);
        QCOMPARE(intendJson(unknown).value("code").toString(), QStringLiteral("unknown_rule"));
        QCOMPARE(intendJson(unknown).value("error").toString(), QStringLiteral("规则不存在"));

        // Wrong master PIN -> 403 bad_pin with LockService's own message; the
        // rule's face stays on disk.
        const IntendResp bad =
            post("/lock/face/delete", QJsonObject{{"target", ruleA}, {"pin", wrongPin}});
        QCOMPARE(bad.status, 403);
        QCOMPARE(intendJson(bad).value("code").toString(), QStringLiteral("bad_pin"));
        QVERIFY(intendJson(bad).value("error").toString().contains(QStringLiteral("PIN")));
        QVERIFY(!diskRule(ruleA).value(QStringLiteral("face")).toString().isEmpty());

        // Delete the rule's own face: main face untouched.
        const IntendResp delRule =
            post("/lock/face/delete", QJsonObject{{"target", ruleA}, {"pin", mainPin}});
        QCOMPARE(delRule.status, 200);
        const QJsonObject delRuleO = intendJson(delRule);
        QVERIFY(delRuleO.value("ok").toBool());
        QCOMPARE(delRuleO.value("target").toString(), ruleA);
        QCOMPARE(delRuleO.value("hasFace").toBool(), false);
        QVERIFY(diskRule(ruleA).value(QStringLiteral("face")).toString().isEmpty());
        QVERIFY(readLockJson().value("face").toObject().contains("blob"));
        QVERIFY(lock.faceMainEnrolled());
        {
            const IntendResp r = getState();
            const QJsonObject o = intendJson(r);
            QCOMPARE(o.value("face").toObject().value("mainEnrolled").toBool(), true);
            for (const QJsonValue &value : o.value("rules").toArray()) {
                const QJsonObject rule = value.toObject();
                if (rule.value("id").toString() == ruleA)
                    QCOMPARE(rule.value("hasFace").toBool(), false);
            }
        }

        // Delete the main face with target omitted; the response carries "".
        const IntendResp delMain = post("/lock/face/delete", QJsonObject{{"pin", mainPin}});
        QCOMPARE(delMain.status, 200);
        const QJsonObject delMainO = intendJson(delMain);
        QVERIFY(delMainO.value("ok").toBool());
        QVERIFY(delMainO.value("target").isString());
        QCOMPARE(delMainO.value("target").toString(), QString());
        QCOMPARE(delMainO.value("mainEnrolled").toBool(), false);
        QVERIFY(!readLockJson().value("face").toObject().contains("blob"));
        QVERIFY(!lock.faceMainEnrolled());
        {
            const IntendResp r = getState();
            QCOMPARE(intendJson(r).value("face").toObject().value("mainEnrolled").toBool(),
                     false);
        }

        // Idempotent: deleting an already-absent face is still 200; null
        // target is equivalent to the main face.
        const IntendResp delMainAgain = post(
            "/lock/face/delete", QJsonObject{{"target", QString()}, {"pin", mainPin}});
        QCOMPARE(delMainAgain.status, 200);
        QCOMPARE(intendJson(delMainAgain).value("target").toString(), QString());
        QCOMPARE(intendJson(delMainAgain).value("mainEnrolled").toBool(), false);
        const IntendResp delRuleAgain =
            post("/lock/face/delete", QJsonObject{{"target", ruleA}, {"pin", mainPin}});
        QCOMPARE(delRuleAgain.status, 200);
        QCOMPARE(intendJson(delRuleAgain).value("hasFace").toBool(), false);
    }

    // Audit: all six mutation ops recorded, bad_pin status recorded, and no
    // PIN plaintext / hash / salt / blob / templates ever lands in
    // inten-audit.jsonl.
    {
        const QList<QJsonObject> lines = fx.auditLines();
        bool sawLock = false;
        bool sawEnabled = false;
        bool sawEnabledBadPin = false;
        bool sawPin = false;
        bool sawDelete = false;
        bool sawFaceEnabled = false;
        bool sawFaceDelete = false;
        bool sawFaceDeleteBadPin = false;
        bool sawFaceDeleteMain = false;
        for (const QJsonObject &line : lines) {
            const QString op = line.value(QStringLiteral("op")).toString();
            const QString status = line.value(QStringLiteral("status")).toString();
            if (op == QLatin1String("lock"))
                sawLock = true;
            else if (op == QLatin1String("lock_rule_enabled")) {
                sawEnabled = true;
                if (status == QLatin1String("bad_pin"))
                    sawEnabledBadPin = true;
            } else if (op == QLatin1String("lock_rule_pin"))
                sawPin = true;
            else if (op == QLatin1String("lock_rule_delete"))
                sawDelete = true;
            else if (op == QLatin1String("lock_face_enabled"))
                sawFaceEnabled = true;
            else if (op == QLatin1String("lock_face_delete")) {
                sawFaceDelete = true;
                if (status == QLatin1String("bad_pin"))
                    sawFaceDeleteBadPin = true;
                if (line.value(QStringLiteral("name")).toString() == QLatin1String("main"))
                    sawFaceDeleteMain = true;
            }
        }
        QVERIFY(sawLock);
        QVERIFY(sawEnabled);
        QVERIFY(sawEnabledBadPin);
        QVERIFY(sawPin);
        QVERIFY(sawDelete);
        QVERIFY(sawFaceEnabled);
        QVERIFY(sawFaceDelete);
        QVERIFY(sawFaceDeleteBadPin);
        QVERIFY(sawFaceDeleteMain);

        QFile audit(fx.auditPath());
        QVERIFY(audit.open(QIODevice::ReadOnly));
        const QByteArray raw = audit.readAll();
        QVERIFY(!raw.contains(mainPin.toUtf8()));
        QVERIFY(!raw.contains(wrongPin.toUtf8()));
        QVERIFY(!raw.contains(ownPin.toUtf8()));
        QVERIFY(!raw.contains("salt"));
        QVERIFY(!raw.contains("hash"));
        QVERIFY(!raw.contains("blob"));
        QVERIFY(!raw.contains("templates"));
    }

    // Auth + CORS regression: token enforcement happens before the lock
    // handlers (403 unauthorized, never bad_pin); responses stay cross-origin
    // readable with Cache-Control: no-store + Connection: close.
    fx.server->setRequireTokenForTests(true);
    {
        const IntendResp noToken = intendRequestPumped(port, "GET", "/lock/state");
        QCOMPARE(noToken.status, 403);
        QCOMPARE(intendJson(noToken).value("code").toString(), QStringLiteral("unauthorized"));
        QCOMPARE(noToken.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        const IntendResp noTokenWrite = intendRequestPumped(
            port, "POST", "/lock/rule/enabled", {{"Content-Type", "application/json"}}, "{}");
        QCOMPARE(noTokenWrite.status, 403);
        QCOMPARE(intendJson(noTokenWrite).value("code").toString(),
                 QStringLiteral("unauthorized"));
        const IntendResp noTokenFace = intendRequestPumped(
            port, "POST", "/lock/face/enabled", {{"Content-Type", "application/json"}}, "{}");
        QCOMPARE(noTokenFace.status, 403);
        QCOMPARE(intendJson(noTokenFace).value("code").toString(),
                 QStringLiteral("unauthorized"));
        const IntendResp withToken =
            intendRequestPumped(port, "GET", "/lock/state", fx.auth());
        QCOMPARE(withToken.status, 200);
        QVERIFY(intendJson(withToken).value("ok").toBool());
        QCOMPARE(withToken.headers.value("access-control-allow-origin"), QStringLiteral("*"));
        QCOMPARE(withToken.headers.value("cache-control"), QStringLiteral("no-store"));
        QCOMPARE(withToken.headers.value("connection"), QStringLiteral("close"));
        const IntendResp preflight = intendRequestPumped(
            port, "OPTIONS", "/lock/state",
            {{"Origin", "http://localhost"},
             {"Access-Control-Request-Method", "POST"},
             {"Access-Control-Request-Headers", "authorization, content-type"}});
        QCOMPARE(preflight.status, 204);
        QCOMPARE(preflight.headers.value("access-control-allow-origin"), QStringLiteral("*"));
    }
    fx.server->setRequireTokenForTests(false);
}

void TestCore::awayFileTransferMessages()
{
    IntendFixture fx;
    QVERIFY(fx.init(false, true, false));
    const QString peerId = QStringLiteral("PEERDEV12345");
    const QString peerName = QStringLiteral("对端");
    {
        NearbyStore store(fx.cfgDir);
        QString warning;
        store.load(&warning);
        QVERIFY(store.trustPeer(peerId, peerName, QByteArray(32, '\x01')));
        QVERIFY(store.save());
    }
    fx.away->refresh();

    const QString src = QDir(fx.root.path()).filePath(QStringLiteral("报告.pdf"));
    QVERIFY(writeTestFile(src, QByteArray("pdf-bytes")));

    QSignalSpy sendSpy(fx.away.get(), &AwayService::fileSendRequested);
    QSignalSpy recvSpy(fx.away.get(), &AwayService::peerMessageReceived);

    // Outgoing: records a file message and requests the nearby send.
    const QString sessionId = fx.away->beginFileSend(peerId, QString(), QStringList{src});
    QVERIFY(!sessionId.isEmpty());
    QCOMPARE(sendSpy.count(), 1);
    QCOMPARE(sendSpy.at(0).at(2).toString(), peerId);
    QCOMPARE(sendSpy.at(0).at(4).toStringList(),
             QStringList{QFileInfo(src).absoluteFilePath()});
    const QString messageId = sendSpy.at(0).at(1).toString();
    QVERIFY(!messageId.isEmpty());

    QVariantList sessions = fx.away->sessions();
    QCOMPARE(sessions.size(), 1);
    {
        const QVariantMap session = sessions.first().toMap();
        QCOMPARE(session.value(QStringLiteral("id")).toString(), sessionId);
        QCOMPARE(session.value(QStringLiteral("lastText")).toString(),
                 QStringLiteral("发送文件：报告.pdf"));
        const QVariantList messages = session.value(QStringLiteral("messages")).toList();
        QCOMPARE(messages.size(), 1);
        const QVariantMap message = messages.first().toMap();
        QCOMPARE(message.value(QStringLiteral("id")).toString(), messageId);
        QCOMPARE(message.value(QStringLiteral("status")).toString(), QStringLiteral("sending"));
        const QVariantList transfers = message.value(QStringLiteral("transfers")).toList();
        QCOMPARE(transfers.size(), 1);
        const QVariantMap transfer = transfers.first().toMap();
        QCOMPARE(transfer.value(QStringLiteral("direction")).toString(), QStringLiteral("out"));
        QCOMPARE(transfer.value(QStringLiteral("name")).toString(), QStringLiteral("报告.pdf"));
        QCOMPARE(transfer.value(QStringLiteral("status")).toString(), QStringLiteral("sending"));
    }

    // Finished send: bubble card becomes delivered with sha256.
    QVariantMap okResult;
    okResult.insert(QStringLiteral("name"), QStringLiteral("报告.pdf"));
    okResult.insert(QStringLiteral("size"), 8.0);
    okResult.insert(QStringLiteral("done"), 8.0);
    okResult.insert(QStringLiteral("ok"), true);
    okResult.insert(QStringLiteral("status"), QStringLiteral("done"));
    okResult.insert(QStringLiteral("path"), QStringLiteral("C:/peer/报告.pdf"));
    okResult.insert(QStringLiteral("sha256"), QString(64, QLatin1Char('a')));
    okResult.insert(QStringLiteral("error"), QString());
    fx.away->finishFileSend(peerId, QVariantList{okResult}, QString());
    sessions = fx.away->sessions();
    {
        const QVariantMap message =
            sessions.first().toMap().value(QStringLiteral("messages")).toList().first().toMap();
        QCOMPARE(message.value(QStringLiteral("status")).toString(), QStringLiteral("delivered"));
        const QVariantMap transfer =
            message.value(QStringLiteral("transfers")).toList().first().toMap();
        QCOMPARE(transfer.value(QStringLiteral("status")).toString(), QStringLiteral("done"));
        QCOMPARE(transfer.value(QStringLiteral("sha256")).toString(), QString(64, QLatin1Char('a')));
    }

    // Incoming files land in the same peer's latest session as a peer message.
    QVariantMap inResult;
    inResult.insert(QStringLiteral("name"), QStringLiteral("合同.docx"));
    inResult.insert(QStringLiteral("size"), 12.0);
    inResult.insert(QStringLiteral("done"), 12.0);
    inResult.insert(QStringLiteral("ok"), true);
    inResult.insert(QStringLiteral("status"), QStringLiteral("done"));
    inResult.insert(QStringLiteral("path"),
                    QDir(fx.inboxDir).filePath(QStringLiteral("合同.docx")));
    inResult.insert(QStringLiteral("sha256"), QStringLiteral("bb"));
    inResult.insert(QStringLiteral("error"), QString());
    fx.away->recordIncomingFiles(peerId, peerName, QVariantList{inResult});
    QCOMPARE(recvSpy.count(), 1);
    QCOMPARE(recvSpy.at(0).at(0).toString(), sessionId);
    sessions = fx.away->sessions();
    QCOMPARE(sessions.size(), 1);
    {
        const QVariantList messages =
            sessions.first().toMap().value(QStringLiteral("messages")).toList();
        QCOMPARE(messages.size(), 2);
        const QVariantMap msg = messages.at(1).toMap();
        QCOMPARE(msg.value(QStringLiteral("sender")).toString(), QStringLiteral("peer"));
        QCOMPARE(msg.value(QStringLiteral("unread")).toBool(), true);
        const QVariantMap tr = msg.value(QStringLiteral("transfers")).toList().first().toMap();
        QCOMPARE(tr.value(QStringLiteral("direction")).toString(), QStringLiteral("in"));
        QCOMPARE(tr.value(QStringLiteral("status")).toString(), QStringLiteral("done"));
        fx.away->markSessionRead(sessionId);
    }

    // Failure path: the outgoing card turns failed with the error text.
    QVERIFY(!fx.away->beginFileSend(peerId, QString(), QStringList{src}).isEmpty());
    fx.away->failFileSend(peerId, QStringLiteral("请先开启附近传输"));
    sessions = fx.away->sessions();
    bool sawFailed = false;
    for (const QVariant &sv : sessions) {
        const QVariantList messages = sv.toMap().value(QStringLiteral("messages")).toList();
        if (messages.isEmpty())
            continue;
        const QVariantMap last = messages.last().toMap();
        if (last.value(QStringLiteral("status")).toString() != QLatin1String("failed"))
            continue;
        const QVariantMap tr = last.value(QStringLiteral("transfers")).toList().first().toMap();
        if (tr.value(QStringLiteral("error")).toString()
            == QStringLiteral("请先开启附近传输"))
            sawFailed = true;
    }
    QVERIFY(sawFailed);

    // Untrusted peer is rejected without touching the nearby service.
    const int before = sendSpy.count();
    QVERIFY(fx.away->beginFileSend(QStringLiteral("UNKNOWN12345"), QString(),
                                   QStringList{src})
                .isEmpty());
    QCOMPARE(sendSpy.count(), before);
}

QTEST_MAIN(TestCore)
#include "test_core.moc"
