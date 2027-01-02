#include "core/LockService.h"

#include "core/FaceService.h"
#include "core/FingerprintService.h"
#include "core/ModelDownloader.h"
#include "core/Settings.h"
#include "core/Win32Util.h"

#include <bcrypt.h>
#include <appmodel.h>
#include <QQuickWindow>

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QKeyEvent>
#include <QLocale>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <cstring>
#include <vector>

extern "C" __declspec(dllimport) BOOL WINAPI EndTask(HWND hWnd, BOOL fShutDown, BOOL fForce);

#include "core/LockServiceInternal.h"

using namespace lockservice;

LockService *LockService::s_active = nullptr;
HWINEVENTHOOK LockService::s_hook = nullptr;

LockService::LockService(QObject *parent)
    : QObject(parent)
{
    loadSettings();
    ensureDefaultRules();
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &LockService::onTick);

    m_faceService = new FaceService(this);
    connect(m_faceService, &FaceService::stateChanged, this, &LockService::onFaceState);
    connect(m_faceService, &FaceService::verified, this, &LockService::onFaceVerified);
    connect(m_faceService, &FaceService::enrollStage, this, &LockService::onFaceEnrollStage);
    connect(m_faceService, &FaceService::enrollDone, this, &LockService::onFaceEnrollDone);
    m_faceSuccessTimer.setSingleShot(true);
    connect(&m_faceSuccessTimer, &QTimer::timeout, this, &LockService::finishFaceSuccess);
    m_faceCameraAvailable = FaceService::cameraPresent();

    m_fingerprintService = new FingerprintService(this);
    connect(m_fingerprintService, &FingerprintService::availabilityChanged, this, [this]() {
        emit fingerprintChanged();
    });
    connect(m_fingerprintService, &FingerprintService::stateChanged, this,
            &LockService::onFingerprintState);
    connect(m_fingerprintService, &FingerprintService::verified, this,
            &LockService::onFingerprintVerified);
    m_fingerprintSuccessTimer.setSingleShot(true);
    connect(&m_fingerprintSuccessTimer, &QTimer::timeout, this,
            &LockService::finishFingerprintSuccess);
    m_fingerprintRetryTimer.setSingleShot(true);
    connect(&m_fingerprintRetryTimer, &QTimer::timeout, this,
            &LockService::onFingerprintRetryTimeout);

    m_faceModelReady = ModelCatalog::filesPresent(ModelCatalog::faceDir(),
                                                  ModelCatalog::faceItems());
    m_faceModelDownloader =
        new ModelDownloader(ModelCatalog::faceDir(), ModelCatalog::faceItems(), this);
    connect(m_faceModelDownloader, &ModelDownloader::stateChanged, this, [this]() {
        if (m_faceModelDownloader->state() == QStringLiteral("done"))
            m_faceModelReady = true;
        if (m_enrolling && m_faceState == QStringLiteral("downloading")) {
            m_faceStatusText = m_faceModelDownloader->statusText();
        }
        emit faceChanged();
    });
    connect(m_faceModelDownloader, &ModelDownloader::progressChanged, this, [this]() {
        if (!m_faceModelDownloader->active())
            return;
        if (m_enrolling && m_faceState == QStringLiteral("downloading"))
            m_faceStatusText = m_faceModelDownloader->statusText();
        emit faceChanged();
    });
    connect(m_faceModelDownloader, &ModelDownloader::finished, this, [this](bool ok) {
        if (ok) {
            m_faceModelReady = true;
            const bool pending = m_faceDownloadPendingEnroll;
            const QString target = m_faceEnrollTarget;
            m_faceDownloadPendingEnroll = false;
            emit faceChanged();
            if (pending)
                beginFaceEnroll(target);
            return;
        }
        if (!m_faceDownloadPendingEnroll)
            return;
        m_faceDownloadPendingEnroll = false;
        m_enrolling = false;
        m_faceEnrollStage = -1;
        if (m_faceModelDownloader->state() == QStringLiteral("error")) {
            m_faceState = QStringLiteral("error");
            m_faceStatusText = m_faceModelDownloader->errorText();
        } else {
            m_faceState = QStringLiteral("idle");
            m_faceStatusText.clear();
        }
        emit faceChanged();
    });
}

