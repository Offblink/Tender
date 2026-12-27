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

namespace {

const char *kMatrixQuestion = "矩阵乘法的指数 \u03c9 的下界是多少？（填分数，如 a/b）";
// Display name shown on the idle lock screen (user preference: "Blinvo").
const char *kLockScreenName = "Blinvo";
const char *kPresetQuestions[] = {
    "矩阵乘法的指数 \u03c9 的下界是多少？（填分数，如 a/b）",
    "我小学的名字是？",
    "我最喜欢的城市是？",
    "我母亲的生日是几月几日？（如 0312）",
    "我人生中第一部手机是什么品牌？",
};

const char *const kIgnoredShellProcesses[] = {
    "explorer.exe",
    "ShellExperienceHost.exe",
    "StartMenuExperienceHost.exe",
    "SearchHost.exe",
    "LockApp.exe",
    "LogonUI.exe",
    "TextInputHost.exe",
    "dwm.exe",
    "ApplicationFrameHost.exe",
    "conhost.exe",
    "taskhostw.exe",
    "svchost.exe",
    "RuntimeBroker.exe",
    "dllhost.exe",
    "ctfmon.exe",
};

const char *const kCriticalProcesses[] = {
    "system", "registry", "smss", "csrss", "wininit", "services", "lsass", "winlogon",
};

QString guardKeyForRule(const LockRule &rule)
{
    return QStringLiteral("rule:") + rule.id;
}

bool isAsciiAlnum(QChar c)
{
    return c.unicode() < 128 && c.isLetterOrNumber();
}

QString normalizePathKey(const QString &path)
{
    return LockService::normalizeMatchPath(path).toLower();
}

} // namespace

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

QString LockService::matrixQuestion()
{
    return QString::fromUtf8(kMatrixQuestion);
}

QStringList LockService::questionPresets() const
{
    QStringList out;
    for (const char *q : kPresetQuestions)
        out.append(QString::fromUtf8(q));
    return out;
}

QByteArray LockService::derivePbkdf2(const QString &secret, const QByteArray &salt, int iterations)
{
    if (iterations <= 0)
        iterations = 200000;
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                     BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0)
        return {};
    const QByteArray password = secret.toUtf8();
    QByteArray out(32, 0);
    const NTSTATUS st = BCryptDeriveKeyPBKDF2(
        alg,
        reinterpret_cast<PUCHAR>(const_cast<char *>(password.constData())),
        static_cast<ULONG>(password.size()),
        reinterpret_cast<PUCHAR>(const_cast<char *>(salt.constData())),
        static_cast<ULONG>(salt.size()),
        static_cast<ULONGLONG>(iterations),
        reinterpret_cast<PUCHAR>(out.data()),
        static_cast<ULONG>(out.size()),
        0);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (st < 0)
        return {};
    return out;
}

LockPinRecord LockService::createRecord(const QString &secret)
{
    LockPinRecord record;
    record.algo = QStringLiteral("PBKDF2-SHA256");
    record.iterations = 200000;
    record.salt.resize(16);
    for (int i = 0; i < record.salt.size(); ++i)
        record.salt[i] = static_cast<char>(QRandomGenerator::system()->generate() & 0xFF);
    record.hash = derivePbkdf2(secret, record.salt, record.iterations);
    return record;
}

bool LockService::verifyRecord(const LockPinRecord &record, const QString &secret)
{
    if (!record.isValid())
        return false;
    const QByteArray actual = derivePbkdf2(secret, record.salt, record.iterations);
    if (actual.size() != record.hash.size() || actual.isEmpty())
        return false;
    unsigned char diff = 0;
    for (int i = 0; i < actual.size(); ++i)
        diff |= static_cast<unsigned char>(actual.at(i) ^ record.hash.at(i));
    return diff == 0;
}

QString LockService::normalizeRecovery(const QString &input)
{
    QString out;
    const QString trimmed = input.trimmed().toUpper();
    for (const QChar raw : trimmed) {
        QChar c = raw;
        if (c == QLatin1Char('O'))
            c = QLatin1Char('0');
        else if (c == QLatin1Char('I') || c == QLatin1Char('L'))
            c = QLatin1Char('1');
        if (c == QLatin1Char('-') || c == QLatin1Char(' ') || c == QLatin1Char('_'))
            continue;
        out.append(c);
    }
    return out;
}

QString LockService::normalizeAnswer(const QString &input)
{
    QString half;
    half.reserve(input.size());
    for (const QChar c : input) {
        if (c.unicode() == 0x3000)
            half.append(QLatin1Char(' '));
        else if (c.unicode() >= 0xFF01 && c.unicode() <= 0xFF5E)
            half.append(QChar(static_cast<ushort>(c.unicode() - 0xFEE0)));
        else
            half.append(c);
    }
    const QString trimmed = half.trimmed();
    QString collapsed;
    bool lastSpace = false;
    for (const QChar c : trimmed) {
        const bool isSpace = c.isSpace();
        if (isSpace) {
            if (!lastSpace)
                collapsed.append(QLatin1Char(' '));
        } else {
            collapsed.append(c);
        }
        lastSpace = isSpace;
    }
    return collapsed.toLower();
}

QString LockService::canonicalizeAnswer(const QString &question, const QString &answer)
{
    if (question == matrixQuestion()) {
        QString normalized = normalizeAnswer(answer);
        normalized.remove(QLatin1Char(' '));
        if (normalized == QStringLiteral("9/4") || normalized == QStringLiteral("2.25"))
            return QStringLiteral("9/4");
        return normalized;
    }
    return normalizeAnswer(answer);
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

bool LockService::parseRecord(const QJsonValue &value, LockPinRecord *out)
{
    if (!out || !value.isObject())
        return false;
    const QJsonObject obj = value.toObject();
    LockPinRecord record;
    record.algo = obj.value(QStringLiteral("algo")).toString(QStringLiteral("PBKDF2-SHA256"));
    record.iterations = obj.value(QStringLiteral("iterations")).toInt(200000);
    record.salt = QByteArray::fromBase64(obj.value(QStringLiteral("salt")).toString().toLatin1());
    record.hash = QByteArray::fromBase64(obj.value(QStringLiteral("hash")).toString().toLatin1());
    if (!record.isValid())
        return false;
    *out = record;
    return true;
}

QJsonObject LockService::recordJson(const LockPinRecord &record)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("algo"), record.algo);
    obj.insert(QStringLiteral("iterations"), record.iterations);
    obj.insert(QStringLiteral("salt"), QString::fromLatin1(record.salt.toBase64()));
    obj.insert(QStringLiteral("hash"), QString::fromLatin1(record.hash.toBase64()));
    return obj;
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
    m_idleLockTimeoutSec = 600;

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
        m_idleLockTimeoutSec = qBound(60, il.value(QStringLiteral("timeoutSec")).toInt(600), 86400);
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

// ---------------- Public state ----------------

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

bool LockService::validatePinString(const QString &pin) const
{
    if (pin.size() != m_pinLength)
        return false;
    for (const QChar c : pin) {
        if (!isAsciiAlnum(c))
            return false;
    }
    return true;
}

// ---------------- Security / rules invokables ----------------

bool LockService::completeSetup(const QString &pin, const QString &confirm,
                                const QString &question, const QString &answer)
{
    if (m_hasPin) {
        setActionError(QStringLiteral("PIN 已设置，请使用修改 PIN"));
        return false;
    }
    if (!validatePinString(pin)) {
        setActionError(QStringLiteral("PIN 需为 6 位数字或英文字母"));
        return false;
    }
    if (pin != confirm) {
        setActionError(QStringLiteral("两次输入不一致"));
        return false;
    }
    const QString q = question.trimmed();
    if (q.isEmpty()) {
        setActionError(QStringLiteral("请选择密保问题"));
        return false;
    }
    if (answer.trimmed().isEmpty()) {
        setActionError(QStringLiteral("答案不能为空"));
        return false;
    }
    m_pin = createRecord(pin);
    m_hasPin = true;
    LockPinRecord ans = createRecord(canonicalizeAnswer(q, answer));
    m_question.question = q;
    m_question.custom = !questionPresets().contains(q);
    m_question.iterations = ans.iterations;
    m_question.salt = ans.salt;
    m_question.hash = ans.hash;
    m_actionError.clear();
    saveSettings();
    emit changed();
    return true;
}

