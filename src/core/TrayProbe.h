#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

/// M-T Route A: read-only UI Automation access to the Windows tray (resident
/// area + overflow island `TopLevelWindowForOverflowXamlIsland`). No injection,
/// no registry writes, no admin. Every action degrades to the native overflow
/// island when the UIA tree does not match.
namespace TrayProbe {

/// Pure helpers (unit-testable).
QVariantList dedupeItems(const QVariantList &items);
QString displayLabel(const QString &rawName);
QString capabilityFor(const QVariantList &resident, const QVariantList &overflow);
QString signature(const QString &tenderVersion, const QString &windowsBuild,
                  const QVariantList &resident);

/// Live UIA probes.
QVariantMap probe(bool includeOverflow, bool *ok = nullptr, QString *error = nullptr);
QVariantList collectResidentItems();
QVariantList collectOverflowItems(bool *ok = nullptr, QString *error = nullptr);

/// M-T2 actions against the native overflow island.
bool invokeOverflowItem(const QString &name, QString *error = nullptr);
bool leftClickOverflowItem(const QString &name, QString *error = nullptr);
bool contextOverflowItem(const QString &name, QString *error = nullptr);
bool toggleNativeOverflow(QString *error = nullptr);

/// `--tray-probe <file.json>` implementation.
bool probeToFile(const QString &file, const QString &tenderVersion);

} // namespace TrayProbe
