#pragma once
#include "SpringPhysics.hpp"
#include <string>
#include <vector>

namespace lequ {

enum class RenderTier : int {
    Auto = -1,
    UltraEco = 0, // 0.35x shader, 15fps idle / static fallback, border-only glass
    Lite = 1,     // 0.5x shader, 30-45fps adaptive, fast Kawase, low-overhead DWM
    Balanced = 2, // 0.75x shader, 60fps, full Kawase + DWM acrylic
    Ultra = 3     // 1.0x native shader, 60-120fps, chromatic dispersion + full reflections
};

enum class BootSpeed : int {
    InstantFade = 0,     // ~0.3s sleek reveal on reboot
    CinematicReveal = 1  // ~0.85s signature "Lequ OS" caustic splash
};

enum class HotCornerAction : int {
    None = 0,
    Launchpad = 1,
    ControlCenter = 2,
    PeekDesktop = 3,
    ZenLock = 4,
    Spotlight = 5
};

enum class GlassRuleMode : int {
    FullLiquidGlass = 0,
    FastRoundedBorder = 1,
    ExcludeNative = 2
};

struct ThemePreset {
    std::wstring id;
    std::wstring name;
    bool darkMode = false;
    ColorF colorA{ 0.32f, 0.72f, 0.98f, 1.0f };
    ColorF colorB{ 0.55f, 0.44f, 0.96f, 1.0f };
    ColorF colorC{ 0.85f, 0.96f, 1.00f, 1.0f };
    ColorF bgBase{ 0.08f, 0.14f, 0.24f, 1.0f };
    ColorF glassTint{ 0.92f, 0.96f, 1.00f, 0.24f };
    ColorF accentGlow{ 0.38f, 0.80f, 1.00f, 1.0f };
    float waveSpeed = 0.65f;
    float refraction = 0.90f;
    float chromaticEdge = 0.70f;
    float blurStrength = 0.85f;
};

struct AppGlassRule {
    std::wstring processName; // lowercase, e.g., L"code.exe"
    GlassRuleMode mode = GlassRuleMode::FullLiquidGlass;
};

struct DockPinnedApp {
    std::wstring title;
    std::wstring targetPath;
    std::wstring args;
    bool isFolderStack = false;
};

struct WidgetLayout {
    bool enabled = true;
    bool showClock = true;
    bool showTelemetry = false;
    bool showNowPlaying = true;
    bool showStickyNote = false;
    bool showWeather = false;
    std::wstring weatherCity = L"Dhaka";
    std::wstring stickyNoteText = L"Welcome to Lequ OS!\nDouble-click to edit note.";
    float clockX = 36.0f, clockY = 66.0f;
    float teleX = 36.0f, teleY = 232.0f;
    float mediaX = 36.0f, mediaY = 216.0f;
    float noteX = 36.0f, noteY = 352.0f;
};

struct AppConfig {
    int configVersion = 3;
    std::wstring activeThemeId = L"tahoe_crystal";
    ThemePreset customTheme;
    bool useCustomTheme = false;

    RenderTier preferredTier = RenderTier::Auto;
    RenderTier detectedTier = RenderTier::Balanced;

    bool liveWallpaper = false;
    bool autoDayNight = false;
    bool musicReactive = true;
    bool clickRipples = true;
    bool glassCursors = true;
    bool glassSounds = true;
    bool windowGlassifier = true;
    bool hideNativeTaskbar = true;
    bool hideDesktopIconsOnIdle = true;
    bool autoPauseFullscreen = true;
    bool focusDimming = false;
    bool gamingFocusMode = false;

    bool dockAutoHide = false;
    float dockScale = 1.0f;
    float dockMagnification = 1.55f;

    bool autoStartTask = true;
    bool zeroFlashShellBoot = false;
    bool syncNativeWallpaper = true;
    BootSpeed restartBootSpeed = BootSpeed::CinematicReveal;

    HotCornerAction cornerTopLeft = HotCornerAction::Launchpad;
    HotCornerAction cornerTopRight = HotCornerAction::ControlCenter;
    HotCornerAction cornerBottomLeft = HotCornerAction::ZenLock;
    HotCornerAction cornerBottomRight = HotCornerAction::PeekDesktop;

    WidgetLayout widgets;
    std::vector<DockPinnedApp> dockPins;
    std::vector<AppGlassRule> appRules;
};

// Built-in macOS Liquid Glass presets
std::vector<ThemePreset> GetBuiltinPresets();
ThemePreset ResolveActiveTheme(const AppConfig& cfg, int currentHour24 = -1);

// Path & string helpers
std::wstring Utf8ToWide(const std::string& utf8);
std::string WideToUtf8(const std::wstring& wide);
std::wstring GetLequDataDir();
std::wstring GetLequProgramDataDir();
std::wstring GetExePath();
bool EnsureDirectoryExists(const std::wstring& dirPath);

// Config & .lequ theme JSON persistence
std::string SerializeConfigJson(const AppConfig& cfg);
bool DeserializeConfigJson(const std::string& json, AppConfig& outCfg);
bool SaveConfig(const AppConfig& cfg);
bool LoadConfig(AppConfig& outCfg);

std::string SerializeThemePresetJson(const ThemePreset& preset);
bool DeserializeThemePresetJson(const std::string& json, ThemePreset& outPreset);

// Default initial pins & safe game/creative exclusions
void PopulateDefaultConfig(AppConfig& cfg);

} // namespace lequ