bool LockService::verifyPin(const QString &pin)
{
    if (!m_hasPin) {
        setActionError(QStringLiteral("尚未设置 PIN"));
        return false;
    }
    const QDateTime grantNow = QDateTime::currentDateTime();
    const bool faceGrant = m_mainFaceGrantUntil.isValid() && grantNow <= m_mainFaceGrantUntil;
    const bool fingerprintGrant =
        m_mainFingerprintGrantUntil.isValid() && grantNow <= m_mainFingerprintGrantUntil;
    if (pin.isEmpty() && (faceGrant || fingerprintGrant)) {
        m_mainFaceGrantUntil = QDateTime();
        m_mainFingerprintGrantUntil = QDateTime();
        m_guards[QStringLiteral("global")] = PinGuard();
        clearActionError();
        return true;
    }
    PinGuard &guard = m_guards[QStringLiteral("global")];
    if (guard.cooldownUntil > QDateTime::currentDateTime()) {
        const qint64 secs = QDateTime::currentDateTime().secsTo(guard.cooldownUntil);
        setActionError(QStringLiteral("尝试次数过多，请 %1 秒后再试。").arg(secs));
        return false;
    }
    if (verifyRecord(m_pin, pin)) {
        guard = PinGuard();
        clearActionError();
        return true;
    }
    ++guard.fails;
    if (guard.fails == 5)
        guard.cooldownUntil = QDateTime::currentDateTime().addSecs(30);
    else if (guard.fails >= 10)
        guard.cooldownUntil = QDateTime::currentDateTime().addSecs(300);
    if (guard.cooldownUntil > QDateTime::currentDateTime())
        setActionError(QStringLiteral("PIN 不正确，已锁定 %1 秒。")
                           .arg(QDateTime::currentDateTime().secsTo(guard.cooldownUntil)));
    else
        setActionError(QStringLiteral("PIN 不正确，还可尝试 %1 次。").arg(qMax(0, 5 - (guard.fails % 5))));
    return false;
}

bool LockService::changePin(const QString &oldPin, const QString &newPin, const QString &confirm)
{
    if (!verifyPin(oldPin))
        return false;
    if (!validatePinString(newPin)) {
        setActionError(QStringLiteral("PIN 需为 6 位数字或英文字母"));
        return false;
    }
    if (newPin != confirm) {
        setActionError(QStringLiteral("两次输入不一致"));
        return false;
    }
    m_pin = createRecord(newPin);
    saveSettings();
    clearActionError();
    emit changed();
    return true;
}

bool LockService::setSecurityQuestion(const QString &question, const QString &answer)
{
    if (!configured()) {
        setActionError(QStringLiteral("尚未设置 PIN"));
        return false;
    }
    const QString q = question.trimmed();
    if (q.isEmpty() || answer.trimmed().isEmpty()) {
        setActionError(QStringLiteral("问题与答案不能为空"));
        return false;
    }
    LockPinRecord rec = createRecord(canonicalizeAnswer(q, answer));
    m_question.question = q;
    m_question.custom = !questionPresets().contains(q);
    m_question.iterations = rec.iterations;
    m_question.salt = rec.salt;
    m_question.hash = rec.hash;
    saveSettings();
    clearActionError();
    emit changed();
    return true;
}

void LockService::regenerateRecovery()
{
    static const QString alphabet = QStringLiteral("0123456789ABCDEFGHJKMNPQRSTVWXYZ");
    QString code;
    for (int i = 0; i < 8; ++i)
        code.append(alphabet.at(QRandomGenerator::system()->bounded(alphabet.size())));
    m_recovery = createRecord(normalizeRecovery(code));
    m_hasRecovery = true;
    m_lastRecoveryCode = code;
    saveSettings();
    emit changed();
}