LockService::~LockService()
{
    stop();
}

QString LockService::normalizeMatchPath(const QString &path)
{
    QString value = path.trimmed();
    if (value.startsWith(QStringLiteral("\\\\?\\")))
        value = value.mid(4);
    if (value.contains(QLatin1Char('%'))) {
        constexpr DWORD kCap = MAX_PATH * 4;
        wchar_t expanded[kCap]{};
        const DWORD n = ExpandEnvironmentStringsW(
            reinterpret_cast<LPCWSTR>(value.utf16()), expanded, kCap);
        if (n > 0 && n <= kCap)
            value = QString::fromWCharArray(expanded, static_cast<int>(n) - 1);
    }
    value = QDir::fromNativeSeparators(value);
    while (value.endsWith(QLatin1Char(' ')) || value.endsWith(QLatin1Char('.')))
        value.chop(1);
    return value;
}

bool LockService::exeMatches(const QString &ruleMatch, const QString &path)
{
    if (ruleMatch.trimmed().isEmpty() || path.trimmed().isEmpty())
        return false;
    return normalizePathKey(ruleMatch) == normalizePathKey(path);
}

bool LockService::packageMatches(const QString &ruleMatch, const QString &aumid)
{
    if (ruleMatch.trimmed().isEmpty() || aumid.trimmed().isEmpty())
        return false;
    if (ruleMatch.compare(aumid, Qt::CaseInsensitive) == 0)
        return true;
    const int bang = aumid.indexOf(QLatin1Char('!'));
    const QString family = bang > 0 ? aumid.left(bang) : aumid;
    return ruleMatch.compare(family, Qt::CaseInsensitive) == 0;
}

