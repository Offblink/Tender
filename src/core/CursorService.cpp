#include "core/CursorService.h"

#include "core/Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace {
// OCR_* values from winuser.h (the header needs OEMRESOURCE; keep literals).
constexpr DWORD kOcrNormal = 32512;
constexpr DWORD kOcrIbeam = 32513;
constexpr DWORD kOcrWait = 32514;
constexpr DWORD kOcrCross = 32515;
constexpr DWORD kOcrUp = 32516;
constexpr DWORD kOcrSizeNwSe = 32642;
constexpr DWORD kOcrSizeNeSw = 32643;
constexpr DWORD kOcrSizeWe = 32644;
constexpr DWORD kOcrSizeNs = 32645;
constexpr DWORD kOcrSizeAll = 32646;
constexpr DWORD kOcrNo = 32648;
constexpr DWORD kOcrHand = 32649;
constexpr DWORD kOcrAppStarting = 32650;
constexpr DWORD kOcrHelp = 32651;
constexpr DWORD kOcrPin = 32671;
constexpr DWORD kOcrPerson = 32672;
constexpr DWORD kSpiGetClientAreaAnimation = 0x1042;
constexpr DWORD kSpiSetCursors = 0x0057;
constexpr DWORD kSpiGetCursorShadow = 0x101A;
constexpr UINT kSpiSendChange = 0x0002;

const wchar_t *kMutexName = L"Local\\Tender.CursorLayer";

HCURSOR loadCursorAsset(const QString &path)
{
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    // LR_DEFAULTSIZE picks the image matching the current system cursor size
    // out of our multi-resolution .cur/.ani container.
    return static_cast<HCURSOR>(LoadImageW(nullptr, wpath.c_str(), IMAGE_CURSOR, 0, 0,
                                           LR_LOADFROMFILE | LR_DEFAULTSIZE));
}

HCURSOR systemCursor(DWORD id)
{
    return LoadCursorW(nullptr, MAKEINTRESOURCEW(static_cast<WORD>(id)));
}

bool isProcessAlive(quint32 pid)
{
    if (pid == 0)
        return false;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc)
        return GetLastError() == ERROR_ACCESS_DENIED;
    DWORD code = 0;
    const bool ok = GetExitCodeProcess(proc, &code) && code == STILL_ACTIVE;
    CloseHandle(proc);
    return ok;
}

} // namespace

// ---------------- CursorService ----------------

CursorService::CursorService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_reapplyTimer.setSingleShot(true);
    m_reapplyTimer.setInterval(250);
    connect(&m_reapplyTimer, &QTimer::timeout, this, &CursorService::onReapplyTimeout);
    if (m_settings) {
        connect(m_settings, &Settings::cursorChanged, this, &CursorService::onSettingsChanged);
    }
}

CursorService::~CursorService()
{
    shutdown();
}

