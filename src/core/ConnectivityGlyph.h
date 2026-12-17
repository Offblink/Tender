#pragma once

#include <QString>

/// Glyph for the taskbar connectivity tray icon (Segoe MDL2 Assets).
/// Offline: globe with prohibition badge. Online: Wi-Fi arcs when associated to
/// a wireless network, otherwise a plain globe for wired/other links.
inline QString connectivityTrayGlyph(bool internetConnected, bool wifiConnected)
{
    if (!internetConnected)
        return QStringLiteral("\uF384");
    return wifiConnected ? QStringLiteral("\uE701") : QStringLiteral("\uE774");
}
