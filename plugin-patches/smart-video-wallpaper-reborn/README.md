# Smart Video Wallpaper Reborn patches

Local patches to [Smart Video Wallpaper Reborn](https://github.com/luisbocanegra/plasma-smart-video-wallpaper-reborn)
(`luisbocanegra.smart.video.wallpaper.reborn`, tested against **2.12.0**) that plasma-wallpicker uses for:

- static image support (`isImageSource`), so images and videos share one plugin and transition
- GPU center-out radial wipe transitions (`radial_wipe.frag.qsb`, built from `../../shaders/radial_wipe.frag`)
- desktop-scroll trigger and a right-click **Wallpaper Carousel...** action

The picker works without them. It falls back to `org.kde.image` for stills and the stock crossfade.

## Contents

| Path | What it is |
|---|---|
| `patched/` | The patched `main.qml`, `FadePlayer.qml`, `VideoPlayer.qml` and compiled `radial_wipe.frag.qsb` |
| `upstream-2.12.0/` | Unmodified upstream 2.12.0 files, for reference and diffing |
| `smart-video-2.12.0.patch` | `diff -ru upstream-2.12.0 patched` (QML only) |
| `apply.sh` | Re-applies the patches after a plugin install or update |

## Re-applying after a plugin update

```bash
./apply.sh
```

If the installed files are still stock 2.12.0, the script copies `patched/` in. On another version it tries the
`.patch` with `patch --dry-run` first and stops without changing anything if it doesn't apply cleanly.
The previous files are backed up to `~/.local/share/wallpicker/` first. Restart plasmashell afterwards:

```bash
systemctl --user restart plasma-plasmashell
```

## License

These QML files are derived from Smart Video Wallpaper Reborn and stay under its license,
**GPL-2.0-or-later** (see `COPYING.GPL-2.0` and the copyright headers in each file),
not the MIT license that covers the rest of this repository.
