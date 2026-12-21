#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

#include "core/NearbyCrypto.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace {

struct AlgHandle {
    BCRYPT_ALG_HANDLE handle = nullptr;
    ~AlgHandle()
    {
        if (handle)
            BCryptCloseAlgorithmProvider(handle, 0);
    }
};

struct KeyHandle {
    BCRYPT_KEY_HANDLE handle = nullptr;
    ~KeyHandle()
    {
        if (handle)
            BCryptDestroyKey(handle);
    }
};

struct HashHandle {
    BCRYPT_HASH_HANDLE handle = nullptr;
    ~HashHandle()
    {
        if (handle)
            BCryptDestroyHash(handle);
    }
};

struct SecretHandle {
    BCRYPT_SECRET_HANDLE handle = nullptr;
    ~SecretHandle()
    {
        if (handle)
            BCryptDestroySecret(handle);
    }
};

bool ntSuccess(NTSTATUS status)
{
    return status >= 0;
}

bool openAlg(LPCWSTR algorithm, ULONG flags, AlgHandle *out)
{
    return ntSuccess(BCryptOpenAlgorithmProvider(&out->handle, algorithm, nullptr, flags));
}

QByteArray hashOnce(const QByteArray &data, const QByteArray &hmacKey, bool useHmac)
{
    AlgHandle alg;
    if (!openAlg(BCRYPT_SHA256_ALGORITHM, useHmac ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0, &alg))
        return {};
    DWORD objectLength = 0;
    DWORD resultLength = 0;
    if (!ntSuccess(BCryptGetProperty(alg.handle, BCRYPT_OBJECT_LENGTH,
                                     reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength),
                                     &resultLength, 0)))
        return {};
    QByteArray object(int(objectLength), Qt::Uninitialized);
    HashHandle hash;
    if (!ntSuccess(BCryptCreateHash(alg.handle, &hash.handle,
                                    reinterpret_cast<PUCHAR>(object.data()), DWORD(object.size()),
                                    useHmac ? reinterpret_cast<PUCHAR>(const_cast<char *>(hmacKey.constData()))
                                            : nullptr,
                                    useHmac ? ULONG(hmacKey.size()) : 0, 0)))
        return {};
    if (!data.isEmpty()) {
        if (!ntSuccess(BCryptHashData(hash.handle,
                                      reinterpret_cast<PUCHAR>(const_cast<char *>(data.constData())),
                                      ULONG(data.size()), 0)))
            return {};
    }
    QByteArray out(32, Qt::Uninitialized);
    if (!ntSuccess(BCryptFinishHash(hash.handle, reinterpret_cast<PUCHAR>(out.data()),
                                    UINT(out.size()), 0)))
        return {};
    return out;
}

bool importKey(BCRYPT_ALG_HANDLE alg, LPCWSTR blobType, const QByteArray &blob, KeyHandle *out)
{
    if (blob.isEmpty())
        return false;
    return ntSuccess(BCryptImportKeyPair(alg, nullptr, blobType, &out->handle,
                                         reinterpret_cast<PUCHAR>(const_cast<char *>(blob.constData())),
                                         ULONG(blob.size()), 0));
}

bool openAesGcm(const QByteArray &key, AlgHandle *alg, KeyHandle *keyHandle)
{
    if (key.size() != 32)
        return false;
    if (!openAlg(BCRYPT_AES_ALGORITHM, 0, alg))
        return false;
    if (!ntSuccess(BCryptSetProperty(alg->handle, BCRYPT_CHAINING_MODE,
                                     reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
                                     sizeof(BCRYPT_CHAIN_MODE_GCM), 0)))
        return false;
    return ntSuccess(BCryptGenerateSymmetricKey(alg->handle, &keyHandle->handle, nullptr, 0,
                                                reinterpret_cast<PUCHAR>(const_cast<char *>(key.constData())),
                                                ULONG(key.size()), 0));
}

constexpr char kCrockford[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

} // namespace

