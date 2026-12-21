#!/usr/bin/env bash
# Re-apply plasma-wallpicker's patches to Smart Video Wallpaper Reborn.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PLUGIN="${1:-${XDG_DATA_HOME:-$HOME/.local/share}/plasma/wallpapers/luisbocanegra.smart.video.wallpaper.reborn}"
UI="$PLUGIN/contents/ui"
BACKUP_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/wallpicker/plugin-backup-$(date +%Y%m%d-%H%M%S)"
FILES=(main.qml FadePlayer.qml VideoPlayer.qml)

[[ -d "$UI" ]] || { echo "Plugin not found at $PLUGIN" >&2; exit 1; }

same_as() { # same_as <dir>: installed QML equals <dir>
    local f
    for f in "${FILES[@]}"; do cmp -s "$UI/$f" "$1/$f" || return 1; done
}

if same_as "$HERE/patched" && cmp -s "$UI/radial_wipe.frag.qsb" "$HERE/patched/radial_wipe.frag.qsb"; then
    echo "Patches already applied."
    exit 0
fi

mkdir -p "$BACKUP_DIR"
for f in "${FILES[@]}" radial_wipe.frag.qsb; do
    [[ -e "$UI/$f" ]] && cp -a "$UI/$f" "$BACKUP_DIR/"
done
echo "Backed up current files to $BACKUP_DIR"

if same_as "$HERE/upstream-2.12.0"; then
    for f in "${FILES[@]}"; do cp "$HERE/patched/$f" "$UI/$f"; done
    echo "Installed patched 2.12.0 QML files."
elif patch -p1 -d "$UI" --dry-run --silent < "$HERE/smart-video-2.12.0.patch" >/dev/null; then
    patch -p1 -d "$UI" --silent < "$HERE/smart-video-2.12.0.patch"
    echo "Applied smart-video-2.12.0.patch to a newer plugin version."
else
    echo "Patch does not apply cleanly to this plugin version; nothing changed." >&2
    echo "Merge manually with: diff -u upstream-2.12.0/<file> patched/<file>" >&2
    exit 1
fi

cp "$HERE/patched/radial_wipe.frag.qsb" "$UI/radial_wipe.frag.qsb"
echo "Done. Restart plasmashell: systemctl --user restart plasma-plasmashell"
