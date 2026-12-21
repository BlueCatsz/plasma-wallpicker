#!/usr/bin/env bash
# Keeps plugin-patches/ honest: the .patch must turn upstream-2.12.0/ into
# patched/, and apply.sh must install them into a (fake) plugin dir and be
# idempotent. Never touches the real plugin.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
P="$ROOT/plugin-patches/smart-video-wallpaper-reborn"
FILES=(main.qml FadePlayer.qml VideoPlayer.qml)

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

echo "== patch reproduces patched/ from upstream-2.12.0/"
mkdir -p "$WORK/check"
cp "$P"/upstream-2.12.0/*.qml "$WORK/check/"
patch -p1 -d "$WORK/check" --silent < "$P/smart-video-2.12.0.patch"
for f in "${FILES[@]}"; do
    cmp -s "$WORK/check/$f" "$P/patched/$f" || fail "$f: patch output differs from patched/$f"
done

echo "== apply.sh on a pristine 2.12.0 plugin"
export XDG_DATA_HOME="$WORK/data"
PLUGIN="$WORK/plugin"
mkdir -p "$PLUGIN/contents/ui"
cp "$P"/upstream-2.12.0/*.qml "$PLUGIN/contents/ui/"
"$P/apply.sh" "$PLUGIN"
for f in "${FILES[@]}" radial_wipe.frag.qsb; do
    cmp -s "$PLUGIN/contents/ui/$f" "$P/patched/$f" || fail "apply.sh did not install $f"
done
ls -d "$XDG_DATA_HOME"/wallpicker/plugin-backup-* >/dev/null || fail "no backup made"

echo "== apply.sh is idempotent"
grep -q "already applied" <<<"$("$P/apply.sh" "$PLUGIN")" || fail "second run was not a no-op"

echo "== apply.sh refuses a missing plugin"
if "$P/apply.sh" "$WORK/nope" 2>/dev/null; then fail "missing plugin accepted"; fi

echo "All plugin patch checks passed"
