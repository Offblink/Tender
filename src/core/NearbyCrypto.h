#pragma once

#include <QByteArray>
#include <QString>

/// Cryptographic primitives for nearby transfer v1, implemented with Windows
/// CNG (bcrypt) and DPAPI (crypt32). All functions are synchronous and safe to
/// call from any thread.
class NearbyCrypto
{
public:
    static QByteArray randomBytes(int length);

    /// Streaming SHA-256.
    class Sha256
    {
    public:
        Sha256();
        ~Sha256();
        Sha256(const Sha256 &) = delete;
        Sha256 &operator=(const Sha256 &) = delete;

        bool isValid() const { return m_hash != nullptr; }
        void update(const QByteArray &data);
        QByteArray finish();

    private:
        void *m_alg = nullptr;
        void *m_hash = nullptr;
        QByteArray m_object;
        bool m_finished = false;
    };

    static QByteArray sha256(const QByteArray &data);
    static QByteArray hmacSha256(const QByteArray &key, const QByteArray &data);
    static QByteArray hkdfSha256(const QByteArray &ikm, const QByteArray &salt,
                                 const QByteArray &info, int outputLength);

    // Crockford Base32 (alphabet without I/L/O/U).
    static QString base32Encode(const QByteArray &data);
    static QByteArray base32Decode(const QString &text, bool *ok = nullptr);
    /// 6-character token (30 bits) from the system CSPRNG.
    static QString generateToken(int chars = 6);

    struct KeyPair {
        QByteArray publicBlob;  // BCRYPT_ECCPUBLIC_BLOB (P-256)
        QByteArray privateBlob; // BCRYPT_ECCPRIVATE_BLOB (P-256)
        bool isValid() const { return !publicBlob.isEmpty() && !privateBlob.isEmpty(); }
    };

    // ECDSA P-256 identity keys (CNG blobs).
    static bool generateEcdsaP256(KeyPair *out, QString *error = nullptr);
    static QByteArray ecdsaSign(const QByteArray &privateBlob, const QByteArray &message,
                                QString *error = nullptr);
    static bool ecdsaVerify(const QByteArray &publicBlob, const QByteArray &message,
                            const QByteArray &signature);

    // ECDH P-256 ephemeral keys.
    static bool generateEcdhP256(KeyPair *out, QString *error = nullptr);
    static QByteArray ecdhDerive(const QByteArray &privateBlob,
                                 const QByteArray &peerPublicBlob, QString *error = nullptr);

    /// AES-256-GCM. encrypt returns ciphertext || 16-byte tag; decrypt accepts
    /// the same layout and verifies the tag (empty result + ok=false on failure).
    static QByteArray aesGcmEncrypt(const QByteArray &key, const QByteArray &nonce,
                                    const QByteArray &plaintext, const QByteArray &aad,
                                    bool *ok = nullptr, QString *error = nullptr);
    static QByteArray aesGcmDecrypt(const QByteArray &key, const QByteArray &nonce,
                                    const QByteArray &cipherAndTag, const QByteArray &aad,
                                    bool *ok = nullptr, QString *error = nullptr);

    // DPAPI user-scope protection. The description overload allows separate
    // descriptions (e.g. "TenderAwayApiKey") without changing Nearby behavior.
    static QByteArray protectData(const QByteArray &plain, QString *error = nullptr);
    static QByteArray protectData(const QByteArray &plain, const QString &description,
                                  QString *error);
    static QByteArray unprotectData(const QByteArray &protectedBlob, QString *error = nullptr);
};
