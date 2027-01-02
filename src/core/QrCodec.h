#pragma once

#include <QImage>
#include <QString>
#include <QVector>

/// Small self-contained QR Code encoder (byte mode, ECC level M, versions
/// 1-10 — enough for the InTend pairing URL). No external dependency: the
/// matrix is generated per ISO/IEC 18004 (Reed-Solomon over GF(256), block
/// interleaving, all 8 masks with penalty scoring, BCH format/version info).
namespace QrCodec {

/// Returns an n x n matrix (true = dark) or an empty matrix on error
/// (text longer than version 10-M capacity). `forcedMask` 0-7 skips mask
/// selection (test hook; -1 = choose the lowest-penalty mask).
QVector<QVector<bool>> matrix(const QString &text, QString *error = nullptr, int forcedMask = -1);

/// Renders the matrix with a 4-module quiet zone; white background, black
/// modules. Returns a null image on error.
QImage render(const QString &text, int modulePixels = 6, QString *error = nullptr);

} // namespace QrCodec