QVector<CursorStateSpec> CursorService::stateSpecs()
{
    return {
        {QStringLiteral("arrow"), kOcrNormal, QStringLiteral("arrow.cur"), false, QPoint(2, 2), true},
        {QStringLiteral("ibeam"), kOcrIbeam, QStringLiteral("ibeam.cur"), false, QPoint(16, 16), true},
        {QStringLiteral("wait"), kOcrWait, QStringLiteral("wait.ani"), true, QPoint(16, 16), true},
        {QStringLiteral("appstarting"), kOcrAppStarting, QStringLiteral("appstarting.ani"), true,
         QPoint(2, 2), true},
        {QStringLiteral("cross"), kOcrCross, QStringLiteral("cross.cur"), false, QPoint(16, 16), true},
        {QStringLiteral("up"), kOcrUp, QStringLiteral("up.cur"), false, QPoint(16, 3), true},
        {QStringLiteral("hand"), kOcrHand, QStringLiteral("hand.cur"), false, QPoint(13, 3), true},
        {QStringLiteral("no"), kOcrNo, QStringLiteral("no.cur"), false, QPoint(16, 16), true},
        {QStringLiteral("sizeall"), kOcrSizeAll, QStringLiteral("sizeall.cur"), false, QPoint(16, 16),
         true},
        {QStringLiteral("sizens"), kOcrSizeNs, QStringLiteral("sizens.cur"), false, QPoint(16, 16),
         true},
        {QStringLiteral("sizewe"), kOcrSizeWe, QStringLiteral("sizewe.cur"), false, QPoint(16, 16),
         true},
        {QStringLiteral("sizenwse"), kOcrSizeNwSe, QStringLiteral("sizenwse.cur"), false,
         QPoint(16, 16), true},
        {QStringLiteral("sizenesw"), kOcrSizeNeSw, QStringLiteral("sizenesw.cur"), false,
         QPoint(16, 16), true},
        {QStringLiteral("help"), kOcrHelp, QStringLiteral("help.cur"), false, QPoint(2, 2), false},
        {QStringLiteral("pin"), kOcrPin, QStringLiteral("pin.cur"), false, QPoint(16, 28), false},
        {QStringLiteral("person"), kOcrPerson, QStringLiteral("person.cur"), false, QPoint(16, 16),
         false},
    };
}

const CursorStateSpec *CursorService::specForName(const QString &name)
{
    static const QVector<CursorStateSpec> specs = stateSpecs();
    for (const CursorStateSpec &spec : specs) {
        if (spec.name == name)
            return &spec;
    }
    return nullptr;
}

QString CursorService::stateNameForHandle(quintptr hcursor)
{
    if (!hcursor)
        return QString();
    static const QVector<CursorStateSpec> specs = stateSpecs();
    for (const CursorStateSpec &spec : specs) {
        const HCURSOR sys = systemCursor(spec.id);
        if (sys && reinterpret_cast<quintptr>(sys) == hcursor)
            return spec.name;
    }
    return QString();
}

QString CursorService::cursorAssetsDir()
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("cursors"));
}

QString CursorService::markerPath()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("cursor-layer.state"));
}

bool CursorService::restoreSystemCursorsStatic()
{
    const BOOL ok = SystemParametersInfoW(kSpiSetCursors, 0, nullptr, kSpiSendChange);
    QFile::remove(markerPath());
    return ok != FALSE;
}

bool CursorService::acquireOwnership()
{
    if (m_ownsMutex)
        return true;
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kMutexName);
    if (!mutex)
        return false;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return false;
    }
    m_mutex = mutex;
    m_ownsMutex = true;
    return true;
}

void CursorService::releaseOwnership()
{
    if (m_mutex) {
        CloseHandle(static_cast<HANDLE>(m_mutex));
        m_mutex = nullptr;
    }
    m_ownsMutex = false;
}

bool CursorService::markerExists() const
{
    return QFileInfo::exists(markerPath());
}