void LockService::loadSettings()
{
    m_hasPin = false;
    m_hasRecovery = false;
    m_rules.clear();
    m_pin = LockPinRecord();
    m_recovery = LockPinRecord();
    m_question = LockSecurityQuestion();
    m_pinLength = 6;
    m_pausedUntil = QDateTime();
    m_pausedUntilRestart = false;
    m_face = FaceTemplateSet();
    m_faceEnabled = true;
    m_faceInheritMain = true;
    m_fingerprintEnabled = true;
    m_idleLockEnabled = true;
    m_idleLockTimeoutSec = 300;
    m_profileName.clear();
    m_profileAvatar.clear();

    const QString path = QDir(Settings::configDir()).filePath(QStringLiteral("lock.json"));
    const bool usingOverride = !qEnvironmentVariable("TENDER_CONFIG_DIR").isEmpty()
        || !qEnvironmentVariable("WAG_CONFIG_DIR").isEmpty();
    if (!QFileInfo::exists(path) && !usingOverride) {
        const QString local = qEnvironmentVariable("LOCALAPPDATA");
        if (!local.isEmpty()) {
            const QString legacy = QDir(local).filePath(QStringLiteral("TongQue/settings.json"));
            if (QFileInfo::exists(legacy) && QFile::copy(legacy, path))
                m_migrated = true;
        }
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return;
    const QJsonObject root = doc.object();
    m_pinLength = qBound(4, root.value(QStringLiteral("pinLength")).toInt(6), 12);
    LockPinRecord pin;
    if (parseRecord(root.value(QStringLiteral("pin")), &pin)) {
        m_pin = pin;
        m_hasPin = true;
    }
    const QJsonValue qv = root.value(QStringLiteral("securityQuestion"));
    if (qv.isObject()) {
        const QJsonObject q = qv.toObject();
        LockPinRecord rec;
        if (parseRecord(q, &rec)) {
            m_question.question = q.value(QStringLiteral("question")).toString();
            m_question.custom = q.value(QStringLiteral("custom")).toBool();
            m_question.iterations = rec.iterations;
            m_question.salt = rec.salt;
            m_question.hash = rec.hash;
        }
    }
    LockPinRecord recovery;
    if (parseRecord(root.value(QStringLiteral("recovery")), &recovery)) {
        m_recovery = recovery;
        m_hasRecovery = true;
    }
    const QJsonValue faceValue = root.value(QStringLiteral("face"));
    if (faceValue.isObject()) {
        const QJsonObject fo = faceValue.toObject();
        m_faceEnabled = fo.value(QStringLiteral("enabled")).toBool(true);
        m_faceInheritMain = fo.value(QStringLiteral("inherit")).toBool(true);
        const FaceTemplateSet decrypted = FaceTemplates::decryptFromBase64(
            fo.value(QStringLiteral("blob")).toString());
        if (decrypted.isValid())
            m_face = decrypted;
    }
    const QJsonValue fingerprintValue = root.value(QStringLiteral("fingerprint"));
    if (fingerprintValue.isObject())
        m_fingerprintEnabled = fingerprintValue.toObject().value(QStringLiteral("enabled")).toBool(true);
    const QJsonValue idleLockValue = root.value(QStringLiteral("idleLock"));
    if (idleLockValue.isObject()) {
        const QJsonObject il = idleLockValue.toObject();
        m_idleLockEnabled = il.value(QStringLiteral("enabled")).toBool(true);
        m_idleLockTimeoutSec = qBound(60, il.value(QStringLiteral("timeoutSec")).toInt(300), 86400);
    }
    const QJsonValue profileValue = root.value(QStringLiteral("profile"));
    if (profileValue.isObject()) {
        const QJsonObject po = profileValue.toObject();
        m_profileName = po.value(QStringLiteral("name")).toString().trimmed().left(64);
        m_profileAvatar = QDir::toNativeSeparators(
            po.value(QStringLiteral("avatar")).toString().trimmed());
    }
    const QJsonArray rules = root.value(QStringLiteral("rules")).toArray();
    for (const QJsonValue &rv : rules) {
        if (!rv.isObject())
            continue;
        const QJsonObject ro = rv.toObject();
        LockRule rule;
        rule.id = ro.value(QStringLiteral("id")).toString();
        if (rule.id.isEmpty())
            rule.id = QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-'));
        rule.kind = ro.value(QStringLiteral("kind")).toString(QStringLiteral("exe"));
        rule.match = ro.value(QStringLiteral("match")).toString();
        rule.name = ro.value(QStringLiteral("name")).toString();
        rule.enabled = ro.value(QStringLiteral("enabled")).toBool(true);
        LockPinRecord rulePin;
        if (parseRecord(ro.value(QStringLiteral("pin")), &rulePin))
            rule.pin = rulePin;
        const FaceTemplateSet ruleFace = FaceTemplates::decryptFromBase64(
            ro.value(QStringLiteral("face")).toString());
        if (ruleFace.isValid())
            rule.face = ruleFace;
        if (!rule.match.isEmpty())
            m_rules.append(rule);
    }
    const QString paused = root.value(QStringLiteral("pausedUntil")).toString();
    if (!paused.isEmpty()) {
        QDateTime dt = QDateTime::fromString(paused, Qt::ISODateWithMs);
        if (!dt.isValid())
            dt = QDateTime::fromString(paused, Qt::ISODate);
        if (dt.isValid())
            m_pausedUntil = dt;
    }
}

void LockService::saveSettings() const
{
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    if (m_hasPin)
        root.insert(QStringLiteral("pin"), recordJson(m_pin));
    if (m_question.isValid()) {
        LockPinRecord qrec;
        qrec.iterations = m_question.iterations;
        qrec.salt = m_question.salt;
        qrec.hash = m_question.hash;
        QJsonObject q = recordJson(qrec);
        q.insert(QStringLiteral("question"), m_question.question);
        q.insert(QStringLiteral("custom"), m_question.custom);
        root.insert(QStringLiteral("securityQuestion"), q);
    }
    if (m_hasRecovery)
        root.insert(QStringLiteral("recovery"), recordJson(m_recovery));
    {
        QJsonObject fo;
        fo.insert(QStringLiteral("version"), 1);
        fo.insert(QStringLiteral("algo"), QStringLiteral("SFace"));
        fo.insert(QStringLiteral("enabled"), m_faceEnabled);
        fo.insert(QStringLiteral("inherit"), m_faceInheritMain);
        if (m_face.isValid()) {
            const QString blob = FaceTemplates::encryptToBase64(m_face);
            if (!blob.isEmpty())
                fo.insert(QStringLiteral("blob"), blob);
        }
        root.insert(QStringLiteral("face"), fo);
    }
    {
        QJsonObject fp;
        fp.insert(QStringLiteral("version"), 1);
        fp.insert(QStringLiteral("enabled"), m_fingerprintEnabled);
        root.insert(QStringLiteral("fingerprint"), fp);
    }
    {
        QJsonObject idle;
        idle.insert(QStringLiteral("enabled"), m_idleLockEnabled);
        idle.insert(QStringLiteral("timeoutSec"), m_idleLockTimeoutSec);
        root.insert(QStringLiteral("idleLock"), idle);
    }
    {
        QJsonObject profile;
        profile.insert(QStringLiteral("name"), m_profileName);
        profile.insert(QStringLiteral("avatar"), m_profileAvatar);
        root.insert(QStringLiteral("profile"), profile);
    }
    QJsonArray rules;
    for (const LockRule &rule : m_rules) {
        QJsonObject ro;
        ro.insert(QStringLiteral("id"), rule.id);
        ro.insert(QStringLiteral("kind"), rule.kind);
        ro.insert(QStringLiteral("match"), rule.match);
        ro.insert(QStringLiteral("name"), rule.name);
        ro.insert(QStringLiteral("enabled"), rule.enabled);
        if (rule.pin)
            ro.insert(QStringLiteral("pin"), recordJson(*rule.pin));
        if (rule.face && rule.face->isValid()) {
            const QString blob = FaceTemplates::encryptToBase64(*rule.face);
            if (!blob.isEmpty())
                ro.insert(QStringLiteral("face"), blob);
        }
        rules.append(ro);
    }
    root.insert(QStringLiteral("rules"), rules);
    root.insert(QStringLiteral("pinLength"), m_pinLength);
    if (m_pausedUntil.isValid() && !m_pausedUntilRestart)
        root.insert(QStringLiteral("pausedUntil"), m_pausedUntil.toString(Qt::ISODateWithMs));
    root.insert(QStringLiteral("autostart"), false);
    root.insert(QStringLiteral("logLevel"), QStringLiteral("info"));

    const QString path = QDir(Settings::configDir()).filePath(QStringLiteral("lock.json"));
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        file.commit();
    }
}