QByteArray NearbyCrypto::randomBytes(int length)
{
    if (length <= 0)
        return {};
    QByteArray out(length, Qt::Uninitialized);
    if (!ntSuccess(BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(out.data()), ULONG(length),
                                   BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        return {};
    return out;
}

NearbyCrypto::Sha256::Sha256()
{
    AlgHandle alg;
    if (!openAlg(BCRYPT_SHA256_ALGORITHM, 0, &alg))
        return;
    DWORD objectLength = 0;
    DWORD resultLength = 0;
    if (!ntSuccess(BCryptGetProperty(alg.handle, BCRYPT_OBJECT_LENGTH,
                                     reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength),
                                     &resultLength, 0)))
        return;
    m_object = QByteArray(int(objectLength), Qt::Uninitialized);
    BCRYPT_HASH_HANDLE hashHandle = nullptr;
    if (!ntSuccess(BCryptCreateHash(alg.handle, &hashHandle,
                                    reinterpret_cast<PUCHAR>(m_object.data()),
                                    DWORD(m_object.size()), nullptr, 0, 0)))
        return;
    m_alg = alg.handle;
    alg.handle = nullptr; // ownership moved to this object
    m_hash = hashHandle;
}

NearbyCrypto::Sha256::~Sha256()
{
    if (m_hash)
        BCryptDestroyHash(static_cast<BCRYPT_HASH_HANDLE>(m_hash));
    if (m_alg)
        BCryptCloseAlgorithmProvider(static_cast<BCRYPT_ALG_HANDLE>(m_alg), 0);
}

void NearbyCrypto::Sha256::update(const QByteArray &data)
{
    if (!m_hash || m_finished || data.isEmpty())
        return;
    BCryptHashData(static_cast<BCRYPT_HASH_HANDLE>(m_hash),
                   reinterpret_cast<PUCHAR>(const_cast<char *>(data.constData())),
                   ULONG(data.size()), 0);
}

QByteArray NearbyCrypto::Sha256::finish()
{
    if (!m_hash || m_finished)
        return {};
    m_finished = true;
    QByteArray out(32, Qt::Uninitialized);
    if (!ntSuccess(BCryptFinishHash(static_cast<BCRYPT_HASH_HANDLE>(m_hash),
                                    reinterpret_cast<PUCHAR>(out.data()), UINT(out.size()), 0)))
        return {};
    return out;
}

QByteArray NearbyCrypto::sha256(const QByteArray &data)
{
    Sha256 hash;
    if (!hash.isValid())
        return {};
    hash.update(data);
    return hash.finish();
}

QByteArray NearbyCrypto::hmacSha256(const QByteArray &key, const QByteArray &data)
{
    return hashOnce(data, key, true);
}

QByteArray NearbyCrypto::hkdfSha256(const QByteArray &ikm, const QByteArray &salt,
                                    const QByteArray &info, int outputLength)
{
    if (outputLength <= 0 || outputLength > 255 * 32)
        return {};
    const QByteArray actualSalt = salt.isEmpty() ? QByteArray(32, '\0') : salt;
    const QByteArray prk = hmacSha256(actualSalt, ikm);
    if (prk.size() != 32)
        return {};
    QByteArray okm;
    okm.reserve(outputLength);
    QByteArray previous;
    quint8 counter = 1;
    while (okm.size() < outputLength) {
        QByteArray input;
        input.reserve(previous.size() + info.size() + 1);
        input.append(previous);
        input.append(info);
        input.append(char(counter));
        previous = hmacSha256(prk, input);
        if (previous.size() != 32)
            return {};
        const int need = std::min(previous.size(), outputLength - okm.size());
        okm.append(previous.constData(), need);
        ++counter;
    }
    return okm;
}

QString NearbyCrypto::base32Encode(const QByteArray &data)
{
    QString out;
    out.reserve((data.size() * 8 + 4) / 5);
    quint32 buffer = 0;
    int bits = 0;
    for (char c : data) {
        buffer = (buffer << 8) | quint8(c);
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            out.append(QLatin1Char(kCrockford[(buffer >> bits) & 0x1F]));
        }
    }
    if (bits > 0) {
        out.append(QLatin1Char(kCrockford[(buffer << (5 - bits)) & 0x1F]));
    }
    return out;
}