void CursorService::writeMarker(int count)
{
    const QString path = markerPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonObject obj;
    obj.insert(QStringLiteral("pid"), static_cast<qint64>(GetCurrentProcessId()));
    obj.insert(QStringLiteral("startedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
    obj.insert(QStringLiteral("states"), count);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning("Tender cursor: cannot write marker %s", qPrintable(path));
        return;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    file.commit();
}

void CursorService::removeMarker()
{
    QFile::remove(markerPath());
}

bool CursorService::shouldApply() const
{
    if (!m_settings)
        return false;
    if (m_forceApplyTest)
        return true;
    return m_allowApply && m_settings->cursorCustom();
}

void CursorService::restoreNative()
{
    m_suppressSettingChange = true;
    SystemParametersInfoW(kSpiSetCursors, 0, nullptr, kSpiSendChange);
    m_suppressSettingChange = false;
    removeMarker();
    if (m_applied) {
        m_applied = false;
        emit stateChanged();
    }
}

bool CursorService::applyNow(bool force)
{
    if (m_shuttingDown || (!force && !shouldApply()))
        return false;
    if (!m_ownsMutex && !acquireOwnership()) {
        qWarning("Tender cursor: another Tender instance owns the cursor layer");
        return false;
    }
    if (!m_applied && markerExists()) {
        // Stale marker from a crashed owner (we own the mutex now).
        m_suppressSettingChange = true;
        SystemParametersInfoW(kSpiSetCursors, 0, nullptr, kSpiSendChange);
        m_suppressSettingChange = false;
        removeMarker();
    }

    const QString dir = cursorAssetsDir();
    int applied = 0;
    int failed = 0;
    int missing = 0;
    for (const CursorStateSpec &spec : stateSpecs()) {
        const QString path = QDir(dir).filePath(spec.file);
        if (!QFileInfo::exists(path)) {
            ++missing;
            if (spec.official)
                qWarning("Tender cursor: missing %s", qPrintable(path));
            continue;
        }
        HCURSOR hcur = loadCursorAsset(path);
        if (!hcur) {
            ++failed;
            qWarning("Tender cursor: LoadImage failed for %s (err %lu)", qPrintable(path),
                     static_cast<unsigned long>(GetLastError()));
            continue;
        }
        if (!SetSystemCursor(hcur, spec.id)) {
            ++failed;
            qWarning("Tender cursor: SetSystemCursor failed for %s (err %lu)", qPrintable(path),
                     static_cast<unsigned long>(GetLastError()));
            DestroyCursor(hcur);
            continue;
        }
        // On success SetSystemCursor owns and destroys hcur.
        ++applied;
    }

    if (applied == 0) {
        // Never silently flip the user's setting off: a transient missing-assets
        // state (e.g. a half-finished deploy) would otherwise stay disabled
        // forever. Log, keep the preference, and retry on the next launch or
        // settings change.
        qWarning("Tender cursor: no cursor assets applied (dir %s, missing %d, failed %d)",
                 qPrintable(dir), missing, failed);
        releaseOwnership();
        return false;
    }
    writeMarker(applied);
    if (!m_applied) {
        m_applied = true;
        emit stateChanged();
    }
    return true;
}

void CursorService::applyFromSettings()
{
    if (shouldApply())
        applyNow(m_forceApplyTest);
}

void CursorService::restoreSystemCursors(bool disableSetting)
{
    restoreNative();
    releaseOwnership();
    if (disableSetting && m_settings && m_settings->cursorCustom()) {
        m_suppressSettingChange = true;
        m_settings->setCursorCustom(false);
        m_suppressSettingChange = false;
    }
}

void CursorService::start(bool allowApply, bool forceApplyTest)
{
    m_shuttingDown = false;
    m_allowApply = allowApply;
    m_forceApplyTest = forceApplyTest;

    if (allowApply || forceApplyTest) {
        if (acquireOwnership()) {
            if (markerExists()) {
                // Previous owner crashed: restore its custom cursors before applying.
                m_suppressSettingChange = true;
                SystemParametersInfoW(kSpiSetCursors, 0, nullptr, kSpiSendChange);
                m_suppressSettingChange = false;
                removeMarker();
            }
            if (shouldApply())
                applyNow(forceApplyTest);
            else
                releaseOwnership();
        }
    }
}

void CursorService::shutdown()
{
    if (m_shuttingDown)
        return;
    m_shuttingDown = true;
    m_reapplyTimer.stop();
    if (m_applied || m_ownsMutex) {
        restoreNative();
        releaseOwnership();
    }
}

void CursorService::onSettingsChanged()
{
    if (m_shuttingDown)
        return;
    const bool canApply = m_allowApply || m_forceApplyTest;
    if (canApply) {
        if (m_settings && m_settings->cursorCustom()) {
            if (!m_applied)
                applyNow(m_forceApplyTest);
        } else if (m_applied) {
            restoreSystemCursors(false);
        }
    }
    emit stateChanged();
}

void CursorService::onSystemSettingChange()
{
    if (m_shuttingDown || m_suppressSettingChange)
        return;
    if (m_applied && shouldApply())
        scheduleReapply();
}

void CursorService::scheduleReapply()
{
    if (!m_reapplyTimer.isActive())
        m_reapplyTimer.start();
}

void CursorService::onReapplyTimeout()
{
    if (m_shuttingDown)
        return;
    if (m_applied && shouldApply())
        applyNow(false);
    else if (m_applied && !shouldApply())
        restoreSystemCursors(false);
}

QJsonObject CursorService::probeObject()
{
    QJsonObject root;
    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    const bool got = GetCursorInfo(&ci) != FALSE;
    const bool showing = got && (ci.flags & CURSOR_SHOWING);
    const quintptr handle = got ? reinterpret_cast<quintptr>(ci.hCursor) : 0;
    const QString current = showing ? stateNameForHandle(handle) : QString();
    root.insert(QStringLiteral("showing"), showing);
    root.insert(QStringLiteral("currentState"),
                current.isEmpty() ? (showing ? QStringLiteral("custom") : QStringLiteral("hidden"))
                                  : current);
    root.insert(QStringLiteral("hCursor"), static_cast<double>(handle));
    root.insert(QStringLiteral("cursorWidth"), GetSystemMetrics(SM_CXCURSOR));
    root.insert(QStringLiteral("cursorHeight"), GetSystemMetrics(SM_CYCURSOR));
    root.insert(QStringLiteral("systemDpi"), static_cast<int>(GetDpiForSystem()));
    BOOL anim = TRUE;
    SystemParametersInfoW(kSpiGetClientAreaAnimation, 0, &anim, 0);
    root.insert(QStringLiteral("systemAnimations"), anim != FALSE);
    BOOL shadow = FALSE;
    SystemParametersInfoW(kSpiGetCursorShadow, 0, &shadow, 0);
    root.insert(QStringLiteral("cursorShadow"), shadow != FALSE);

    QJsonArray states;
    const QString dir = cursorAssetsDir();
    for (const CursorStateSpec &spec : stateSpecs()) {
        QJsonObject s;
        s.insert(QStringLiteral("name"), spec.name);
        s.insert(QStringLiteral("id"), static_cast<int>(spec.id));
        s.insert(QStringLiteral("file"), spec.file);
        s.insert(QStringLiteral("official"), spec.official);
        s.insert(QStringLiteral("animated"), spec.animated);
        s.insert(QStringLiteral("exists"), QFileInfo::exists(QDir(dir).filePath(spec.file)));
        s.insert(QStringLiteral("matched"), showing && current == spec.name);
        states.append(s);
    }
    root.insert(QStringLiteral("states"), states);
    root.insert(QStringLiteral("assetsDir"), dir);

    QFile marker(markerPath());
    QJsonObject mo;
    mo.insert(QStringLiteral("exists"), marker.exists());
    if (marker.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(marker.readAll()).object();
        mo.insert(QStringLiteral("pid"), obj.value(QStringLiteral("pid")).toDouble());
        mo.insert(QStringLiteral("alive"), isProcessAlive(static_cast<quint32>(obj.value(QStringLiteral("pid")).toDouble())));
    }
    root.insert(QStringLiteral("marker"), mo);

    HANDLE owner = OpenMutexW(SYNCHRONIZE, FALSE, kMutexName);
    root.insert(QStringLiteral("ownerActive"), owner != nullptr);
    if (owner)
        CloseHandle(owner);

    QSettings ini(Settings::configFile(), QSettings::IniFormat);
    QJsonObject settings;
    settings.insert(QStringLiteral("custom"), ini.value(QStringLiteral("cursor.custom"), true).toBool());
    root.insert(QStringLiteral("settings"), settings);
    return root;
}

bool CursorService::probeToFile(const QString &path)
{
    const QJsonObject obj = probeObject();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    return true;
}