void LockService::ensureDefaultRules()
{
    const QString systemRoot = qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"));
    const QString taskMgrPath = QDir::toNativeSeparators(
        QDir(systemRoot).filePath(QStringLiteral("System32/Taskmgr.exe")));
    const QString taskMgrKey = normalizePathKey(taskMgrPath);
    for (const LockRule &rule : m_rules) {
        if (rule.kind == QStringLiteral("exe") && normalizePathKey(rule.match) == taskMgrKey)
            return;
    }
    LockRule rule;
    rule.id = QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-'));
    rule.kind = QStringLiteral("exe");
    rule.match = taskMgrPath;
    rule.name = QStringLiteral("任务管理器");
    rule.enabled = true;
    m_rules.append(rule);
    saveSettings();
}

void LockService::setOverlayWindow(QQuickWindow *window)
{
    if (m_overlayWindow == window)
        return;
    if (m_overlayWindow)
        m_overlayWindow->removeEventFilter(this);
    m_overlayWindow = window;
    if (m_overlayWindow)
        m_overlayWindow->installEventFilter(this);
}

void LockService::setLockScreenWindow(QQuickWindow *window)
{
    if (m_lockScreenWindow == window)
        return;
    if (m_lockScreenWindow)
        m_lockScreenWindow->removeEventFilter(this);
    m_lockScreenWindow = window;
    if (m_lockScreenWindow)
        m_lockScreenWindow->installEventFilter(this);
}

