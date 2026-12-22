#pragma once

#include <QJsonObject>
#include <QStringList>

namespace FeelProbe {

// M0 spike: verifies Media Foundation Media Engine frame-server playback for
// the Feel rewrite (docs/SPEC-FEEL.md §6 / §8). Returns the probe report.
QJsonObject run(const QStringList &mediaFiles, const QString &frameDir);

} // namespace FeelProbe