void LockService::clearRecoveryCode()
{
    if (m_lastRecoveryCode.isEmpty())
        return;
    m_lastRecoveryCode.clear();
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

bool LockService::setRulePin(const QString &id, const QString &pin)
{
    for (LockRule &rule : m_rules) {
        if (rule.id != id)
            continue;
        if (pin.trimmed().isEmpty()) {
            rule.pin.reset();
        } else {
            if (!validatePinString(pin)) {
                setActionError(QStringLiteral("独立 PIN 需为 6 位数字或英文字母"));
                return false;
            }
            rule.pin = createRecord(pin);
        }
        saveSettings();
        clearActionError();
        emit changed();
        return true;
    }
    setActionError(QStringLiteral("规则不存在"));
    return false;
}

bool LockService::pause(int minutes, const QString &pin)
{
    if (!verifyPin(pin))
        return false;
    if (minutes > 0) {
        m_pausedUntil = QDateTime::currentDateTime().addSecs(minutes * 60);
        m_pausedUntilRestart = false;
    } else {
        m_pausedUntil = QDateTime();
        m_pausedUntilRestart = true;
    }
    if (m_overlayVisible)
        hideOverlay();
    saveSettings();
    emit changed();
    return true;
}

bool LockService::resume(const QString &pin)
{
    if (!verifyPin(pin))
        return false;
    m_pausedUntil = QDateTime();
    m_pausedUntilRestart = false;
    m_lastForeground = nullptr;
    saveSettings();
    emit changed();
    return true;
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

// ---------------- Overlay flow ----------------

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

HWND LockService::overlayHwnd() const
{
    if (!m_overlayWindow)
        return nullptr;
    return reinterpret_cast<HWND>(m_overlayWindow->winId());
}

void LockService::updateSurfaceGeometry(QQuickWindow *window)
{
    if (!window)
        return;
    QRect vg;
    for (QScreen *screen : QGuiApplication::screens())
        vg = vg.united(screen->geometry());
    if (vg.isEmpty())
        vg = QRect(0, 0, 1920, 1080);
    window->setGeometry(vg);
    const QScreen *primary = QGuiApplication::primaryScreen();
    const QRect pg = primary ? primary->geometry() : vg;
    m_overlayCenterX = pg.center().x() - vg.x();
    m_overlayCenterY = pg.center().y() - vg.y();
    m_lockScreenOriginX = pg.x() - vg.x();
    m_lockScreenOriginY = pg.y() - vg.y();
    m_lockScreenPrimaryWidth = pg.width();
    m_lockScreenPrimaryHeight = pg.height();
}

void LockService::updateOverlayGeometry()
{
    updateSurfaceGeometry(m_overlayWindow);
}

QQuickWindow *LockService::activeSurfaceWindow() const
{
    if (m_idleLockVisible && m_lockScreenWindow)
        return m_lockScreenWindow;
    if (m_overlayVisible && m_overlayWindow)
        return m_overlayWindow;
    return nullptr;
}

void LockService::forceOverlayForeground()
{
    QQuickWindow *surface = activeSurfaceWindow();
    if (!surface)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(surface->winId());
    if (!hwnd)
        return;
    const HWND fg = GetForegroundWindow();
    DWORD fgThread = 0;
    if (fg)
        fgThread = GetWindowThreadProcessId(fg, nullptr);
    const DWORD cur = GetCurrentThreadId();
    const bool attached = fgThread && fgThread != cur
        && AttachThreadInput(cur, fgThread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (attached)
        AttachThreadInput(cur, fgThread, FALSE);
    if (m_stage == Stage::Pin)
        SetFocus(hwnd);
    surface->requestActivate();
}

void LockService::reassertOverlay()
{
    QQuickWindow *surface = activeSurfaceWindow();
    if (!surface)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(surface->winId());
    if (!hwnd)
        return;
    if (GetForegroundWindow() != hwnd)
        forceOverlayForeground();
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void LockService::showOverlay(const LockRule &rule, HWND targetHwnd, int pid)
{
    if (!m_overlayWindow) {
        qWarning("LockService: overlay window is not available");
        return;
    }
    if (m_overlayVisible)
        return;
    m_lockedRule = rule;
    m_lockedHwnd = targetHwnd;
    m_lockedPid = pid;
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_overlayVisible = true;

    // Prepare the new lock's state (rule name, face/fingerprint scanning)
    // BEFORE the window becomes visible. The show() + foreground handoff can
    // block for hundreds of ms while the target app is still busy starting;
    // the hidden window keeps its last presented frame until QML renders the
    // new one, so state set after show() lets the previous lock's last frame
    // (e.g. the "matched" check mark) linger on screen, then flip to scanning.
    updateOverlayGeometry();
    m_faceVerifyTarget.clear();
    m_faceOverlayMode = false;
    m_faceIdleMode = false;
    if (faceUsableForRule(rule)) {
        startFaceVerify(rule.id, true, templatesForRule(rule));
    } else {
        m_faceVerifyActive = false;
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
    }
    emit faceChanged();
    cancelFingerprintVerify();
    if (fingerprintUsable()) {
        startFingerprintVerify(FingerprintMode::AppOverlay);
    } else {
        m_fingerprintMode = FingerprintMode::None;
        emit fingerprintChanged();
    }
    emit overlayChanged();

    m_overlayWindow->show();
    m_overlayWindow->raise();
    m_lastForeground = GetForegroundWindow();

    forceOverlayForeground();
    emit overlayVisibleChanged();
    emit changed();
}

void LockService::hideOverlay()
{
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    const bool wasVisible = m_overlayVisible;
    m_overlayVisible = false;
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_lockedRule.reset();
    m_lockedHwnd = nullptr;
    m_lockedPid = 0;
    m_mainFaceGrantUntil = QDateTime();
    m_mainFingerprintGrantUntil = QDateTime();
    m_faceSuccessIdle = false;
    m_fingerprintSuccessTimer.stop();
    m_fingerprintRetryTimer.stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    if (!m_fingerprintState.isEmpty() && m_fingerprintState != QStringLiteral("idle")) {
        m_fingerprintState = QStringLiteral("idle");
        m_fingerprintStatusText.clear();
        emit fingerprintChanged();
    } else {
        m_fingerprintState = QStringLiteral("idle");
        m_fingerprintStatusText.clear();
    }
    if (m_faceVerifyActive || m_faceOverlayMode) {
        stopFaceVerifyWorker();
        m_faceVerifyActive = false;
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
        emit faceChanged();
    }
    if (wasVisible) {
        emit overlayVisibleChanged();
        emit overlayChanged();
        emit changed();
        // Hide one frame later so Qt Quick repaints the reset (neutral)
        // state first. A hidden window keeps its last presented frame, and
        // the next lock's show() would otherwise flash that frame — e.g. the
        // "matched" check mark left by this unlock — for as long as the
        // foreground handoff blocks on a still-starting target app.
        if (m_overlayWindow && m_overlayWindow->isVisible()) {
            m_overlayWindow->update();
            QPointer<QQuickWindow> win(m_overlayWindow);
            QTimer::singleShot(40, this, [this, win]() {
                if (win && !m_overlayVisible && win->isVisible())
                    win->hide();
            });
        }
    } else if (m_overlayWindow) {
        // keep state consistent even if the window was already hidden
    }
}

void LockService::handleForeground(HWND hwnd)
{
    if (!m_started || m_shuttingDown || m_forcedTarget)
        return;
    m_lastForeground = hwnd;
    if (m_idleLockVisible) {
        reassertOverlay();
        return;
    }
    if (!configured() && !m_forcedTarget)
        return;
    if (paused()) {
        if (m_overlayVisible)
            hideOverlay();
        return;
    }
    if (m_overlayVisible) {
        if (isOwnProcessWindow(hwnd)) {
            if (hwnd != overlayHwnd())
                reassertOverlay();
            return;
        }
        // The target app or another window stole foreground: keep the overlay and take focus back.
        const ForegroundInfo next = resolveForeground(hwnd);
        if (next.valid)
            m_current = next;
        reassertOverlay();
        if (m_lockedPid > 0 && processGone(m_lockedPid))
            hideOverlay();
        return;
    }
    if (isOwnProcessWindow(hwnd))
        return;
    if (closingActive())
        return;
    pruneUnlocked();
    m_current = resolveForeground(hwnd);
    if (!m_current.valid)
        return;
    refreshLock();
}

void LockService::refreshLock()
{
    if (!m_started || m_shuttingDown || m_forcedTarget)
        return;
    if (m_idleLockVisible)
        return;
    if (!configured() || paused() || m_overlayVisible || !m_current.valid)
        return;
    for (const LockRule &rule : m_rules) {
        if (!rule.enabled)
            continue;
        bool hit = false;
        if (rule.kind == QStringLiteral("package"))
            hit = packageMatches(rule.match, m_current.aumid);
        else
            hit = exeMatches(rule.match, m_current.path);
        if (!hit)
            continue;
        if (isUnlocked(rule, m_current))
            return;
        showOverlay(rule, m_current.hwnd, m_current.pid);
        return;
    }
}

void LockService::onTick()
{
    if (!m_started || m_shuttingDown)
        return;
    const bool nowPaused = paused();
    if (m_wasPaused && !nowPaused)
        m_lastForeground = nullptr;
    if (nowPaused != m_wasPaused) {
        m_wasPaused = nowPaused;
        emit changed();
    }
    if (nowPaused) {
        if (m_overlayVisible)
            hideOverlay();
        return;
    }
    if (m_idleLockVisible) {
        reassertOverlay();
        return;
    }
    if (!configured() && !m_forcedTarget)
        return;
    if (m_forcedTarget) {
        if (m_overlayVisible)
            reassertOverlay();
        return;
    }
    const HWND fg = GetForegroundWindow();
    if (m_overlayVisible) {
        if (m_lockedPid > 0 && processGone(m_lockedPid)) {
            hideOverlay();
            return;
        }
        if (fg != overlayHwnd())
            reassertOverlay();
        if (const HWND hwnd = overlayHwnd()) {
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return;
    }
    if (!m_closing.ruleId.isEmpty()) {
        closingActive();
        return;
    }
    if (fg && fg != m_lastForeground) {
        m_lastForeground = fg;
        handleForeground(fg);
    }
}

bool LockService::closingActive()
{
    if (m_closing.ruleId.isEmpty())
        return false;
    if (m_closing.pid <= 0 || processGone(m_closing.pid)) {
        if (m_closing.pid <= 0 || m_current.pid == m_closing.pid)
            m_current = ForegroundInfo();
        m_closing = ClosingState();
        m_lastForeground = nullptr;
        if (m_overlayVisible)
            hideOverlay();
        return false;
    }
    if (QDateTime::currentDateTime() >= m_closing.until) {
        m_closing = ClosingState();
        m_lastForeground = nullptr;
        return false;
    }
    if (m_overlayVisible)
        hideOverlay();
    return true;
}

void LockService::closeProcessWindows(int pid)
{
    struct Ctx { DWORD pid; } ctx{static_cast<DWORD>(pid)};
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto *c = reinterpret_cast<Ctx *>(param);
        DWORD wpid = 0;
        GetWindowThreadProcessId(hwnd, &wpid);
        if (wpid != c->pid)
            return TRUE;
        if (!PostMessageW(hwnd, WM_CLOSE, 0, 0))
            EndTask(hwnd, FALSE, FALSE);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
}

void LockService::exitLockedApp()
{
    if (!m_lockedRule)
        return;
    const LockRule rule = *m_lockedRule;
    const int pid = m_lockedPid;
    if (pid > 0)
        closeProcessWindows(pid);
    m_unlockedPids.remove(rule.id);
    if (pid > 0) {
        m_closing.ruleId = rule.id;
        m_closing.pid = pid;
        m_closing.until = QDateTime::currentDateTime().addSecs(10);
    }
    hideOverlay();
    emit changed();
}

void LockService::reassertOverlayFocus()
{
    reassertOverlay();
}

// ---------------- Overlay input ----------------

bool LockService::eventFilter(QObject *watched, QEvent *event)
{
    const bool watchedOverlay = watched == m_overlayWindow && m_overlayVisible;
    const bool watchedLockScreen = watched == m_lockScreenWindow && m_idleLockVisible;
    if ((watchedOverlay || watchedLockScreen) && event->type() == QEvent::KeyPress
        && m_stage == Stage::Pin) {
        auto *ke = static_cast<QKeyEvent *>(event);
        return handlePinKeyPress(ke, watchedLockScreen);
    }
    return QObject::eventFilter(watched, event);
}

bool LockService::handlePinKeyPress(QKeyEvent *ke, bool lockScreenSurface)
{
    if (ke->isAutoRepeat())
        return true;
    const int key = ke->key();
    if (key == Qt::Key_Space && lockScreenSurface) {
        // Idle lock screen shortcut: Space starts every usable biometric factor,
        // exactly like clicking the indicator (never on the app-lock overlay,
        // which starts recognition automatically).
        beginLockScreenVerify();
        return true;
    }
    if (m_faceVerifyActive && (m_faceOverlayMode || m_faceIdleMode))
        cancelFaceVerify();
    if (m_fingerprintVerifyActive
        && (m_fingerprintMode == FingerprintMode::AppOverlay
            || m_fingerprintMode == FingerprintMode::IdleLock))
        cancelFingerprintVerify();
    if (key == Qt::Key_Backspace) {
        if (!m_pinBuffer.isEmpty()) {
            m_pinBuffer.chop(1);
            emit overlayChanged();
        }
        return true;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        submitPinBuffer();
        return true;
    }
    if (key == Qt::Key_Escape)
        return true;
    const QString text = ke->text();
    if (text.size() == 1) {
        const QChar c = text.at(0);
        if (isAsciiAlnum(c)) {
            if (m_pinBuffer.size() < m_pinLength) {
                m_pinBuffer.append(c);
                emit overlayChanged();
                if (m_pinBuffer.size() >= m_pinLength)
                    submitPinBuffer();
            }
            return true;
        }
    }
    return true;
}

bool LockService::verifyRulePin(const LockRule &rule, const QString &pin, QString *error)
{
    PinGuard &guard = m_guards[guardKeyForRule(rule)];
    const QDateTime now = QDateTime::currentDateTime();
    if (guard.cooldownUntil > now) {
        *error = QStringLiteral("尝试次数过多，请 %1 秒后再试。")
                     .arg(now.secsTo(guard.cooldownUntil));
        return false;
    }
    const LockPinRecord *target = rule.pin ? &*rule.pin : (m_hasPin ? &m_pin : nullptr);
    if (target && verifyRecord(*target, pin)) {
        guard = PinGuard();
        error->clear();
        return true;
    }
    ++guard.fails;
    if (guard.fails == 5)
        guard.cooldownUntil = now.addSecs(30);
    else if (guard.fails >= 10)
        guard.cooldownUntil = now.addSecs(300);
    if (guard.cooldownUntil > now) {
        *error = QStringLiteral("PIN 不正确，已锁定 %1 秒。")
                     .arg(now.secsTo(guard.cooldownUntil));
    } else {
        *error = QStringLiteral("PIN 不正确，还可尝试 %1 次。")
                     .arg(qMax(0, 5 - (guard.fails % 5)));
    }
    return false;
}

void LockService::submitPinBuffer()
{
    if (!anySurfaceVisible() || m_stage != Stage::Pin)
        return;
    if (m_idleLockVisible) {
        if (m_pinBuffer.size() != m_pinLength) {
            m_overlayError = QStringLiteral("请输入完整 %1 位 PIN。").arg(m_pinLength);
            ++m_shakeTick;
            emit overlayChanged();
            return;
        }
        if (!verifyPin(m_pinBuffer)) {
            m_overlayError = m_actionError;
            m_actionError.clear();
            m_pinBuffer.clear();
            ++m_shakeTick;
            emit overlayChanged();
            emit changed();
            return;
        }
        m_pinBuffer.clear();
        m_overlayError.clear();
        hideIdleLock();
        return;
    }
    if (!m_lockedRule)
        return;
    if (m_pinBuffer.size() != m_pinLength) {
        m_overlayError = QStringLiteral("请输入完整 %1 位 PIN。").arg(m_pinLength);
        ++m_shakeTick;
        emit overlayChanged();
        return;
    }
    QString error;
    if (!verifyRulePin(*m_lockedRule, m_pinBuffer, &error)) {
        m_overlayError = error;
        m_pinBuffer.clear();
        ++m_shakeTick;
        emit overlayChanged();
        return;
    }
    const LockRule rule = *m_lockedRule;
    beginUnlocked(rule, m_lockedPid);
    hideOverlay();
}

void LockService::forgotPin()
{
    if (!anySurfaceVisible() || m_stage != Stage::Pin)
        return;
    if (!m_question.isValid()) {
        m_overlayError = QStringLiteral("没有设置密保问题，无法在锁定时重置。");
        ++m_shakeTick;
        emit overlayChanged();
        return;
    }
    PinGuard &guard = m_guards[QStringLiteral("answer")];
    if (guard.cooldownUntil > QDateTime::currentDateTime()) {
        m_overlayError = QStringLiteral("尝试次数过多，请 %1 秒后再试。")
                             .arg(QDateTime::currentDateTime().secsTo(guard.cooldownUntil));
        emit overlayChanged();
        return;
    }
    m_stage = Stage::ResetQuestion;
    m_overlayQuestion = m_question.question;
    m_overlayError.clear();
    m_pinBuffer.clear();
    // Reset stages hide the biometric indicator: stop any recognition the
    // user started with a click (camera / fingerprint sensor must not linger).
    if (m_faceVerifyActive)
        cancelFaceVerify();
    if (m_fingerprintVerifyActive)
        cancelFingerprintVerify();
    emit overlayChanged();
}

void LockService::recoveryRequest()
{
    if (!anySurfaceVisible())
        return;
    if (!m_hasRecovery) {
        m_overlayError = QStringLiteral("没有可用的恢复码。");
        emit overlayChanged();
        return;
    }
    m_stage = Stage::ResetRecovery;
    m_overlayError.clear();
    emit overlayChanged();
}

bool LockService::verifyAnswer(const QString &answer, QString *error)
{
    PinGuard &guard = m_guards[QStringLiteral("answer")];
    const QDateTime now = QDateTime::currentDateTime();
    if (guard.cooldownUntil > now) {
        *error = QStringLiteral("尝试次数过多，请 %1 秒后再试。").arg(now.secsTo(guard.cooldownUntil));
        return false;
    }
    const QString canonical = canonicalizeAnswer(m_question.question, answer);
    LockPinRecord record;
    record.iterations = m_question.iterations;
    record.salt = m_question.salt;
    record.hash = m_question.hash;
    if (verifyRecord(record, canonical)) {
        guard = PinGuard();
        error->clear();
        return true;
    }
    ++guard.fails;
    if (guard.fails >= 5)
        guard.cooldownUntil = now.addSecs(300);
    if (guard.cooldownUntil > now)
        *error = QStringLiteral("答案不正确，已锁定 %1 秒。").arg(now.secsTo(guard.cooldownUntil));
    else
        *error = QStringLiteral("答案不正确。");
    return false;
}

bool LockService::verifyRecoveryCode(const QString &code, QString *error)
{
    PinGuard &guard = m_guards[QStringLiteral("recovery")];
    const QDateTime now = QDateTime::currentDateTime();
    if (guard.cooldownUntil > now) {
        *error = QStringLiteral("尝试次数过多，请 %1 秒后再试。").arg(now.secsTo(guard.cooldownUntil));
        return false;
    }
    if (!m_hasRecovery || !verifyRecord(m_recovery, normalizeRecovery(code))) {
        ++guard.fails;
        if (guard.fails >= 5)
            guard.cooldownUntil = now.addSecs(300);
        if (guard.cooldownUntil > now)
            *error = QStringLiteral("恢复码不正确，已锁定 %1 秒。").arg(now.secsTo(guard.cooldownUntil));
        else
            *error = QStringLiteral("恢复码不正确。");
        return false;
    }
    guard = PinGuard();
    error->clear();
    return true;
}

void LockService::submitAnswer(const QString &answer)
{
    if (!anySurfaceVisible() || m_stage != Stage::ResetQuestion)
        return;
    if (answer.trimmed().isEmpty()) {
        m_overlayError = QStringLiteral("答案不能为空。");
        emit overlayChanged();
        return;
    }
    QString error;
    if (!verifyAnswer(answer, &error)) {
        m_overlayError = error;
        ++m_shakeTick;
        emit overlayChanged();
        return;
    }
    m_stage = Stage::ResetNewPin;
    m_overlayError.clear();
    emit overlayChanged();
}

void LockService::submitRecovery(const QString &code)
{
    if (!anySurfaceVisible() || m_stage != Stage::ResetRecovery)
        return;
    if (code.trimmed().isEmpty()) {
        m_overlayError = QStringLiteral("恢复码不能为空。");
        emit overlayChanged();
        return;
    }
    QString error;
    if (!verifyRecoveryCode(code, &error)) {
        m_overlayError = error;
        ++m_shakeTick;
        emit overlayChanged();
        return;
    }
    m_stage = Stage::ResetNewPin;
    m_overlayError.clear();
    emit overlayChanged();
}

void LockService::cancelReset()
{
    if (!anySurfaceVisible())
        return;
    m_stage = Stage::Pin;
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_pinBuffer.clear();
    emit overlayChanged();
}

void LockService::resetPinForRule(const LockRule &rule, const QString &newPin)
{
    if (rule.pin) {
        for (LockRule &r : m_rules) {
            if (r.id == rule.id) {
                r.pin = createRecord(newPin);
                break;
            }
        }
    } else {
        m_pin = createRecord(newPin);
        m_pinLength = newPin.size();
    }
    m_guards.remove(guardKeyForRule(rule));
}

void LockService::submitNewPin(const QString &pin, const QString &confirm)
{
    if (!anySurfaceVisible() || m_stage != Stage::ResetNewPin)
        return;
    if (!validatePinString(pin)) {
        m_overlayError = QStringLiteral("PIN 需为 6 位数字或英文字母。");
        emit overlayChanged();
        return;
    }
    if (pin != confirm) {
        m_overlayError = QStringLiteral("两次输入不一致。");
        emit overlayChanged();
        return;
    }
    if (m_idleLockVisible) {
        // Idle lock only ever resets the main PIN; rule-specific PINs stay untouched.
        m_pin = createRecord(pin);
        m_pinLength = pin.size();
        m_guards.remove(QStringLiteral("global"));
        saveSettings();
        m_overlayError.clear();
        hideIdleLock();
        return;
    }
    if (!m_lockedRule)
        return;
    const LockRule rule = *m_lockedRule;
    resetPinForRule(rule, pin);
    saveSettings();
    beginUnlocked(rule, m_lockedPid);
    m_overlayError.clear();
    hideOverlay();
}

// ---------------- Face recognition (convenience factor) ----------------

namespace {
bool isFaceTerminalState(const QString &state)
{
    return state == QStringLiteral("matched") || state == QStringLiteral("mismatch")
        || state == QStringLiteral("timeout") || state == QStringLiteral("unavailable")
        || state == QStringLiteral("error") || state == QStringLiteral("done");
}
} // namespace

FaceTemplateSet LockService::templatesForRule(const LockRule &rule) const
{
    if (rule.face && rule.face->isValid())
        return *rule.face;
    if (m_faceInheritMain && m_face.isValid())
        return m_face;
    return FaceTemplateSet();
}

bool LockService::faceUsableForRule(const LockRule &rule) const
{
    return m_faceModelReady && m_faceEnabled && m_faceCameraAvailable
        && templatesForRule(rule).isValid();
}

bool LockService::faceMainUsable() const
{
    return configured() && m_faceModelReady && m_faceEnabled && m_faceCameraAvailable
        && m_face.isValid();
}

bool LockService::faceModelDownloading() const
{
    return m_faceModelDownloader && m_faceModelDownloader->active();
}

int LockService::faceModelProgress() const
{
    return m_faceModelDownloader ? m_faceModelDownloader->progress() : 0;
}

QString LockService::faceModelStatusText() const
{
    if (m_faceModelReady)
        return QStringLiteral("人脸模型已就绪");
    if (!m_faceModelDownloader)
        return QStringLiteral("首次使用人脸识别将下载人脸模型（约 39 MB）");
    if (m_faceModelDownloader->active())
        return m_faceModelDownloader->statusText();
    if (!m_faceModelDownloader->errorText().isEmpty())
        return m_faceModelDownloader->errorText();
    return QStringLiteral("首次使用人脸识别将下载人脸模型（约 39 MB）");
}

void LockService::downloadFaceModels()
{
    if (m_faceModelReady) {
        emit faceChanged();
        return;
    }
    if (!m_faceModelDownloader)
        return;
    m_faceModelDownloader->start();
    emit faceChanged();
}

void LockService::cancelFaceModelDownload()
{
    m_faceDownloadPendingEnroll = false;
    if (m_faceModelDownloader && m_faceModelDownloader->active())
        m_faceModelDownloader->cancel();
    if (m_enrolling) {
        m_enrolling = false;
        m_faceEnrollStage = -1;
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
    }
    emit faceChanged();
}

bool LockService::overlayFaceUsable() const
{
    return m_overlayVisible && m_stage == Stage::Pin && m_lockedRule
        && faceUsableForRule(*m_lockedRule);
}

bool LockService::lockScreenFaceUsable() const
{
    return m_idleLockVisible && m_stage == Stage::Pin && faceMainUsable();
}

void LockService::stopFaceVerifyWorker()
{
    if (m_faceService)
        m_faceService->stop();
}

void LockService::startFaceVerify(const QString &targetId, bool overlayMode,
                                  const FaceTemplateSet &templates)
{
    if (!m_faceService || !templates.isValid())
        return;
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    m_mainFaceGrantUntil = QDateTime();
    m_faceVerifyTarget = targetId;
    m_faceOverlayMode = overlayMode;
    m_faceIdleMode = m_idleLockVisible && !overlayMode;
    m_faceVerifyActive = true;
    m_faceState = QStringLiteral("starting");
    m_faceStatusText = overlayMode ? QStringLiteral("正在启动人脸识别…")
                                   : QStringLiteral("正在启动人脸识别…");
    emit faceChanged();
    m_faceService->beginVerify(templates);
}

void LockService::beginFaceVerify(const QString &targetId)
{
    if (!m_faceService)
        return;
    if (targetId.isEmpty()) {
        if (!faceMainUsable()) {
            m_faceVerifyActive = false;
            m_faceState = QStringLiteral("idle");
            m_faceStatusText.clear();
            emit faceChanged();
            return;
        }
        m_faceVerifyTarget.clear();
        m_faceOverlayMode = false;
        startFaceVerify(QString(), false, m_face);
        return;
    }
    for (const LockRule &rule : m_rules) {
        if (rule.id != targetId)
            continue;
        if (!faceUsableForRule(rule))
            return;
        startFaceVerify(rule.id, m_lockedRule && m_lockedRule->id == rule.id,
                        templatesForRule(rule));
        return;
    }
}

void LockService::retryFaceVerify()
{
    if (!m_faceService)
        return;
    if (m_faceOverlayMode) {
        if (!m_overlayVisible || !m_lockedRule || m_stage != Stage::Pin)
            return;
        startFaceVerify(m_lockedRule->id, true, templatesForRule(*m_lockedRule));
        return;
    }
    if (m_faceIdleMode) {
        if (!m_idleLockVisible || m_stage != Stage::Pin)
            return;
        startFaceVerify(QString(), false, m_face);
        return;
    }
    if (!faceMainUsable()) {
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
        emit faceChanged();
        return;
    }
    m_faceVerifyTarget.clear();
    startFaceVerify(QString(), false, m_face);
}

void LockService::cancelFaceVerify()
{
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    if (m_faceService)
        m_faceService->stop();
    m_faceVerifyActive = false;
    m_faceState = QStringLiteral("idle");
    m_faceStatusText.clear();
    emit faceChanged();
}

void LockService::clearFaceGrant()
{
    m_mainFaceGrantUntil = QDateTime();
}

void LockService::beginFaceEnroll(const QString &targetId)
{
    if (!m_faceService)
        return;
    if (!configured()) {
        m_faceState = QStringLiteral("error");
        m_faceStatusText = QStringLiteral("请先设置 PIN");
        emit faceChanged();
        return;
    }
    if (!targetId.isEmpty()) {
        bool found = false;
        for (const LockRule &rule : m_rules) {
            if (rule.id == targetId) {
                found = true;
                break;
            }
        }
        if (!found) {
            m_faceState = QStringLiteral("error");
            m_faceStatusText = QStringLiteral("规则不存在");
            emit faceChanged();
            return;
        }
    }
    if (m_faceService)
        m_faceService->stop();
    m_faceVerifyActive = false;
    m_faceEnrollTarget = targetId;
    m_faceEnrollStage = 0;
    m_faceEnrollCaptured = 0;
    m_enrolling = true;
    if (!m_faceCameraAvailable) {
        m_enrolling = false;
        m_faceState = QStringLiteral("unavailable");
        m_faceStatusText = QStringLiteral("未检测到摄像头");
        emit faceChanged();
        return;
    }
    if (!m_faceModelReady) {
        m_faceDownloadPendingEnroll = true;
        m_faceState = QStringLiteral("downloading");
        m_faceStatusText = QStringLiteral("首次使用，正在下载人脸模型…");
        emit faceChanged();
        if (m_faceModelDownloader)
            m_faceModelDownloader->start();
        return;
    }
    m_faceState = QStringLiteral("starting");
    m_faceStatusText = QStringLiteral("正在启动摄像头…");
    emit faceChanged();
    m_faceService->beginEnroll();
}

void LockService::cancelFaceEnroll()
{
    const bool downloadingEnroll =
        m_faceDownloadPendingEnroll || m_faceState == QStringLiteral("downloading");
    if (m_enrolling || downloadingEnroll || m_faceState == QStringLiteral("enrolling")
        || m_faceState == QStringLiteral("starting")) {
        if (m_faceService)
            m_faceService->stop();
        if (downloadingEnroll && m_faceModelDownloader
            && m_faceModelDownloader->active()) {
            m_faceModelDownloader->cancel();
        }
        m_faceDownloadPendingEnroll = false;
        m_enrolling = false;
        m_faceEnrollStage = -1;
        m_faceEnrollTarget.clear();
        m_faceEnrollCaptured = 0;
        m_faceState = QStringLiteral("idle");
        m_faceStatusText.clear();
        emit faceChanged();
    }
}

void LockService::deleteFace(const QString &targetId)
{
    if (targetId.isEmpty()) {
        m_face = FaceTemplateSet();
        if (m_faceOverlayMode && m_lockedRule) {
            const bool stillUsable = faceUsableForRule(*m_lockedRule);
            if (!stillUsable && m_faceVerifyActive) {
                stopFaceVerifyWorker();
                m_faceVerifyActive = false;
                m_faceState = QStringLiteral("idle");
                m_faceStatusText.clear();
            }
        }
    } else {
        for (LockRule &rule : m_rules) {
            if (rule.id == targetId) {
                rule.face.reset();
                break;
            }
        }
    }
    saveSettings();
    emit changed();
    emit faceChanged();
}

void LockService::setFaceEnabled(bool enabled)
{
    if (m_faceEnabled == enabled)
        return;
    m_faceEnabled = enabled;
    if (!enabled) {
        if (m_faceVerifyActive) {
            stopFaceVerifyWorker();
            m_faceVerifyActive = false;
            m_faceState = QStringLiteral("idle");
            m_faceStatusText.clear();
        }
    } else if (!m_faceModelReady) {
        bool hasTemplate = m_face.isValid();
        for (const LockRule &rule : m_rules) {
            if (rule.face && rule.face->isValid())
                hasTemplate = true;
        }
        if (hasTemplate && m_faceModelDownloader)
            m_faceModelDownloader->start();
    }
    saveSettings();
    emit changed();
    emit faceChanged();
}

void LockService::setFaceInheritMain(bool inherit)
{
    if (m_faceInheritMain == inherit)
        return;
    m_faceInheritMain = inherit;
    saveSettings();
    emit changed();
    emit faceChanged();
}

bool LockService::setFaceTemplates(const QString &targetId, const QVector<QVector<float>> &templates)
{
    FaceTemplateSet set;
    set.templates = FaceTemplates::normalizeTemplates(templates);
    if (!set.isValid())
        return false;
    if (targetId.isEmpty()) {
        m_face = set;
    } else {
        bool found = false;
        for (LockRule &rule : m_rules) {
            if (rule.id == targetId) {
                rule.face = set;
                found = true;
                break;
            }
        }
        if (!found)
            return false;
    }
    saveSettings();
    emit changed();
    emit faceChanged();
    return true;
}

void LockService::onFaceState(const QString &state, const QString &text)
{
    if (m_enrolling) {
        if (state == QStringLiteral("done")) {
            m_enrolling = false;
            m_faceState = state;
            m_faceStatusText = text;
            emit faceChanged();
            return;
        }
        // During enrollment, timeout/mismatch names don't apply; errors end enrollment.
        m_faceState = state;
        m_faceStatusText = text;
        if (state == QStringLiteral("error") || state == QStringLiteral("unavailable")) {
            m_enrolling = false;
            m_faceVerifyActive = false;
            m_faceEnrollStage = -1;
        }
        emit faceChanged();
        return;
    }
    m_faceState = state;
    m_faceStatusText = text;
    if ((isFaceTerminalState(state) && state != QStringLiteral("matched"))
        || state == QStringLiteral("idle"))
        m_faceVerifyActive = false;
    emit faceChanged();
}

void LockService::onFaceVerified(float similarity)
{
    Q_UNUSED(similarity);
    if (!m_faceVerifyActive)
        return;
    m_faceVerifyActive = false;
    // Hold the matched ("check") state briefly before unlocking / granting
    // so the UI can show the check mark in place of the smiley.
    constexpr int kFaceSuccessHoldMs = 650;
    m_faceSuccessPending = true;
    m_faceSuccessOverlay = m_faceOverlayMode;
    m_faceSuccessIdle = m_faceIdleMode;
    m_faceSuccessRuleId = m_lockedRule ? m_lockedRule->id : QString();
    m_faceSuccessPid = m_lockedPid;
    m_faceSuccessTimer.start(kFaceSuccessHoldMs);
}

void LockService::finishFaceSuccess()
{
    if (!m_faceSuccessPending)
        return;
    m_faceSuccessPending = false;
    if (m_faceSuccessOverlay) {
        if (!m_overlayVisible || m_stage != Stage::Pin || !m_lockedRule
            || m_lockedRule->id != m_faceSuccessRuleId)
            return;
        const LockRule rule = *m_lockedRule;
        const int pid = m_faceSuccessPid;
        m_guards.remove(guardKeyForRule(rule));
        beginUnlocked(rule, pid);
        hideOverlay();
        return;
    }
    if (m_faceSuccessIdle) {
        if (!m_idleLockVisible || m_stage != Stage::Pin)
            return;
        m_guards.remove(QStringLiteral("global"));
        hideIdleLock();
        return;
    }
    m_mainFaceGrantUntil = QDateTime::currentDateTime().addSecs(15);
    emit faceGranted();
}

void LockService::onFaceEnrollStage(int stage, const QString &message, int captured)
{
    m_faceEnrollStage = stage;
    m_faceEnrollCaptured = captured;
    if (!message.isEmpty())
        m_faceStatusText = message;
    emit faceChanged();
}

void LockService::onFaceEnrollDone(const QVector<QVector<float>> &templates)
{
    const QString target = m_faceEnrollTarget;
    const FaceTemplateSet set = [&]() {
        FaceTemplateSet s;
        s.templates = FaceTemplates::normalizeTemplates(templates);
        return s;
    }();
    if (!set.isValid())
        return;
    if (target.isEmpty()) {
        m_face = set;
    } else {
        for (LockRule &rule : m_rules) {
            if (rule.id == target) {
                rule.face = set;
                break;
            }
        }
    }
    m_enrolling = false;
    saveSettings();
    emit changed();
    emit faceChanged();
}

// ---------------- Fingerprint factor ----------------

bool LockService::fingerprintAvailable() const
{
    if (!m_fingerprintService)
        return false;
    const FingerprintService::Availability a = m_fingerprintService->availability();
    return a.serviceRunning && a.devicePresent;
}

bool LockService::fingerprintEnrolled() const
{
    return m_fingerprintService && m_fingerprintService->availability().enrolled;
}

bool LockService::fingerprintUsable() const
{
    return m_fingerprintEnabled && fingerprintAvailable() && fingerprintEnrolled();
}

bool LockService::overlayFingerprintUsable() const
{
    return m_overlayVisible && m_stage == Stage::Pin && m_lockedRule && fingerprintUsable();
}

bool LockService::lockScreenFingerprintUsable() const
{
    return m_idleLockVisible && m_stage == Stage::Pin && fingerprintUsable();
}

void LockService::startFingerprintVerify(FingerprintMode mode)
{
    if (!m_fingerprintService || !fingerprintUsable())
        return;
    if (m_fingerprintVerifyActive)
        return;
    m_fingerprintRetryTimer.stop();
    m_fingerprintSuccessTimer.stop();
    if (mode == FingerprintMode::OwnerModal)
        m_mainFingerprintGrantUntil = QDateTime();
    m_fingerprintMode = mode;
    m_fingerprintVerifyActive = true;
    m_fingerprintState = QStringLiteral("starting");
    m_fingerprintStatusText = QStringLiteral("正在启动指纹验证…");
    emit fingerprintChanged();
    m_fingerprintService->beginVerify();
}

void LockService::beginFingerprintVerify()
{
    if (!fingerprintUsable()) {
        m_fingerprintVerifyActive = false;
        m_fingerprintState = QStringLiteral("idle");
        m_fingerprintStatusText.clear();
        emit fingerprintChanged();
        return;
    }
    if (m_fingerprintService && m_fingerprintService->verifying()) {
        m_fingerprintService->stop();
        m_fingerprintVerifyActive = false;
    }
    startFingerprintVerify(FingerprintMode::OwnerModal);
}

void LockService::retryFingerprintVerify()
{
    FingerprintMode mode = FingerprintMode::OwnerModal;
    if (m_overlayVisible && m_stage == Stage::Pin)
        mode = FingerprintMode::AppOverlay;
    else if (m_idleLockVisible && m_stage == Stage::Pin)
        mode = FingerprintMode::IdleLock;
    if (!fingerprintUsable()) {
        m_fingerprintVerifyActive = false;
        m_fingerprintState = QStringLiteral("idle");
        m_fingerprintStatusText.clear();
        emit fingerprintChanged();
        return;
    }
    m_fingerprintRetryTimer.stop();
    if (m_fingerprintService && m_fingerprintService->verifying())
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    startFingerprintVerify(mode);
}

void LockService::beginLockScreenVerify()
{
    if (!m_idleLockVisible || m_stage != Stage::Pin)
        return;
    ++m_lockScreenVerifyStarts;
    if (faceMainUsable()) {
        if (m_faceVerifyActive)
            stopFaceVerifyWorker();
        m_faceSuccessTimer.stop();
        m_faceSuccessPending = false;
        m_faceVerifyActive = false;
        m_faceVerifyTarget.clear();
        m_faceOverlayMode = false;
        startFaceVerify(QString(), false, m_face);
    }
    if (fingerprintUsable()) {
        if (m_fingerprintService && m_fingerprintService->verifying())
            m_fingerprintService->stop();
        m_fingerprintRetryTimer.stop();
        m_fingerprintVerifyActive = false;
        startFingerprintVerify(FingerprintMode::IdleLock);
    }
}

void LockService::cancelFingerprintVerify()
{
    m_fingerprintSuccessTimer.stop();
    m_fingerprintRetryTimer.stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    m_fingerprintState = QStringLiteral("idle");
    m_fingerprintStatusText.clear();
    emit fingerprintChanged();
}

void LockService::clearFingerprintGrant()
{
    m_mainFingerprintGrantUntil = QDateTime();
}

void LockService::setFingerprintEnabled(bool enabled)
{
    if (m_fingerprintEnabled == enabled)
        return;
    m_fingerprintEnabled = enabled;
    if (!enabled) {
        cancelFingerprintVerify();
    } else if (m_overlayVisible && m_stage == Stage::Pin
               && fingerprintUsable() && !m_fingerprintVerifyActive) {
        startFingerprintVerify(FingerprintMode::AppOverlay);
    }
    saveSettings();
    emit changed();
    emit fingerprintChanged();
}

void LockService::onFingerprintState(const QString &state, const QString &text)
{
    m_fingerprintState = state;
    m_fingerprintStatusText = text;
    if (state != QStringLiteral("matched") && state != QStringLiteral("starting")
        && state != QStringLiteral("scanning")) {
        m_fingerprintVerifyActive = false;
    }
    emit fingerprintChanged();
    if (state == QStringLiteral("mismatch") && fingerprintUsable()
        && (m_fingerprintMode == FingerprintMode::OwnerModal
            || (anySurfaceVisible() && m_stage == Stage::Pin))) {
        m_fingerprintRetryTimer.start(800);
    }
}

void LockService::onFingerprintRetryTimeout()
{
    if (!fingerprintUsable())
        return;
    if (m_fingerprintMode == FingerprintMode::OwnerModal) {
        if (!m_fingerprintVerifyActive)
            startFingerprintVerify(FingerprintMode::OwnerModal);
        return;
    }
    if (m_overlayVisible && m_stage == Stage::Pin) {
        if (!m_fingerprintVerifyActive)
            startFingerprintVerify(FingerprintMode::AppOverlay);
        return;
    }
    if (m_idleLockVisible && m_stage == Stage::Pin) {
        if (!m_fingerprintVerifyActive)
            startFingerprintVerify(FingerprintMode::IdleLock);
        return;
    }
}

void LockService::onFingerprintVerified()
{
    if (!m_fingerprintVerifyActive)
        return;
    m_fingerprintVerifyActive = false;
    m_fingerprintRetryTimer.stop();
    m_fingerprintSuccessMode = m_fingerprintMode;
    m_fingerprintSuccessRuleId = m_lockedRule ? m_lockedRule->id : QString();
    m_fingerprintSuccessPid = m_lockedPid;
    constexpr int kFingerprintSuccessHoldMs = 650;
    m_fingerprintSuccessTimer.start(kFingerprintSuccessHoldMs);
}

void LockService::finishFingerprintSuccess()
{
    const FingerprintMode mode = m_fingerprintSuccessMode;
    m_fingerprintSuccessMode = FingerprintMode::None;
    if (mode == FingerprintMode::AppOverlay) {
        if (!m_overlayVisible || m_stage != Stage::Pin || !m_lockedRule
            || m_lockedRule->id != m_fingerprintSuccessRuleId)
            return;
        if (m_faceVerifyActive && (m_faceOverlayMode || m_faceIdleMode))
            cancelFaceVerify();
        const LockRule rule = *m_lockedRule;
        const int pid = m_fingerprintSuccessPid;
        m_guards.remove(guardKeyForRule(rule));
        beginUnlocked(rule, pid);
        hideOverlay();
        return;
    }
    if (mode == FingerprintMode::IdleLock) {
        if (!m_idleLockVisible || m_stage != Stage::Pin)
            return;
        if (m_faceVerifyActive && m_faceIdleMode)
            cancelFaceVerify();
        m_guards.remove(QStringLiteral("global"));
        hideIdleLock();
        return;
    }
    if (mode == FingerprintMode::OwnerModal) {
        if (m_faceVerifyActive && !m_faceOverlayMode && !m_faceIdleMode)
            cancelFaceVerify();
        m_mainFingerprintGrantUntil = QDateTime::currentDateTime().addSecs(15);
        emit fingerprintGranted();
    }
}

// ---------------- Idle lock screen ----------------

QString LockService::lockScreenUserInitial() const
{
    const QString name = m_lockScreenUserName.trimmed();
    if (name.isEmpty())
        return QStringLiteral("T");
    return name.left(1).toUpper();
}

void LockService::setIdleLockEnabled(bool enabled)
{
    if (m_idleLockEnabled == enabled)
        return;
    m_idleLockEnabled = enabled;
    saveSettings();
    emit changed();
}

void LockService::setIdleLockTimeoutSec(int seconds)
{
    const int clamped = qBound(60, seconds, 86400);
    if (m_idleLockTimeoutSec == clamped)
        return;
    m_idleLockTimeoutSec = clamped;
    saveSettings();
    emit changed();
}

void LockService::captureLockBackground()
{
    // Snapshot the current virtual desktop before the lock window covers it.
    // Kept in memory only; never written to disk.
    QImage image;
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw > 0 && vh > 0) {
        HDC screen = GetDC(nullptr);
        if (screen) {
            HDC mem = CreateCompatibleDC(screen);
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = vw;
            bi.bmiHeader.biHeight = -vh;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bmp && bits) {
                HGDIOBJ old = SelectObject(mem, bmp);
                if (BitBlt(mem, 0, 0, vw, vh, screen, vx, vy, SRCCOPY | CAPTUREBLT)) {
                    image = QImage(vw, vh, QImage::Format_RGB32);
                    if (!image.isNull())
                        std::memcpy(image.bits(), bits, static_cast<size_t>(vw) * vh * 4);
                }
                SelectObject(mem, old);
            }
            if (bmp)
                DeleteObject(bmp);
            DeleteDC(mem);
            ReleaseDC(nullptr, screen);
        }
    }
    if (image.isNull()) {
        wchar_t path[MAX_PATH]{};
        if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, path, 0) && path[0]) {
            const QImage wall(QString::fromWCharArray(path));
            if (!wall.isNull())
                image = wall;
        }
    }
    if (image.isNull()) {
        // Last resort: a non-black gradient so the lock screen never goes pure black.
        image = QImage(64, 64, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            const int r = 27 + (42 - 27) * y / 63;
            const int g = 26 + (39 - 26) * y / 63;
            const int b = 34 + (51 - 34) * y / 63;
            for (int x = 0; x < image.width(); ++x)
                line[x] = qRgb(r, g, b);
        }
    }
    m_lockBackground = image;
    ++m_lockBackgroundToken;
    emit lockScreenBackgroundChanged();
}

bool LockService::showIdleLock()
{
    return showIdleLockInternal(true);
}

void LockService::previewIdleLock()
{
    showIdleLockInternal(false);
}

bool LockService::showIdleLockInternal(bool requireConfigured)
{
    if (m_idleLockVisible)
        return true;
    if (m_overlayVisible)
        return false;
    if (requireConfigured && !configured())
        return false;
    if (m_lockScreenWindow) {
        captureLockBackground();
        updateSurfaceGeometry(m_lockScreenWindow);
    }
    m_lockScreenUserName = QString::fromUtf8(kLockScreenName);
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_idleLockVisible = true;

    // The idle lock screen is a lock, not an app-access prompt: unlike the
    // app-lock overlay it must never start face / fingerprint recognition on
    // its own (camera + sensor stay off). Recognition begins only when the
    // user clicks the biometric indicator (beginLockScreenVerify()).
    // Reset the state BEFORE the window becomes visible so the first frame
    // is this idle lock, not the hidden window's last presented frame.
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    m_faceSuccessIdle = false;
    if (m_faceService)
        m_faceService->stop();
    m_faceVerifyActive = false;
    m_faceIdleMode = false;
    m_faceOverlayMode = false;
    m_faceState = QStringLiteral("idle");
    m_faceStatusText.clear();
    emit faceChanged();

    m_fingerprintRetryTimer.stop();
    m_fingerprintSuccessTimer.stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    m_fingerprintState = QStringLiteral("idle");
    m_fingerprintStatusText.clear();
    emit fingerprintChanged();

    m_lastForeground = nullptr;
    if (m_lockScreenWindow) {
        m_lockScreenWindow->show();
        m_lockScreenWindow->raise();
    }
    forceOverlayForeground();
    emit idleLockVisibleChanged();
    emit overlayChanged();
    emit changed();
    emit lockScreenBackgroundChanged();
    return true;
}

void LockService::hideIdleLock()
{
    if (!m_idleLockVisible)
        return;
    m_faceSuccessTimer.stop();
    m_faceSuccessPending = false;
    m_faceSuccessIdle = false;
    m_fingerprintSuccessTimer.stop();
    m_fingerprintRetryTimer.stop();
    if (m_faceService)
        m_faceService->stop();
    if (m_fingerprintService)
        m_fingerprintService->stop();
    m_faceVerifyActive = false;
    m_faceIdleMode = false;
    m_faceState = QStringLiteral("idle");
    m_faceStatusText.clear();
    m_fingerprintVerifyActive = false;
    m_fingerprintMode = FingerprintMode::None;
    m_fingerprintState = QStringLiteral("idle");
    m_fingerprintStatusText.clear();
    m_idleLockVisible = false;
    m_stage = Stage::Pin;
    m_pinBuffer.clear();
    m_overlayError.clear();
    m_overlayQuestion.clear();
    m_mainFaceGrantUntil = QDateTime();
    m_mainFingerprintGrantUntil = QDateTime();
    m_lastForeground = nullptr;
    emit idleLockVisibleChanged();
    emit overlayChanged();
    emit changed();
    emit faceChanged();
    emit fingerprintChanged();
    // Hide one frame later so Qt Quick repaints the reset state first; the
    // hidden window's retained frame would otherwise (e.g. the "matched"
    // check mark) flash when the lock screen is shown again.
    if (m_lockScreenWindow && m_lockScreenWindow->isVisible()) {
        m_lockScreenWindow->update();
        QPointer<QQuickWindow> win(m_lockScreenWindow);
        QTimer::singleShot(40, this, [this, win]() {
            if (win && !m_idleLockVisible && win->isVisible())
                win->hide();
        });
    }
}

// ---------------- Test / debug helpers ----------------

bool LockService::simulatePinInput(const QString &pin)
{
    if (!anySurfaceVisible() || m_stage != Stage::Pin)
        return false;
    m_pinBuffer = pin;
    submitPinBuffer();
    return !anySurfaceVisible();
}

bool LockService::simulateLockScreenKey(int key, const QString &text, bool autoRepeat)
{
    if (!m_idleLockVisible || m_stage != Stage::Pin)
        return false;
    QKeyEvent ke(QEvent::KeyPress, key, Qt::NoModifier, text, autoRepeat);
    return handlePinKeyPress(&ke, true);
}

void LockService::debugGrantOwnerFace()
{
    m_mainFaceGrantUntil = QDateTime::currentDateTime().addSecs(15);
}

void LockService::debugGrantOwnerFingerprint()
{
    m_mainFingerprintGrantUntil = QDateTime::currentDateTime().addSecs(15);
}