void LockService::start()
{
    if (m_started)
        return;
    m_started = true;
    m_shuttingDown = false;
    s_active = this;
    if (!s_hook) {
        s_hook = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
            [](HWINEVENTHOOK, DWORD event, HWND hwnd, LONG, LONG, DWORD, DWORD) {
                if (event != EVENT_SYSTEM_FOREGROUND || !hwnd || !s_active)
                    return;
                QPointer<LockService> self(s_active);
                const HWND captured = hwnd;
                QMetaObject::invokeMethod(s_active, [self, captured]() {
                    if (self)
                        self->handleForeground(captured);
                }, Qt::QueuedConnection);
            },
            0, 0, WINEVENT_OUTOFCONTEXT);
    }
    if (m_fingerprintService)
        m_fingerprintService->refreshAvailability();
    m_tick.start();
}

void LockService::stop()
{
    if (!m_started && !m_shuttingDown)
        return;
    m_shuttingDown = true;
    m_started = false;
    m_tick.stop();
    if (s_active == this)
        s_active = nullptr;
    if (s_hook) {
        UnhookWinEvent(s_hook);
        s_hook = nullptr;
    }
    if (m_faceService)
        m_faceService->stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    hideOverlay();
    hideIdleLock();
}

bool LockService::configured() const
{
    return m_hasPin && m_pin.isValid();
}

bool LockService::paused() const
{
    if (m_pausedUntilRestart)
        return true;
    return m_pausedUntil.isValid() && m_pausedUntil > QDateTime::currentDateTime();
}

QString LockService::pauseText() const
{
    if (m_pausedUntilRestart)
        return QStringLiteral("直到重启");
    if (m_pausedUntil.isValid() && m_pausedUntil > QDateTime::currentDateTime())
        return QStringLiteral("至 ") + m_pausedUntil.toLocalTime().toString(QStringLiteral("HH:mm"));
    return {};
}

QString LockService::statusText() const
{
    if (!configured())
        return QStringLiteral("未设置");
    if (paused())
        return QStringLiteral("已暂停");
    if (m_overlayVisible)
        return QStringLiteral("已锁定");
    return QStringLiteral("待命");
}

QVariantList LockService::rules() const
{
    QVariantList out;
    for (const LockRule &rule : m_rules) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), rule.id);
        map.insert(QStringLiteral("kind"), rule.kind);
        map.insert(QStringLiteral("match"), rule.match);
        map.insert(QStringLiteral("name"), rule.name);
        map.insert(QStringLiteral("enabled"), rule.enabled);
        map.insert(QStringLiteral("hasOwnPin"), rule.pin.has_value());
        const bool hasFace = rule.face.has_value() && rule.face->isValid();
        map.insert(QStringLiteral("hasFace"), hasFace);
        map.insert(QStringLiteral("faceInherited"), !hasFace && m_face.isValid() && m_faceInheritMain);
        map.insert(QStringLiteral("faceUsable"), faceUsableForRule(rule));
        out.append(map);
    }
    return out;
}

int LockService::ruleCount() const
{
    return m_rules.size();
}

int LockService::enabledRuleCount() const
{
    int n = 0;
    for (const LockRule &rule : m_rules) {
        if (rule.enabled)
            ++n;
    }
    return n;
}

QString LockService::securityQuestion() const
{
    return m_question.question;
}

bool LockService::hasRecovery() const
{
    return m_hasRecovery;
}

QString LockService::overlayAppName() const
{
    return m_lockedRule ? m_lockedRule->name : QString();
}

QString LockService::overlayStage() const
{
    return stageName();
}

