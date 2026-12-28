#pragma once

#include <QString>
#include <QStringList>

/// Recovery for recordings that were interrupted by a hard process kill.
///
/// Tender records into `<name>.mp4.part.mp4` and renames it to `<name>.mp4`
/// after a successful Finalize. Recordings are written as fragmented MP4, so
/// the initialization segment (ftyp + moov) exists from the first second and a
/// killed recording is still playable. Older (non-fragmented) leftovers have no
/// moov and cannot be recovered — they are left untouched.
namespace RecordingRecovery {

struct Result {
    QStringList recovered;     // final `.mp4` paths produced from playable `.part.mp4` leftovers
    QStringList unrecoverable; // `.part.mp4` leftovers without a moov segment (left untouched)
    QStringList skipped;       // still being written by a live instance / rename failed
};

/// Scans `dir` for leftover `*.part.mp4` files and renames playable ones
/// (fragmented MP4 with an init segment) back to their final `.mp4` name.
/// Files currently being written by another process are skipped.
Result recoverInDirectory(const QString &dir);

/// True when the file's top-level boxes contain an `ftyp` followed by a `moov`
/// within the first 64 KiB (fragmented MP4 header or a finalized MP4 with the
/// moov at the front).
bool hasMoovInitSegment(const QString &path);

} // namespace RecordingRecovery
