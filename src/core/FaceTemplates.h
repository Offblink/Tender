#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QString>
#include <QVector>

/// Decrypted face templates for one identity (main PIN or one app rule).
/// Each template is an L2-normalized SFace 128-d embedding.
struct FaceTemplateSet
{
    QVector<QVector<float>> templates;

    bool isValid() const { return !templates.isEmpty(); }
    int count() const { return templates.size(); }
};

Q_DECLARE_METATYPE(FaceTemplateSet)

namespace FaceTemplates {

inline constexpr int kDimension = 128;
inline constexpr int kMaxTemplates = 16;
// SFace cosine similarity: the OpenCV sample threshold is 0.363; unlock is a
// convenience factor, so require a wider margin.
inline constexpr float kMatchThreshold = 0.48f;
inline constexpr int kConsecutiveMatches = 3;

QVector<float> normalize(const QVector<float> &input);
float cosine(const QVector<float> &a, const QVector<float> &b);
float bestSimilarity(const FaceTemplateSet &set, const QVector<float> &embedding);
bool isMatch(const FaceTemplateSet &set, const QVector<float> &embedding,
             float *similarity = nullptr);

QVector<QVector<float>> normalizeTemplates(const QVector<QVector<float>> &raw);

QByteArray serialize(const FaceTemplateSet &set);
FaceTemplateSet deserialize(const QByteArray &bytes);

// DPAPI (CurrentUser) protection: the plaintext embedding never touches disk.
QByteArray protect(const QByteArray &plain);
QByteArray unprotect(const QByteArray &cipher);

QString toBase64(const QByteArray &bytes);
QByteArray fromBase64(const QString &text);

QString encryptToBase64(const FaceTemplateSet &set);
FaceTemplateSet decryptFromBase64(const QString &text);

} // namespace FaceTemplates