QString LockService::stageName() const
{
    switch (m_stage) {
    case Stage::Pin: return QStringLiteral("pin");
    case Stage::ResetQuestion: return QStringLiteral("question");
    case Stage::ResetRecovery: return QStringLiteral("recovery");
    case Stage::ResetNewPin: return QStringLiteral("newpin");
    }
    return QStringLiteral("pin");
}

void LockService::setActionError(const QString &error)
{
    if (m_actionError == error)
        return;
    m_actionError = error;
    emit changed();
}

bool LockService::addRule(const QString &kind, const QString &match, const QString &name)
{
    const QString k = (kind == QStringLiteral("package") || match.startsWith(QStringLiteral("package:")))
        ? QStringLiteral("package") : QStringLiteral("exe");
    QString m = match.trimmed();
    if (k == QStringLiteral("package") && m.startsWith(QStringLiteral("package:")))
        m = m.mid(8);
    if (m.isEmpty()) {
        setActionError(QStringLiteral("程序路径或包标识不能为空"));
        return false;
    }
    for (const LockRule &rule : m_rules) {
        if (rule.kind == k
            && (k == QStringLiteral("package")
                    ? rule.match.compare(m, Qt::CaseInsensitive) == 0
                    : normalizeMatchPath(rule.match).compare(normalizeMatchPath(m), Qt::CaseInsensitive) == 0)) {
            setActionError(QStringLiteral("该程序已在要锁的列表中"));
            return false;
        }
    }
    LockRule rule;
    rule.id = QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-'));
    rule.kind = k;
    rule.match = k == QStringLiteral("exe") ? QDir::toNativeSeparators(m) : m;
    rule.name = name.trimmed().isEmpty()
        ? (k == QStringLiteral("exe") ? QFileInfo(m).completeBaseName() : QStringLiteral("商店应用"))
        : name.trimmed();
    rule.enabled = true;
    m_rules.append(rule);
    clearActionError();
    saveSettings();
    emit changed();
    return true;
}

bool LockService::removeRule(const QString &id)
{
    for (int i = 0; i < m_rules.size(); ++i) {
        if (m_rules.at(i).id == id) {
            m_rules.removeAt(i);
            m_unlockedPids.remove(id);
            saveSettings();
            emit changed();
            return true;
        }
    }
    setActionError(QStringLiteral("规则不存在"));
    return false;
}

bool LockService::setRuleEnabled(const QString &id, bool enabled)
{
    for (LockRule &rule : m_rules) {
        if (rule.id == id) {
            if (rule.enabled == enabled)
                return true;
            rule.enabled = enabled;
            saveSettings();
            emit changed();
            return true;
        }
    }
    setActionError(QStringLiteral("规则不存在"));
    return false;
}

void LockService::pickExecutable()
{
    emit pickerRequested(QStringLiteral("openExecutable"), QString(), QString(),
                         QStringLiteral("lock.executable"));
}

