#pragma once
#include "Types.hpp"
#include <string>

namespace lequ {

class BootPersistence {
public:
    static bool IsProcessElevated();
    static std::wstring InstalledUserExePath();
    static std::wstring InstalledSystemExePath();

    // Copies current EXE cleanly to %LOCALAPPDATA%\LequOS\LequOS.exe
    static bool EnsureInstalledInUserData();

    // Standard No-Admin persistence: High-Priority Logon Task + HKCU Run fallback
    static bool SetAutoStartEnabled(bool enabled);

    // Zero-Flash Shell Mode (0.0s old Windows UI flash; requires admin/UAC once)
    static bool IsZeroFlashShellEnabled();
    static bool EnableZeroFlashShell(bool enable, bool allowUacPrompt);
    static bool ApplyWinlogonShellDirect(bool enable);

    // Called in --shell-boot mode: checks Shift bypass, spawns explorer.exe cleanly
    static bool IsShiftEmergencyBypassHeld();
    static bool SpawnExplorerBehindCurtain();
    static bool WaitForExplorerReady(unsigned long timeoutMs = 4500);
};

} // namespace lequ
