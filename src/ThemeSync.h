#pragma once

#include <QString>

namespace ThemeSync {

// Pure C++20 multi-color wallpaper colorway engine (hue-stratified standout accents + semantic ANSI synthesis).
// Extracts focal accents and atmospheric background from the wallpaper thumbnail, writes KDE Plasma 6
// color schemes + kdeglobals via KConfig, broadcasts notifyChange, and syncs Konsole over D-Bus.
// Returns true on success, or false if the image could not be loaded.
bool applyFromImage(const QString &imagePath, bool syncKonsole = true);

} // namespace ThemeSync
