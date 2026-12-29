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

    // Zero-Flash Shell Mode (0.0s old Windows UI flash via Winlogon Userinit curtain; requires admin/UAC once)
    static bool IsZeroFlashShellEnabled();
    static bool EnableZeroFlashShell(bool enable, bool allowUacPrompt);
    static bool ApplyWinlogonShellDirect(bool enable);

    // Called in --userinit mode: spawns --shell-boot curtain, waits briefly for curtain event, exits cleanly so userinit.exe runs
    static int RunUserinitShim();

    // Called in --shell-boot mode: checks Shift bypass, waits for real Explorer desktop
    static bool IsShiftEmergencyBypassHeld();
    static bool SpawnExplorerBehindCurtain();
    static bool WaitForExplorerReady(unsigned long timeoutMs = 5000);
    static void SignalCurtainVisible();
};

} // namespace lequ
