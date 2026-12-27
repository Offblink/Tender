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
    if (m_idleLockVisible)
        m_lockScreenRevealed = true;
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

bool LockService::simulatePinInput(const QString &pin)
{
    if (!anySurfaceVisible() || m_stage != Stage::Pin)
        return false;
    if (m_idleLockVisible && m_idleLockStandbyCovered)
        return false;
    m_pinBuffer = pin;
    submitPinBuffer();
    return !anySurfaceVisible();
}

bool LockService::simulateLockScreenKey(int key, const QString &text, bool autoRepeat)
{
    if (!m_idleLockVisible || m_stage != Stage::Pin)
        return false;
    if (m_idleLockStandbyCovered)
        return true; // mirrors the eventFilter: covered keys are swallowed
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
