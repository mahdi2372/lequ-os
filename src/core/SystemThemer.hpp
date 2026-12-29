#pragma once
#include "Types.hpp"
#include "HardwareProfiler.hpp"
#include <string>

namespace lequ {

class SystemThemer {
public:
    static void ApplySystemTheme(const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw);
    static void SetTaskbarVisibilityAndBlur(bool hideTaskbar, const ThemePreset& theme, bool isWin11);
    static void EnforceTaskbarAndDesktop(bool hideTaskbar, bool hideDesktopIcons);
    static void SetDesktopIconsVisible(bool visible);
    static void ApplyGlassCursors(bool enable, const ThemePreset& theme);
    static void PatchWindowsTerminalAndConsole(const ThemePreset& theme);

    // Syncs a crisp HD Liquid Glass PNG snapshot to Native Wallpaper + Lock Screen
    static bool SyncNativeWallpaperAndLockScreen(const ThemePreset& theme, int width, int height);
};

} // namespace lequ
