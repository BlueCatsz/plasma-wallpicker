#!/usr/bin/env bash
# Headless smoke test: exercises indexing, thumbnailing, color bucketing and the
# ThemeSync colorway writer against a throwaway HOME, so nothing on the real
# desktop is touched. Needs ffmpeg (to generate fixtures) but no display/D-Bus.
#
#   tests/smoke.sh path/to/plasma-wallpicker
set -euo pipefail

BIN="$(realpath "${1:?usage: smoke.sh <plasma-wallpicker binary>}")"
command -v ffmpeg >/dev/null || { echo "ffmpeg is required for fixtures"; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

export HOME="$WORK/home"
export XDG_CONFIG_HOME="$HOME/.config"
export XDG_CACHE_HOME="$HOME/.cache"
export XDG_DATA_HOME="$HOME/.local/share"
export QT_QPA_PLATFORM=offscreen
unset DBUS_SESSION_BUS_ADDRESS
mkdir -p "$XDG_CONFIG_HOME/wallpicker" "$XDG_CACHE_HOME" "$XDG_DATA_HOME"

fail() { echo "FAIL: $*" >&2; exit 1; }
gen() { ffmpeg -loglevel error -y "$@"; }

WP="$WORK/wallpapers"
mkdir -p "$WP/Neon-City" "$WP/Ocean_Wallpapers" "$WP/.hidden"
gen -f lavfi -i "color=c=0xD8202A:s=4000x2250" -frames:v 1 "$WP/Neon-City/red-street.jpg"
gen -f lavfi -i "color=c=0x2D6FD8:s=1920x1080" -frames:v 1 "$WP/Ocean_Wallpapers/deep_blue.png"
gen -f lavfi -i "color=c=0x7F7F7F:s=1280x720" -frames:v 1 "$WP/grey.webp"
gen -f lavfi -i "color=c=0x22B455:s=640x360:r=15" -t 2 -pix_fmt yuv420p "$WP/Neon-City/green-loop.mp4"
gen -f lavfi -i "color=c=red:s=64x64" -frames:v 1 "$WP/.hidden/skipped.png"
echo "not an image" > "$WP/notes.txt"
printf '{"wallpaper_dir": "%s"}\n' "$WP" > "$XDG_CONFIG_HOME/wallpicker/config.json"

echo "== --version"
grep -q "1.0.0" <<<"$("$BIN" --version)" || fail "--version"

echo "== --benchmark (cold index)"
out="$("$BIN" --benchmark)"
echo "$out"
[[ "$out" == "Indexed 4 wallpapers"* ]] || fail "expected 4 indexed wallpapers"

INDEX="$XDG_CACHE_HOME/wallpicker/index.json"
[[ -s "$INDEX" ]] || fail "index.json not written"

python3 - "$INDEX" <<'EOF'
import json, os, sys
items = {os.path.basename(i["path"]): i for i in json.load(open(sys.argv[1]))}
expect = {
    "red-street.jpg": ("red", "Neon"),
    "deep_blue.png": ("blue", "Ocean"),
    "grey.webp": ("neutral", ""),
    "green-loop.mp4": ("green", "Neon"),
}
assert set(items) == set(expect), f"indexed files: {sorted(items)}"
for name, (bucket, category) in expect.items():
    it = items[name]
    assert it["colorBucket"] == bucket, f"{name}: bucket {it['colorBucket']} != {bucket}"
    assert it["category"] == category, f"{name}: category {it['category']!r} != {category!r}"
    assert os.path.getsize(it["thumb"]) > 0, f"{name}: empty thumbnail"
assert items["green-loop.mp4"]["isVideo"] and items["green-loop.mp4"]["kind"] == "MP4"
print("index.json OK")
EOF

echo "== --benchmark (warm index must not rewrite cache)"
before="$(stat -c %Y.%s "$INDEX")"
sleep 1
grep -q "Indexed 4 wallpapers" <<<"$("$BIN" --benchmark)" || fail "warm index count"
[[ "$(stat -c %Y.%s "$INDEX")" == "$before" ]] || fail "index.json rewritten without changes"

echo "== --apply-image (ThemeSync)"
THUMB="$(python3 -c 'import json,sys; print([i["thumb"] for i in json.load(open(sys.argv[1])) if i["path"].endswith("red-street.jpg")][0])' "$INDEX")"
"$BIN" --apply-image "$THUMB" >/dev/null
grep -q '^ColorScheme=WallpickerDark$' "$XDG_CONFIG_HOME/kdeglobals" || fail "kdeglobals ColorScheme"
grep -q '^AccentColor=' "$XDG_CONFIG_HOME/kdeglobals" || fail "kdeglobals AccentColor"
[[ -s "$XDG_DATA_HOME/color-schemes/WallpickerDark.colors" ]] || fail "WallpickerDark.colors"
"$BIN" --apply-image "$THUMB" >/dev/null
grep -q '^ColorScheme=WallpickerDark2$' "$XDG_CONFIG_HOME/kdeglobals" || fail "scheme did not alternate"

if "$BIN" --apply-image "$WORK/missing.png" 2>/dev/null; then
    fail "--apply-image should fail on a missing file"
fi

echo "All smoke tests passed"