QByteArray NearbyCrypto::base32Decode(const QString &text, bool *ok)
{
    if (ok)
        *ok = true;
    QByteArray out;
    quint32 buffer = 0;
    int bits = 0;
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if (u == '-' || u == ' ' || u == '\t' || u == '\r' || u == '\n')
            continue;
        QChar upper = ch.toUpper();
        if (upper == QLatin1Char('I') || upper == QLatin1Char('L'))
            upper = QLatin1Char('1');
        else if (upper == QLatin1Char('O'))
            upper = QLatin1Char('0');
        int value = -1;
        for (int i = 0; i < 32; ++i) {
            if (upper == QLatin1Char(kCrockford[i])) {
                value = i;
                break;
            }
        }
        if (value < 0) {
            if (ok)
                *ok = false;
            return {};
        }
        buffer = (buffer << 5) | quint32(value);
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            out.append(char((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

QString NearbyCrypto::generateToken(int chars)
{
    const int bitCount = chars * 5;
    const int byteCount = (bitCount + 7) / 8;
    const QByteArray random = randomBytes(byteCount);
    if (random.size() != byteCount)
        return {};
    QString out;
    out.reserve(chars);
    int buffer = 0;
    int bits = 0;
    for (char c : random) {
        buffer = (buffer << 8) | quint8(c);
        bits += 8;
        while (bits >= 5 && out.size() < chars) {
            bits -= 5;
            out.append(QLatin1Char(kCrockford[(buffer >> bits) & 0x1F]));
        }
    }
    // Mask excess high bits already consumed left to right; generated chars are
    // exactly chars long whenever byteCount*8 >= chars*5 (always true).
    return out.left(chars);
}

bool NearbyCrypto::generateEcdsaP256(KeyPair *out, QString *error)
{
    if (!out)
        return false;
    AlgHandle alg;
    if (!openAlg(BCRYPT_ECDSA_P256_ALGORITHM, 0, &alg)) {
        if (error)
            *error = QStringLiteral("打开 ECDSA 算法失败");
        return false;
    }
    KeyHandle key;
    if (!ntSuccess(BCryptGenerateKeyPair(alg.handle, &key.handle, 256, 0))
        || !ntSuccess(BCryptFinalizeKeyPair(key.handle, 0))) {
        if (error)
            *error = QStringLiteral("生成 ECDSA 密钥失败");
        return false;
    }
    ULONG publicLength = 0;
    if (!ntSuccess(BCryptExportKey(key.handle, nullptr, BCRYPT_ECCPUBLIC_BLOB, nullptr, 0,
                                   &publicLength, 0))) {
        if (error)
            *error = QStringLiteral("导出公钥长度失败");
        return false;
    }
    QByteArray publicBlob(int(publicLength), Qt::Uninitialized);
    if (!ntSuccess(BCryptExportKey(key.handle, nullptr, BCRYPT_ECCPUBLIC_BLOB,
                                   reinterpret_cast<PUCHAR>(publicBlob.data()), publicLength,
                                   &publicLength, 0))) {
        if (error)
            *error = QStringLiteral("导出公钥失败");
        return false;
    }
    ULONG privateLength = 0;
    if (!ntSuccess(BCryptExportKey(key.handle, nullptr, BCRYPT_ECCPRIVATE_BLOB, nullptr, 0,
                                   &privateLength, 0))) {
        if (error)
            *error = QStringLiteral("导出私钥长度失败");
        return false;
    }
    QByteArray privateBlob(int(privateLength), Qt::Uninitialized);
    if (!ntSuccess(BCryptExportKey(key.handle, nullptr, BCRYPT_ECCPRIVATE_BLOB,
                                   reinterpret_cast<PUCHAR>(privateBlob.data()), privateLength,
                                   &privateLength, 0))) {
        if (error)
            *error = QStringLiteral("导出私钥失败");
        return false;
    }
    out->publicBlob = publicBlob;
    out->privateBlob = privateBlob;
    return true;
}

QByteArray NearbyCrypto::ecdsaSign(const QByteArray &privateBlob, const QByteArray &message,
                                   QString *error)
{
    AlgHandle alg;
    if (!openAlg(BCRYPT_ECDSA_P256_ALGORITHM, 0, &alg)) {
        if (error)
            *error = QStringLiteral("打开 ECDSA 算法失败");
        return {};
    }
    KeyHandle key;
    if (!importKey(alg.handle, BCRYPT_ECCPRIVATE_BLOB, privateBlob, &key)) {
        if (error)
            *error = QStringLiteral("导入 ECDSA 私钥失败");
        return {};
    }
    const QByteArray digest = sha256(message);
    if (digest.size() != 32) {
        if (error)
            *error = QStringLiteral("哈希失败");
        return {};
    }
    ULONG signatureLength = 0;
    if (!ntSuccess(BCryptSignHash(key.handle, nullptr,
                                  reinterpret_cast<PUCHAR>(const_cast<char *>(digest.constData())),
                                  ULONG(digest.size()), nullptr, 0, &signatureLength, 0))) {
        if (error)
            *error = QStringLiteral("ECDSA 签名长度失败");
        return {};
    }
    QByteArray signature(int(signatureLength), Qt::Uninitialized);
    if (!ntSuccess(BCryptSignHash(key.handle, nullptr,
                                  reinterpret_cast<PUCHAR>(const_cast<char *>(digest.constData())),
                                  ULONG(digest.size()), reinterpret_cast<PUCHAR>(signature.data()),
                                  signatureLength, &signatureLength, 0))) {
        if (error)
            *error = QStringLiteral("ECDSA 签名失败");
        return {};
    }
    return signature;
}

bool NearbyCrypto::ecdsaVerify(const QByteArray &publicBlob, const QByteArray &message,
                               const QByteArray &signature)
{
    if (publicBlob.isEmpty() || signature.isEmpty())
        return false;
    AlgHandle alg;
    if (!openAlg(BCRYPT_ECDSA_P256_ALGORITHM, 0, &alg))
        return false;
    KeyHandle key;
    if (!importKey(alg.handle, BCRYPT_ECCPUBLIC_BLOB, publicBlob, &key))
        return false;
    const QByteArray digest = sha256(message);
    if (digest.size() != 32)
        return false;
    return ntSuccess(BCryptVerifySignature(key.handle, nullptr,
                                           reinterpret_cast<PUCHAR>(const_cast<char *>(digest.constData())),
                                           ULONG(digest.size()),
                                           reinterpret_cast<PUCHAR>(const_cast<char *>(signature.constData())),
                                           ULONG(signature.size()), 0));
}

bool NearbyCrypto::generateEcdhP256(KeyPair *out, QString *error)
{
    if (!out)
        return false;
    AlgHandle alg;
    if (!openAlg(BCRYPT_ECDH_P256_ALGORITHM, 0, &alg)) {
        if (error)
            *error = QStringLiteral("打开 ECDH 算法失败");
        return false;
    }
    KeyHandle key;
    if (!ntSuccess(BCryptGenerateKeyPair(alg.handle, &key.handle, 256, 0))
        || !ntSuccess(BCryptFinalizeKeyPair(key.handle, 0))) {
        if (error)
            *error = QStringLiteral("生成 ECDH 密钥失败");
        return false;
    }
    ULONG publicLength = 0;
    if (!ntSuccess(BCryptExportKey(key.handle, nullptr, BCRYPT_ECCPUBLIC_BLOB, nullptr, 0,
                                   &publicLength, 0))) {
        if (error)
            *error = QStringLiteral("导出 ECDH 公钥长度失败");
        return false;
    }
    QByteArray publicBlob(int(publicLength), Qt::Uninitialized);
    if (!ntSuccess(BCryptExportKey(key.handle, nullptr, BCRYPT_ECCPUBLIC_BLOB,
                                   reinterpret_cast<PUCHAR>(publicBlob.data()), publicLength,
                                   &publicLength, 0))) {
        if (error)
            *error = QStringLiteral("导出 ECDH 公钥失败");
        return false;
    }
    ULONG privateLength = 0;
    if (!ntSuccess(BCryptExportKey(key.handle, nullptr, BCRYPT_ECCPRIVATE_BLOB, nullptr, 0,
                                   &privateLength, 0))) {
        if (error)
            *error = QStringLiteral("导出 ECDH 私钥长度失败");
        return false;
    }
    QByteArray privateBlob(int(privateLength), Qt::Uninitialized);
    if (!ntSuccess(BCryptExportKey(key.handle, nullptr, BCRYPT_ECCPRIVATE_BLOB,
                                   reinterpret_cast<PUCHAR>(privateBlob.data()), privateLength,
                                   &privateLength, 0))) {
        if (error)
            *error = QStringLiteral("导出 ECDH 私钥失败");
        return false;
    }
    out->publicBlob = publicBlob;
    out->privateBlob = privateBlob;
    return true;
}

QByteArray NearbyCrypto::ecdhDerive(const QByteArray &privateBlob, const QByteArray &peerPublicBlob,
                                    QString *error)
{
    AlgHandle alg;
    if (!openAlg(BCRYPT_ECDH_P256_ALGORITHM, 0, &alg)) {
        if (error)
            *error = QStringLiteral("打开 ECDH 算法失败");
        return {};
    }
    KeyHandle ownKey;
    if (!importKey(alg.handle, BCRYPT_ECCPRIVATE_BLOB, privateBlob, &ownKey)) {
        if (error)
            *error = QStringLiteral("导入 ECDH 私钥失败");
        return {};
    }
    KeyHandle peerKey;
    if (!importKey(alg.handle, BCRYPT_ECCPUBLIC_BLOB, peerPublicBlob, &peerKey)) {
        if (error)
            *error = QStringLiteral("导入对端 ECDH 公钥失败");
        return {};
    }
    SecretHandle secret;
    if (!ntSuccess(BCryptSecretAgreement(ownKey.handle, peerKey.handle, &secret.handle, 0))) {
        if (error)
            *error = QStringLiteral("ECDH 协商失败");
        return {};
    }
    QByteArray out(32, Qt::Uninitialized);
    ULONG derived = 0;
    if (!ntSuccess(BCryptDeriveKey(secret.handle, BCRYPT_KDF_RAW_SECRET, nullptr,
                                   reinterpret_cast<PUCHAR>(out.data()), ULONG(out.size()),
                                   &derived, 0))) {
        if (error)
            *error = QStringLiteral("ECDH 派生失败");
        return {};
    }
    out.truncate(int(derived));
    return out;
}

QByteArray NearbyCrypto::aesGcmEncrypt(const QByteArray &key, const QByteArray &nonce,
                                       const QByteArray &plaintext, const QByteArray &aad,
                                       bool *ok, QString *error)
{
    if (ok)
        *ok = false;
    if (nonce.size() != 12) {
        if (error)
            *error = QStringLiteral("GCM nonce 必须为 12 字节");
        return {};
    }
    AlgHandle alg;
    KeyHandle keyHandle;
    if (!openAesGcm(key, &alg, &keyHandle)) {
        if (error)
            *error = QStringLiteral("AES-GCM 密钥初始化失败");
        return {};
    }
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = reinterpret_cast<PUCHAR>(const_cast<char *>(nonce.constData()));
    info.cbNonce = ULONG(nonce.size());
    info.pbAuthData = aad.isEmpty()
        ? nullptr
        : reinterpret_cast<PUCHAR>(const_cast<char *>(aad.constData()));
    info.cbAuthData = ULONG(aad.size());
    QByteArray tag(16, Qt::Uninitialized);
    info.pbTag = reinterpret_cast<PUCHAR>(tag.data());
    info.cbTag = ULONG(tag.size());
    QByteArray cipher(std::max(1, int(plaintext.size())), Qt::Uninitialized);
    ULONG written = 0;
    const NTSTATUS status = BCryptEncrypt(
        keyHandle.handle,
        plaintext.isEmpty() ? nullptr
                            : reinterpret_cast<PUCHAR>(const_cast<char *>(plaintext.constData())),
        ULONG(plaintext.size()), &info, nullptr, 0, reinterpret_cast<PUCHAR>(cipher.data()),
        ULONG(cipher.size()), &written, 0);
    if (!ntSuccess(status)) {
        if (error)
            *error = QStringLiteral("AES-GCM 加密失败");
        return {};
    }
    cipher.truncate(int(written));
    cipher.append(tag);
    if (ok)
        *ok = true;
    return cipher;
}

QByteArray NearbyCrypto::aesGcmDecrypt(const QByteArray &key, const QByteArray &nonce,
                                       const QByteArray &cipherAndTag, const QByteArray &aad,
                                       bool *ok, QString *error)
{
    if (ok)
        *ok = false;
    if (nonce.size() != 12 || cipherAndTag.size() < 16) {
        if (error)
            *error = QStringLiteral("AES-GCM 输入长度非法");
        return {};
    }
    const int cipherLength = cipherAndTag.size() - 16;
    QByteArray tag = cipherAndTag.right(16);
    AlgHandle alg;
    KeyHandle keyHandle;
    if (!openAesGcm(key, &alg, &keyHandle)) {
        if (error)
            *error = QStringLiteral("AES-GCM 密钥初始化失败");
        return {};
    }
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = reinterpret_cast<PUCHAR>(const_cast<char *>(nonce.constData()));
    info.cbNonce = ULONG(nonce.size());
    info.pbAuthData = aad.isEmpty()
        ? nullptr
        : reinterpret_cast<PUCHAR>(const_cast<char *>(aad.constData()));
    info.cbAuthData = ULONG(aad.size());
    info.pbTag = reinterpret_cast<PUCHAR>(tag.data());
    info.cbTag = ULONG(tag.size());
    QByteArray plain(std::max(1, cipherLength), Qt::Uninitialized);
    ULONG written = 0;
    const NTSTATUS status = BCryptDecrypt(
        keyHandle.handle,
        cipherLength > 0
            ? reinterpret_cast<PUCHAR>(const_cast<char *>(cipherAndTag.constData()))
            : nullptr,
        ULONG(cipherLength), &info, nullptr, 0, reinterpret_cast<PUCHAR>(plain.data()),
        ULONG(plain.size()), &written, 0);
    if (!ntSuccess(status)) {
        if (error)
            *error = QStringLiteral("AES-GCM 校验失败");
        return {};
    }
    plain.truncate(int(written));
    if (ok)
        *ok = true;
    return plain;
}

QByteArray NearbyCrypto::protectData(const QByteArray &plain, QString *error)
{
    return protectData(plain, QStringLiteral("TenderNearbyIdentity"), error);
}

QByteArray NearbyCrypto::protectData(const QByteArray &plain, const QString &description,
                                     QString *error)
{
    DATA_BLOB in{};
    in.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(plain.constData()));
    in.cbData = DWORD(plain.size());
    DATA_BLOB out{};
    const std::wstring wideDescription = description.toStdWString();
    if (!CryptProtectData(&in, wideDescription.c_str(), nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        if (error)
            *error = QStringLiteral("DPAPI 加密失败（%1）").arg(GetLastError());
        return {};
    }
    QByteArray result(reinterpret_cast<const char *>(out.pbData), int(out.cbData));
    LocalFree(out.pbData);
    return result;
}

QByteArray NearbyCrypto::unprotectData(const QByteArray &protectedBlob, QString *error)
{
    if (protectedBlob.isEmpty()) {
        if (error)
            *error = QStringLiteral("DPAPI 输入为空");
        return {};
    }
    DATA_BLOB in{};
    in.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(protectedBlob.constData()));
    in.cbData = DWORD(protectedBlob.size());
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        if (error)
            *error = QStringLiteral("DPAPI 解密失败（%1）").arg(GetLastError());
        return {};
    }
    QByteArray result(reinterpret_cast<const char *>(out.pbData), int(out.cbData));
    LocalFree(out.pbData);
    return result;
}