QVariantList LockService::runningApps() const
{
    struct Entry { QString name, path, aumid; int pid = 0; };
    QList<Entry> entries;
    const DWORD selfPid = GetCurrentProcessId();
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto *list = reinterpret_cast<QList<Entry> *>(param);
        if (!IsWindowVisible(hwnd))
            return TRUE;
        wchar_t title[256];
        const int titleLen = GetWindowTextW(hwnd, title, 256);
        if (titleLen <= 0)
            return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == 0 || pid == GetCurrentProcessId())
            return TRUE;
        const QString path = winutil::processPath(pid);
        if (path.isEmpty())
            return TRUE;
        const QString fileName = QFileInfo(path).fileName();
        if (fileName.compare(QStringLiteral("ApplicationFrameHost.exe"), Qt::CaseInsensitive) == 0) {
            struct Hosted { DWORD pid = 0; QString path, aumid; } hosted;
            struct Ctx { const QList<Entry> *list; DWORD hostPid; Hosted *out; } ctx{list, pid, &hosted};
            EnumChildWindows(hwnd, [](HWND child, LPARAM p) -> BOOL {
                auto *c = reinterpret_cast<Ctx *>(p);
                DWORD childPid = 0;
                GetWindowThreadProcessId(child, &childPid);
                if (childPid == 0 || childPid == c->hostPid || childPid == GetCurrentProcessId())
                    return TRUE;
                const QString aumid = LockService::aumidForPid(childPid);
                if (aumid.isEmpty())
                    return TRUE;
                c->out->pid = static_cast<int>(childPid);
                c->out->path = winutil::processPath(childPid);
                c->out->aumid = aumid;
                return FALSE;
            }, reinterpret_cast<LPARAM>(&ctx));
            if (!hosted.aumid.isEmpty()) {
                Entry e;
                e.name = hosted.path.isEmpty() ? QStringLiteral("商店应用") : QFileInfo(hosted.path).completeBaseName();
                e.path = hosted.path;
                e.aumid = hosted.aumid;
                e.pid = static_cast<int>(hosted.pid);
                bool dup = false;
                for (const Entry &x : *list) {
                    if (x.aumid == e.aumid) { dup = true; break; }
                }
                if (!dup)
                    list->append(e);
            }
            return TRUE;
        }
        static const QStringList ignored = [] {
            QStringList out;
            for (const char *n : kIgnoredShellProcesses)
                out.append(QString::fromLatin1(n).toLower());
            return out;
        }();
        if (ignored.contains(fileName.toLower()))
            return TRUE;
        Entry e;
        e.name = QFileInfo(path).completeBaseName();
        e.path = path;
        e.pid = static_cast<int>(pid);
        for (const Entry &x : *list) {
            if (x.path.compare(e.path, Qt::CaseInsensitive) == 0) {
                return TRUE;
            }
        }
        list->append(e);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&entries));
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    QVariantList out;
    for (const Entry &e : entries) {
        QVariantMap map;
        map.insert(QStringLiteral("name"), e.name);
        map.insert(QStringLiteral("path"), e.path);
        map.insert(QStringLiteral("aumid"), e.aumid);
        map.insert(QStringLiteral("pid"), e.pid);
        map.insert(QStringLiteral("kind"), e.aumid.isEmpty() ? QStringLiteral("exe") : QStringLiteral("package"));
        map.insert(QStringLiteral("match"), e.aumid.isEmpty() ? e.path : e.aumid);
        out.append(map);
    }
    return out;
}

void LockService::simulateTarget(const QString &target, int pid)
{
    m_forcedTarget = true;
    LockRule rule;
    rule.id = QStringLiteral("forced");
    if (target.startsWith(QStringLiteral("package:"), Qt::CaseInsensitive)) {
        rule.kind = QStringLiteral("package");
        rule.match = target.mid(8);
        rule.name = QStringLiteral("商店应用");
    } else {
        rule.kind = QStringLiteral("exe");
        rule.match = target;
        rule.name = QFileInfo(target).completeBaseName();
    }
    ForegroundInfo info;
    info.hwnd = GetForegroundWindow();
    info.pid = pid;
    info.path = target;
    info.name = rule.name;
    info.valid = true;
    m_current = info;
    if (!isUnlocked(rule, info))
        showOverlay(rule, info.hwnd, pid);
}

void LockService::previewOverlay(const QString &appName)
{
    m_forcedTarget = true;
    LockRule rule;
    rule.id = QStringLiteral("preview");
    rule.kind = QStringLiteral("exe");
    rule.match = QStringLiteral("preview");
    rule.name = appName.trimmed().isEmpty() ? QStringLiteral("示例应用") : appName.trimmed();
    ForegroundInfo info;
    info.hwnd = GetForegroundWindow();
    info.pid = 0;
    info.path = rule.match;
    info.name = rule.name;
    info.valid = true;
    m_current = info;
    showOverlay(rule, info.hwnd, 0);
}

bool LockService::processGone(int pid)
{
    if (pid <= 0)
        return false;
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                           static_cast<DWORD>(pid));
    if (!h)
        return GetLastError() == ERROR_INVALID_PARAMETER;
    const bool gone = WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
    CloseHandle(h);
    return gone;
}

