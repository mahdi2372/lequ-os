# Lequ OS (`LequOS.exe`)

A standalone portable Windows 10/11 (x64) Liquid Glass desktop transformation suite built in C++20, Direct3D 11 / HLSL, Direct2D, and DirectComposition.

## Features
- **Cinematic "Lequ OS" Reveal**: Hardware-accelerated liquid-glass splash curtain + synthesized chime.
- **Zero-Flash Restart Persistence**: Optional `--shell-boot` curtain launches before `explorer.exe` with pre-synced wallpaper, lockscreen, glass cursors, and `Shift`-key safe bypass.
- **Low-End PC Zero-Lag Engine**: Automatic DXGI hardware tiering (`UltraEco` / `Lite` / `Balanced` / `Ultra`), adaptive downscaled shaders, Dual Kawase blur, fullscreen occlusion auto-pause, and 2s PC optimizer.
- **macOS Liquid Glass UI Suite**: Floating Top Dynamic Pill Bar, Spring Magnification Dock with zero-copy DWM live window previews, Control Center with Per-App Audio Mixer, `Alt+Space` Spotlight (apps + math + units + commands), `Win+Alt+V` Clipboard History, `Win+Alt+L` Launchpad, `Win+Alt+Z` Zen StandBy Clock, `Win+Alt+Tab` Glass Switcher, Desktop Widgets, Hot Corners, and Glass Window Snapper.
- **1-Click Full Windows Restore**: Atomic registry/cursor/taskbar/wallpaper backup (`--restore` CLI or UI button).

## Build
Compiled remotely via GitHub Actions (`windows-latest`, MSVC C++20 `/MT` static runtime) and published to GitHub Releases.
