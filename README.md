<div align="center">

# plasma-wallpicker

**A fast, zero-Python C++20 + Qt6/QML Wayland Layer-Shell desktop overlay for browsing and applying animated & static wallpapers on KDE Plasma 6.**

![C++20](https://img.shields.io/badge/C%2B%2B-20-blue?style=flat-square&logo=cplusplus)
![Qt6](https://img.shields.io/badge/Qt-6-41CD52?style=flat-square&logo=qt)
![KDE Plasma 6](https://img.shields.io/badge/KDE%20Plasma-6-1D99F3?style=flat-square&logo=kde)
![Wayland](https://img.shields.io/badge/Wayland-Layer--Shell-yellow?style=flat-square)
![License: MIT](https://img.shields.io/badge/License-MIT-lightgrey?style=flat-square)

<br>

![plasma-wallpicker screenshot](assets/screenshot.png)

</div>

---

## Showcase

<div align="center">

![plasma-wallpicker demo](assets/demo.webp)

</div>

## Highlights

- **Pure Native C++20 / Qt6 (Zero Python):** Compiles to a single LTO-optimized binary (`~714 KB`) with AOT-compiled QML (`qmlcachegen`) and embedded GPU `.qsb` shaders.
- **Native Wayland Overlay (`LayerShellQt`):** Opens on your active monitor, stays out of Alt+Tab/taskbars, dismisses on click-outside/`Esc`, and renders native **KWin frosted glass blur** behind the control pill & settings popover.
- **Seamless Infinite Circular Accordion:** Smooth 360° wrap-around with a 15-slot recycled card ring (constant memory even with hundreds of wallpapers) and zero per-frame scroll allocations.
- **1:1 Crisp Animated Previews:** Lazily caches card-cropped `380×424` 15fps looping WebP previews via `ffmpeg` (capped to 2 background workers), played natively with `AnimatedImage`.
- **Built-In Multi-Color Theme Engine (`K-Means++`):** Pure C++20 6-cluster K-Means++ colorway extractor (`~35 ms`) writes KDE Plasma 6 color schemes & Konsole palettes via `KF6::ConfigCore` and async `QtDBus`—no `kde-material-you-colors` or `pywal` required.
- **In-Carousel Settings Popover (`⚙`):** Live wallpaper blur slider (`0–64px`), primary/all-monitors selector, folder picker, animated preview toggle, KDE/Konsole colorway sync toggle, Kurve audio visualizer sync toggle, transition speed, background dim, and cache rebuild.
- **XDG Compliant & Smart Organization:** Respects `$XDG_CONFIG_HOME`, `$XDG_CACHE_HOME`, and `$XDG_RUNTIME_DIR`. Subfolders automatically become category chips; flat wallpaper folders gracefully hide the category bar.

## Dependencies

### Arch / CachyOS
```bash
sudo pacman -S cmake ninja qt6-declarative qt6-imageformats qt6-shadertools layer-shell-qt kwindowsystem kconfig kirigami ffmpeg kdialog
```

Optional Plasma 6 integrations:
- **[Smart Video Wallpaper Reborn](https://github.com/luisbocanegra/plasma-smart-video-wallpaper-reborn)** — enables live `.mp4`/`.webm`/`.mkv` video wallpapers (static `.png`/`.jpg`/`.webp` wallpapers automatically use KDE's built-in `org.kde.image` when running stock plugins). Optional patches for image support, radial wipe transitions and a right-click carousel entry live in [`plugin-patches/smart-video-wallpaper-reborn/`](plugin-patches/smart-video-wallpaper-reborn/); re-apply them after a plugin update with its `apply.sh`.
- **[Kurve](https://github.com/luisbocanegra/kurve)** (`luisbocanegra.audio.visualizer`) — automatic audio visualizer color sync.

## Build & Install

```bash
chmod +x install.sh
./install.sh            # Installs to ~/.local/bin/plasma-wallpicker + .desktop entry
```

Or build an Arch/CachyOS package with the included [`packaging/PKGBUILD`](packaging/PKGBUILD):
```bash
cd packaging && makepkg -si
```

Or build manually with CMake:
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix ~/.local
```

### Binding a Global Shortcut
Open **System Settings → Keyboard → Shortcuts → Add New → Application → Plasma Wallpicker** and assign your preferred hotkey (e.g. `Meta+Shift+W`).

## CLI Options

```bash
plasma-wallpicker --help                  # Show CLI options
plasma-wallpicker --version               # Print version
plasma-wallpicker --benchmark             # Measure cached wallpaper index load time
plasma-wallpicker --apply-image <file>    # Run K-Means++ KDE & Konsole colorway sync on an image
```

## Configuration

Auto-generated on first launch at `$XDG_CONFIG_HOME/wallpicker/config.json` (defaults to `~/.config/wallpicker/config.json`) and editable live via the `⚙` Settings popover:

```json
{
  "wallpaper_dir": "/home/user/.local/share/Wallpapers",
  "notifications": false,
  "sync_material_you": true,
  "sync_kurve": true,
  "animated_preview": true,
  "transition_duration_ms": 1100,
  "backdrop_opacity": 0.12,
  "wallpaper_blur": 20,
  "target_screen": 0,
  "icons": {
    "folder": "folder-open",
    "search": "search",
    "shuffle": "media-playlist-shuffle",
    "settings": "configure",
    "close": "window-close",
    "all_colors": "view-grid"
  }
}
```

## Controls

| Input | Action |
| :--- | :--- |
| **Mouse Wheel / `←` `→` / Click side card** | Glide smoothly through wallpapers (infinite loop) |
| **`Enter` / Click centered card** | Apply wallpaper |
| **`/`** | Focus search |
| **`R`** | Apply random wallpaper |
| **`⚙`** | Open live Settings popover (blur slider, monitor target, folder, toggles) |
| **`Esc` / `✕` / Click outside** | Dismiss |

## Transparency & Known Limitations

- **AI-Assisted Development:** This project was designed, iterated, and rewritten from a Python prototype into native C++20/Qt6 with AI coding assistance, guided and tested interactively on a live KDE Plasma 6 Wayland desktop.
- **Tested Environment:** Primarily tested on **CachyOS / Arch Linux** running **KDE Plasma 6.8 (Wayland)** with dual monitors. Behavior on other distributions, older Plasma 6 / Qt6 releases, or X11 sessions has not been verified (and Wayland `LayerShellQt` requires a Wayland compositor).
- **Expect Rough Edges:** Bugs and environment-specific quirks *will* happen—for example, initial `ffmpeg` thumbnail/WebP caching on very large folders takes a few seconds, `Qt`/`KDE` palette broadcasts can cause a brief repaint in open apps when color sync is enabled, and optional integrations (`Smart Video Wallpaper Reborn`, `Kurve`) depend on upstream plugin compatibility.
- **Bug Reports Welcome:** If something breaks or behaves strangely on your setup, **opening a GitHub Issue is greatly appreciated**! Please include your distro, KDE Plasma / Qt6 version, monitor layout, and any terminal output.

## Support

Everything here stays free. If it's useful to you, optional tips are welcome on [Ko-fi](https://ko-fi.com/bluecatsz).

## License

MIT — see [LICENSE](LICENSE).
