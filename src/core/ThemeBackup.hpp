#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lequ {

struct WindowsBackupState {
    bool valid = false;
    bool hadWallpaper = false;
    std::wstring wallpaper;
    std::wstring wallpaperStyle = L"10";
    std::wstring tileWallpaper = L"0";

    uint32_t appsUseLightTheme = 1;
    uint32_t systemUsesLightTheme = 1;
    uint32_t enableTransparency = 1;
    uint32_t colorPrevalence = 0;
    uint32_t dwmColorPrevalence = 0;
    uint32_t accentColor = 0;
    uint32_t colorizationColor = 0;
    bool hadAccentColor = false;
    bool hadColorizationColor = false;

    uint32_t hideIcons = 0;
    uint32_t explorerCompactMode = 0;
    uint32_t explorerAutoCheckSelect = 0;
    uint32_t consoleForceV2 = 1;
    uint32_t consoleWindowAlpha = 255;
    bool hadConsoleWindowAlpha = false;
    long workLeft = 0, workTop = 0, workRight = 0, workBottom = 0;
    bool hadWorkArea = false;
    std::wstring wtSettingsOrigin;
    std::vector<uint8_t> taskbarStuckRects3; // raw HKCU\...\StuckRects3\Settings

    struct CursorEntry {
        std::wstring valueName;
        std::wstring valueData;
        bool existed = false;
    };
    std::vector<CursorEntry> cursors;

    bool runEntryExisted = false;
    std::wstring originalRunValue;

    std::wstring winlogonShell = L"explorer.exe";
    std::wstring winlogonUserinit = L"C:\\Windows\\system32\\userinit.exe,";
    bool modifiedWinlogonShell = false;
    bool activeSessionFlag = false;
};

// Captures current Windows state only if no active backup exists yet (prevents overwriting true original state)
bool CaptureBackupIfNeeded();
bool LoadBackupState(WindowsBackupState& outState);
bool SaveBackupState(const WindowsBackupState& state);
void SetActiveSessionFlag(bool active);
bool WasPreviousSessionUnclean();

// Restores all backed-up Windows settings (Taskbar, Wallpaper, Theme, Cursors, Desktop Icons)
bool RestoreOriginalWindowsState();

// Round-trip serialization helpers (exposed for unit tests)
std::string SerializeBackupJson(const WindowsBackupState& s);
bool DeserializeBackupJson(const std::string& json, WindowsBackupState& out);

} // namespace lequ