bool LockService::hasVisibleTopLevelWindow(int pid)
{
    struct Ctx { DWORD pid; bool found; } ctx{static_cast<DWORD>(pid), false};
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto *c = reinterpret_cast<Ctx *>(param);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != c->pid || !IsWindowVisible(hwnd))
            return TRUE;
        c->found = true;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

void LockService::pruneUnlocked()
{
    if (m_unlockedPids.isEmpty())
        return;
    QStringList drop;
    for (auto it = m_unlockedPids.cbegin(); it != m_unlockedPids.cend(); ++it) {
        if (it.value() <= 0)
            continue;
        if (processGone(it.value()) || !hasVisibleTopLevelWindow(it.value()))
            drop.append(it.key());
    }
    for (const QString &key : drop)
        m_unlockedPids.remove(key);
}

bool LockService::isUnlocked(const LockRule &rule, const ForegroundInfo &info)
{
    auto it = m_unlockedPids.find(rule.id);
    if (it == m_unlockedPids.end())
        return false;
    const int pid = it.value();
    if (pid <= 0)
        return true;
    if (info.pid > 0 && info.pid != pid)
        return false;
    if (processGone(pid) || !hasVisibleTopLevelWindow(pid)) {
        m_unlockedPids.erase(it);
        return false;
    }
    return true;
}

void LockService::beginUnlocked(const LockRule &rule, int pid)
{
    m_unlockedPids.insert(rule.id, pid > 0 ? pid : (m_lockedPid > 0 ? m_lockedPid : 0));
}

QString LockService::aumidForPid(DWORD pid)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h)
        return {};
    wchar_t buf[256];
    UINT len = 256;
    QString out;
    if (GetApplicationUserModelId(h, &len, buf) == ERROR_SUCCESS && len > 0)
        out = QString::fromWCharArray(buf, len);
    CloseHandle(h);
    return out;
}

LockService::ForegroundInfo LockService::resolveForeground(HWND hwnd) const
{
    ForegroundInfo info;
    if (!hwnd)
        return info;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == GetCurrentProcessId())
        return info;
    QString path = winutil::processPath(pid);
    QString name = path.isEmpty() ? QString() : QFileInfo(path).fileName();
    QString aumid = aumidForPid(pid);
    if (name.compare(QStringLiteral("ApplicationFrameHost.exe"), Qt::CaseInsensitive) == 0) {
        struct Ctx { const LockService *self; DWORD hostPid; ForegroundInfo *info; } ctx{
            this, pid, &info};
        EnumChildWindows(hwnd, [](HWND child, LPARAM param) -> BOOL {
            auto *c = reinterpret_cast<Ctx *>(param);
            DWORD childPid = 0;
            GetWindowThreadProcessId(child, &childPid);
            if (childPid == 0 || childPid == c->hostPid || childPid == GetCurrentProcessId())
                return TRUE;
            const QString childPath = winutil::processPath(childPid);
            const QString childAumid = LockService::aumidForPid(childPid);
            if (childAumid.isEmpty() && childPath.isEmpty())
                return TRUE;
            c->info->hwnd = child;
            c->info->pid = static_cast<int>(childPid);
            c->info->path = childPath;
            c->info->name = childPath.isEmpty() ? QString() : QFileInfo(childPath).fileName();
            c->info->aumid = childAumid;
            c->info->valid = true;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&ctx));
        if (info.valid)
            return info;
    }
    static const QStringList ignored = [] {
        QStringList out;
        for (const char *n : kIgnoredShellProcesses)
            out.append(QString::fromLatin1(n).toLower());
        return out;
    }();
    if (ignored.contains(name.toLower()) && aumid.isEmpty())
        return info;
    info.hwnd = hwnd;
    info.pid = static_cast<int>(pid);
    info.path = path;
    info.name = name;
    info.aumid = aumid;
    info.valid = true;
    return info;
}

bool LockService::isOwnProcessWindow(HWND hwnd)
{
    if (!hwnd)
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid == GetCurrentProcessId();
}
