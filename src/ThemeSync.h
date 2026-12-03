#pragma once

#include <QString>

namespace ThemeSync {

// Pure C++20 multi-color wallpaper colorway engine (6-cluster K-Means++).
// Extracts the actual colorway (background vibe + up to 6 natural palette tones)
// directly from the wallpaper thumbnail, writes KDE color scheme + kdeglobals via KConfig,
// broadcasts a single PaletteChanged signal, and updates Konsole over async D-Bus.
void applyFromImage(const QString &imagePath, bool syncKonsole = true);

} // namespace ThemeSync
