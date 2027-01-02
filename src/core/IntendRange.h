#pragma once

#include <QByteArray>

/// Single implementation of the InTend HTTP Range contract (SPEC-INTEND §5.4,
/// shared by `GET /download` and `GET /files/{ticketId}`).
///
/// - No header (or one the server chooses to ignore: multipart, suffix
///   `bytes=-N`, non-bytes unit, `a > b`, malformed) => serve 200 full body.
/// - `bytes=a-b` / `bytes=a-` => 206 with the end clamped to size-1.
/// - Start `a >= size` => 416 (`Content-Range: bytes */size`).
namespace IntendRange {

struct Result {
    enum class Kind { Full, Partial, Unsatisfiable };
    Kind kind = Kind::Full;
    quint64 start = 0;
    quint64 end = 0; // inclusive
};

Result parseRange(const QByteArray &headerValue, quint64 size);

} // namespace IntendRange
