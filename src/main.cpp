#include "core/Types.hpp"
#include "core/HardwareProfiler.hpp"
#include "core/ThemeBackup.hpp"
#include "core/BootPersistence.hpp"
#include "core/SystemThemer.hpp"
#include "core/WindowGlassifier.hpp"
#include "core/AudioEngine.hpp"
#include "core/SpotlightIndex.hpp"
#include "core/WindowSnapper.hpp"
#include "gfx/D3DContext.hpp"
#include "gfx/GlassRenderer.hpp"
#include "ui/SplashWindow.hpp"
#include "ui/WallpaperHost.hpp"
#include "ui/TopBarWindow.hpp"
#include "ui/DockWindow.hpp"
#include "ui/ControlCenter.hpp"
#include "ui/SpotlightWindow.hpp"
#include "ui/WidgetsOverlay.hpp"
#include "ui/ShellOverlay.hpp"
#include "ui/StudioWindow.hpp"
#include "ui/TrafficLightsOverlay.hpp"
#include "ui/TrayController.hpp"

#include <windows.h>
#include <unknwn.h>
#include <shellapi.h>
#include <iphlpapi.h>
#include <commdlg.h>
#include <winrt/Windows.Foundation.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <thread>

using namespace lequ;

namespace {

struct CpuSampler {
    ULONGLONG prevIdle = 0, prevKernel = 0, prevUser = 0;
    bool hasPrev = false;

    float SampleCpuPct() {
        FILETIME ftIdle{}, ftKernel{}, ftUser{};
        if (!GetSystemTimes(&ftIdle, &ftKernel, &ftUser)) return 0.0f;
        auto toU64 = [](FILETIME ft) -> ULONGLONG {
            return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        };
        ULONGLONG idle = toU64(ftIdle), kern = toU64(ftKernel), usr = toU64(ftUser);
        if (!hasPrev) {
            prevIdle = idle; prevKernel = kern; prevUser = usr; hasPrev = true;
            return 0.0f;
        }
        ULONGLONG dIdle = idle - prevIdle;
        ULONGLONG dTotal = (kern - prevKernel) + (usr - prevUser);
        prevIdle = idle; prevKernel = kern; prevUser = usr;
        if (dTotal == 0) return 0.0f;
        return std::clamp(static_cast<float>(dTotal - dIdle) * 100.0f / static_cast<float>(dTotal), 0.0f, 100.0f);
    }
};

struct NetSampler {
    uint64_t prevIn = 0, prevOut = 0;
    bool hasPrev = false;

    void SampleKBps(float dtSec, float& outDownKBps, float& outUpKBps) {
        DWORD sz = 0;
        if (GetIfTable(nullptr, &sz, FALSE) != ERROR_INSUFFICIENT_BUFFER || sz == 0) return;
        std::vector<BYTE> buf(sz);
        auto* tbl = reinterpret_cast<MIB_IFTABLE*>(buf.data());
        if (GetIfTable(tbl, &sz, FALSE) != NO_ERROR) return;

        uint64_t totalIn = 0, totalOut = 0;
        for (DWORD i = 0; i < tbl->dwNumEntries; ++i) {
            const auto& row = tbl->table[i];
            if (row.dwType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            if (row.dwOperStatus == IF_OPER_STATUS_OPERATIONAL) {
                totalIn += row.dwInOctets;
                totalOut += row.dwOutOctets;
            }
        }
        if (hasPrev && dtSec > 0.05f && totalIn >= prevIn && totalOut >= prevOut) {
            outDownKBps = static_cast<float>(totalIn - prevIn) / (1024.0f * dtSec);
            outUpKBps = static_cast<float>(totalOut - prevOut) / (1024.0f * dtSec);
        }
        prevIn = totalIn;
        prevOut = totalOut;
        hasPrev = true;
    }
};

void LaunchTargetPath(const std::wstring& path, const std::wstring& args = L"") {
    if (path.empty()) return;
    ShellExecuteW(nullptr, L"open", path.c_str(), args.empty() ? nullptr : args.c_str(), nullptr, SW_SHOWNORMAL);
}

void ExportPresetDialog(HWND owner, const ThemePreset& theme) {
    std::wstring dir = GetLequDataDir() + L"\\presets";
    EnsureDirectoryExists(dir);
    wchar_t fileBuf[MAX_PATH] = L"my_liquid_theme.lequ";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Lequ Theme (*.lequ)\0*.lequ\0JSON (*.json)\0*.json\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = dir.c_str();
    ofn.lpstrDefExt = L"lequ";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (GetSaveFileNameW(&ofn)) {
        std::string json = SerializeThemePresetJson(theme);
        std::ofstream f(ofn.lpstrFile, std::ios::binary | std::ios::trunc);
        if (f) f.write(json.data(), static_cast<std::streamsize>(json.size()));
    }
}

void CopyTextToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hg) {
        if (void* ptr = GlobalLock(hg)) {
            std::memcpy(ptr, text.c_str(), bytes);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
}

std::wstring ReadTextFromClipboard(HWND owner) {
    std::wstring res;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(owner)) return res;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* txt = static_cast<const wchar_t*>(GlobalLock(h))) {
            res = txt;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return res;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool isShellBoot = false;
    bool isUserinit = false;
    bool isAutostart = false;
    bool isRestoreCli = false;
    bool isEnableZF = false;
    bool isDisableZF = false;

    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--shell-boot") == 0) isShellBoot = true;
        else if (wcscmp(argv[i], L"--userinit") == 0) isUserinit = true;
        else if (wcscmp(argv[i], L"--autostart") == 0) isAutostart = true;
        else if (wcscmp(argv[i], L"--restore") == 0) isRestoreCli = true;
        else if (wcscmp(argv[i], L"--enable-zero-flash") == 0) isEnableZF = true;
        else if (wcscmp(argv[i], L"--disable-zero-flash") == 0) isDisableZF = true;
    }
    if (argv) LocalFree(argv);

    if (isUserinit) return BootPersistence::RunUserinitShim();
    if (isEnableZF) return BootPersistence::ApplyWinlogonShellDirect(true) ? 0 : 1;
    if (isDisableZF) return BootPersistence::ApplyWinlogonShellDirect(false) ? 0 : 1;

    if (isRestoreCli) {
        if (HWND existing = FindWindowW(L"LequTrayMsgWindow", L"LequOS_TrayHost")) {
            PostMessageW(existing, WM_LEQU_RESTORE_EXIT, 0, 0);
            for (int i = 0; i < 30 && IsWindow(existing); ++i) Sleep(100);
        }
        if (BootPersistence::IsZeroFlashShellEnabled()) {
            BootPersistence::EnableZeroFlashShell(false, true);
        }
        BootPersistence::SetAutoStartEnabled(false);
        RestoreOriginalWindowsState();
        MessageBoxW(nullptr, L"Original Windows theme, wallpaper, cursors, taskbar & shell have been restored.",
                    L"Lequ OS Restore", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    if (isShellBoot && BootPersistence::IsShiftEmergencyBypassHeld()) {
        BootPersistence::SignalCurtainVisible();
        BootPersistence::SpawnExplorerBehindCurtain();
        return 0;
    }

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\LequOS_SingleInstance_v2");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!isAutostart && !isShellBoot) {
            if (HWND existing = FindWindowW(L"LequTrayMsgWindow", L"LequOS_TrayHost")) {
                PostMessageW(existing, WM_LEQU_SHOW_STUDIO, 0, 0);
            }
        }
        CloseHandle(hMutex);
        return 0;
    }

    AppConfig cfg{};
    LoadConfig(cfg);
    HardwareInfo hw = ProbeHardware();
    cfg.detectedTier = hw.recommendedTier;
    ThemePreset activeTheme = ResolveActiveTheme(cfg);

    D3DContext d3d;
    if (!d3d.Init()) {
        if (isShellBoot) BootPersistence::SpawnExplorerBehindCurtain();
        MessageBoxW(nullptr, L"Direct3D 11 graphics initialization failed.", L"Lequ OS", MB_OK | MB_ICONERROR);
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    GlassRenderer glass;
    glass.Init(&d3d);

    AudioEngine audio;
    audio.Init(cfg.musicReactive && !cfg.gamingFocusMode);

    // Paint the "Lequ OS" curtain/splash IMMEDIATELY before Explorer draws anything in --shell-boot mode
    SplashWindow splash;
    const bool fastReveal = (isAutostart || isShellBoot) && (cfg.restartBootSpeed == BootSpeed::InstantFade);
    if (splash.Create(hInst, &d3d, &glass, isShellBoot)) {
        splash.SetStatusText(isShellBoot ? L"Lequ OS Instant Boot…" : L"Infusing Liquid Glass Experience…", 0.20f);
        splash.ShowImmediate();
        splash.RenderFrame(0.05f, activeTheme, 1.0f);
        if (isShellBoot) BootPersistence::SignalCurtainVisible();
        if (!fastReveal) audio.PlayBootChime(cfg.glassSounds);
    } else if (isShellBoot) {
        BootPersistence::SignalCurtainVisible();
    }

    if (isShellBoot) {
        BootPersistence::SpawnExplorerBehindCurtain();
        splash.SetStatusText(L"Preparing Desktop Shell…", 0.42f);
        splash.RenderFrame(0.25f, activeTheme, 1.0f);
        BootPersistence::WaitForExplorerReady(5000);
    }

    // Snapshot original Windows state safely & apply system transformations
    CaptureBackupIfNeeded();
    SetActiveSessionFlag(true);
    BootPersistence::EnsureInstalledInUserData();
    BootPersistence::SetAutoStartEnabled(cfg.autoStartTask);

    if (splash.IsOpen()) {
        splash.SetStatusText(L"Transforming Windows Glass, Taskbar & Cursors…", 0.65f);
        splash.RenderFrame(0.45f, activeTheme, 1.0f);
    }
    SystemThemer::ApplySystemTheme(cfg, activeTheme, hw);

    if (cfg.syncNativeWallpaper) {
        ThemePreset snapTheme = activeTheme;
        std::thread([snapTheme]() {
            SystemThemer::SyncNativeWallpaperAndLockScreen(snapTheme, 1280, 720);
        }).detach();
    }

    SpotlightIndex spotlightIdx;
    spotlightIdx.BuildAsync();

    WallpaperHost wallpaper;
    bool wallpaperReady = false;
    if (cfg.liveWallpaper) {
        wallpaperReady = wallpaper.Init(hInst, &d3d, cfg, hw);
    }

    WindowGlassifier glassifier;
    glassifier.Start(cfg, activeTheme, hw);

    WindowSnapper snapper;
    snapper.Init(hInst);

    bool running = true;
    bool restoringExit = false;
    bool cachedZeroFlash = BootPersistence::IsZeroFlashShellEnabled();

    // Declare UI controllers
    TopBarWindow topBar;
    DockWindow dock;
    ControlCenter controlCenter;
    SpotlightWindow spotlightWin;
    WidgetsOverlay widgetsOverlay;
    ShellOverlay shellOverlay;
    StudioWindow studio;
    TrafficLightsOverlay trafficLights;
    TrayController tray;

    auto applyLiveConfig = [&]() {
        activeTheme = ResolveActiveTheme(cfg);
        SaveConfig(cfg);
        if (cfg.liveWallpaper && !cfg.gamingFocusMode) {
            if (!wallpaperReady) wallpaperReady = wallpaper.Init(hInst, &d3d, cfg, hw);
        } else if (wallpaperReady) {
            wallpaper.Shutdown();
            wallpaperReady = false;
        }
        audio.SetLoopbackEnabled(cfg.musicReactive && !cfg.gamingFocusMode && EffectiveTier(cfg, hw) != RenderTier::UltraEco);
        SystemThemer::ApplySystemTheme(cfg, activeTheme, hw);
        if (!cfg.liveWallpaper && cfg.syncNativeWallpaper) {
            ThemePreset snapTheme = activeTheme;
            std::thread([snapTheme]() {
                SystemThemer::SyncNativeWallpaperAndLockScreen(snapTheme, 1280, 720);
            }).detach();
        }
        glassifier.UpdateSettings(cfg, activeTheme, hw);
        dock.SyncPins(cfg);
    };

    auto triggerRestoreAndExit = [&]() {
        restoringExit = true;
        running = false;
    };

    auto executeHotCorner = [&](HotCornerAction act) {
        switch (act) {
            case HotCornerAction::Launchpad: shellOverlay.OpenLaunchpad(); break;
            case HotCornerAction::ControlCenter: controlCenter.Toggle(); break;
            case HotCornerAction::ZenLock: shellOverlay.OpenZenLock(); break;
            case HotCornerAction::Spotlight: spotlightWin.OpenSpotlight(); break;
            case HotCornerAction::PeekDesktop:
                keybd_event(VK_LWIN, 0, 0, 0);
                keybd_event('D', 0, 0, 0);
                keybd_event('D', 0, KEYEVENTF_KEYUP, 0);
                keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
                break;
            default: break;
        }
    };

    topBar.Create(hInst, &d3d, &glass, hw, TopBarCallbacks{
        [&]() { audio.PlayGlassClick(cfg.glassSounds); studio.Open(); },
        [&]() { audio.PlayGlassClick(cfg.glassSounds); controlCenter.Toggle(); },
        [&]() { audio.PlaySoftWhoosh(cfg.glassSounds); spotlightWin.OpenSpotlight(); },
        [&]() { audio.PlaySoftWhoosh(cfg.glassSounds); shellOverlay.OpenLaunchpad(); },
        [&]() { audio.MediaPlayPause(); },
        [&]() { audio.PlayGlassClick(cfg.glassSounds); LaunchTargetPath(L"explorer.exe"); },
        [&]() { audio.PlayGlassClick(cfg.glassSounds); spotlightWin.OpenClipboardHistory(); },
        [&]() { shellOverlay.OpenZenLock(); },
        [&]() { snapper.SnapForegroundWindow(SnapZone::CenterFocus, topBar.IsVisible(), dock.IsVisible()); }
    });

    dock.Create(hInst, &d3d, &glass, hw, DockCallbacks{
        [&]() { audio.PlaySoftWhoosh(cfg.glassSounds); shellOverlay.OpenLaunchpad(); },
        [&]() { audio.PlaySoftWhoosh(cfg.glassSounds); spotlightWin.OpenSpotlight(); },
        [&]() { audio.PlayGlassClick(cfg.glassSounds); studio.Open(); },
        [&](const std::wstring& path, const std::wstring& args) {
            audio.PlayGlassClick(cfg.glassSounds);
            LaunchTargetPath(path, args);
        }
    });
    dock.SyncPins(cfg);

    controlCenter.Create(hInst, &d3d, &glass, &audio, hw, ControlCenterCallbacks{
        [&](const std::wstring& id) { cfg.useCustomTheme = false; cfg.activeThemeId = id; applyLiveConfig(); },
        [&](RenderTier tier) {
            cfg.preferredTier = tier;
            applyLiveConfig();
            topBar.ShowOsdToast(std::wstring(L"Tier: ") + TierDisplayName(EffectiveTier(cfg, hw)), 1.0f);
        },
        [&]() {
            cfg.gamingFocusMode = !cfg.gamingFocusMode;
            applyLiveConfig();
            topBar.ShowOsdToast(cfg.gamingFocusMode ? L"Gaming / Focus Mode ON" : L"Full Liquid Glass Active", cfg.gamingFocusMode ? 0.25f : 1.0f);
        },
        [&]() { cfg.windowGlassifier = !cfg.windowGlassifier; applyLiveConfig(); },
        [&]() { cfg.musicReactive = !cfg.musicReactive; applyLiveConfig(); },
        [&]() { cfg.widgets.enabled = !cfg.widgets.enabled; SaveConfig(cfg); },
        [&]() { studio.Open(); },
        [&]() { triggerRestoreAndExit(); }
    });

    spotlightWin.Create(hInst, &d3d, &glass, &spotlightIdx, hw, [&](const SpotlightEntry& entry) {
        audio.PlayGlassClick(cfg.glassSounds);
        if (entry.actionId.rfind(L"copy:", 0) == 0) {
            CopyTextToClipboard(tray.MessageHwnd(), entry.actionId.substr(5));
            topBar.ShowOsdToast(L"Copied to Clipboard", 1.0f);
            return;
        }
        if (entry.actionId == L"cmd:studio") studio.Open();
        else if (entry.actionId == L"cmd:zen") shellOverlay.OpenZenLock();
        else if (entry.actionId == L"cmd:launchpad") shellOverlay.OpenLaunchpad();
        else if (entry.actionId == L"cmd:focus") { cfg.gamingFocusMode = !cfg.gamingFocusMode; applyLiveConfig(); }
        else if (entry.actionId == L"cmd:restore") triggerRestoreAndExit();
        else if (entry.actionId == L"cmd:lock") LockWorkStation();
        else if (entry.actionId == L"cmd:sleep") LaunchTargetPath(L"rundll32.exe", L"powrprof.dll,SetSuspendState 0,1,0");
        else if (entry.actionId == L"cmd:restart") LaunchTargetPath(L"shutdown.exe", L"/r /t 0");
        else if (entry.actionId.rfind(L"cmd:theme_", 0) == 0) {
            cfg.useCustomTheme = false;
            cfg.activeThemeId = entry.actionId.substr(10);
            applyLiveConfig();
            topBar.ShowOsdToast(L"Theme Applied: " + activeTheme.name, 1.0f);
        } else if (entry.actionId == L"cmd:bench") {
            RenderTier best = RecommendTierFromFrameTimeMs(wallpaper.AverageGpuFrameMs(), hw);
            cfg.preferredTier = best;
            applyLiveConfig();
            topBar.ShowOsdToast(std::wstring(L"Optimized: ") + TierDisplayName(best), 1.0f);
        } else {
            LaunchTargetPath(entry.actionId);
        }
    });

    widgetsOverlay.Create(hInst, &d3d, &glass, &audio, hw, [&](const WidgetLayout&) {
        SaveConfig(cfg);
    });

    shellOverlay.Create(hInst, &d3d, &glass, &spotlightIdx, hw, [&](const std::wstring& path) {
        audio.PlayGlassClick(cfg.glassSounds);
        LaunchTargetPath(path);
    });

    studio.Create(hInst, &d3d, &glass, hw, StudioCallbacks{
        [&]() { applyLiveConfig(); },
        [&]() { activeTheme = ResolveActiveTheme(cfg); },
        [&]() {
            RenderTier best = RecommendTierFromFrameTimeMs(wallpaper.AverageGpuFrameMs(), hw);
            cfg.preferredTier = best;
            applyLiveConfig();
            topBar.ShowOsdToast(std::wstring(L"PC Optimized → ") + TierDisplayName(best), 1.0f);
        },
        [&]() {
            if (SystemThemer::SyncNativeWallpaperAndLockScreen(activeTheme, 1280, 720)) {
                topBar.ShowOsdToast(L"Synced Native Wallpaper & Lock Screen", 1.0f);
            }
        },
        [&](bool enable) {
            bool ok = BootPersistence::EnableZeroFlashShell(enable, true);
            cachedZeroFlash = BootPersistence::IsZeroFlashShellEnabled();
            cfg.zeroFlashShellBoot = cachedZeroFlash;
            SaveConfig(cfg);
            topBar.ShowOsdToast(ok
                ? (cfg.zeroFlashShellBoot ? L"Zero-Flash Shell Boot Enabled" : L"Zero-Flash Shell Boot Disabled")
                : L"Admin permission cancelled", 1.0f);
        },
        [&]() { ExportPresetDialog(tray.MessageHwnd(), activeTheme); },
        [&]() { triggerRestoreAndExit(); }
    });

    // Wait: create TrafficLightsOverlay right after Studio!
    trafficLights.Create(hInst, &d3d, &glass);

    tray.Create(hInst, TrayCallbacks{
        [&]() { studio.Open(); },
        [&]() { controlCenter.Toggle(); },
        [&]() { spotlightWin.OpenSpotlight(); },
        [&]() { shellOverlay.OpenLaunchpad(); },
        [&]() { shellOverlay.OpenZenLock(); },
        [&]() { cfg.gamingFocusMode = !cfg.gamingFocusMode; applyLiveConfig(); },
        [&]() { triggerRestoreAndExit(); },
        [&]() {
            wallpaper.ReattachToDesktop();
            SystemThemer::SetTaskbarVisibilityAndBlur(cfg.hideNativeTaskbar, activeTheme, hw.isWindows11);
        },
        [&]() {
            std::wstring txt = ReadTextFromClipboard(tray.MessageHwnd());
            if (!txt.empty()) spotlightIdx.RecordClipboardText(txt);
        },
        [&](int hkId) {
            switch (hkId) {
                case 1: audio.PlaySoftWhoosh(cfg.glassSounds); spotlightWin.OpenSpotlight(); break;
                case 2: audio.PlaySoftWhoosh(cfg.glassSounds); shellOverlay.OpenLaunchpad(); break;
                case 3: shellOverlay.OpenZenLock(); break;
                case 4: spotlightWin.OpenClipboardHistory(); break;
                case 5: shellOverlay.OpenOrCycleAltTab(); break;
                case 6: snapper.SnapForegroundWindow(SnapZone::LeftHalf, topBar.IsVisible(), dock.IsVisible()); break;
                case 7: snapper.SnapForegroundWindow(SnapZone::RightHalf, topBar.IsVisible(), dock.IsVisible()); break;
                case 8: snapper.SnapForegroundWindow(SnapZone::Maximize, topBar.IsVisible(), dock.IsVisible()); break;
                case 9: snapper.SnapForegroundWindow(SnapZone::CenterFocus, topBar.IsVisible(), dock.IsVisible()); break;
            }
        }
    });

    // Finalize splash & reveal Lequ OS desktop smoothly
    if (splash.IsOpen()) {
        splash.SetStatusText(L"Lequ OS Ready", 1.0f);
        splash.RenderFrame(0.95f, activeTheme, 1.0f);
        if (!fastReveal) Sleep(280);
        splash.FadeOutAndClose(fastReveal ? 280 : 620, activeTheme);
    }

    // Main loop state
    LARGE_INTEGER freq{}, lastTick{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&lastTick);
    float totalTime = 0.0f;
    float slowSampleTimer = 0.0f;
    float enforceTimer = 0.0f;
    float glassSweepTimer = 0.0f;
    float dayNightTimer = 0.0f;

    CpuSampler cpuSampler;
    NetSampler netSampler;
    TelemetryStats stats{};
    stats.totalRamGB = static_cast<float>(hw.totalRamMB) / 1024.0f;

    // Hot corner state & self CPU <3% budget guard
    int activeCorner = -1;
    float cornerDwell = 0.0f;
    bool cornerFired = false;
    std::wstring lastExternalProc;
    float selfCpuPct = 0.0f;
    int budgetExtraSleepMs = 0;
    ULONGLONG prevProcKernel = 0, prevProcUser = 0;
    LARGE_INTEGER prevSelfWall = lastTick;
    bool hasPrevSelf = false;
    float selfBudgetTimer = 0.0f;

    while (running) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - lastTick.QuadPart) / std::max<LONGLONG>(1, freq.QuadPart);
        lastTick = now;
        dt = std::clamp(dt, 0.001f, 0.25f);
        totalTime += dt;

        // 1.5-second telemetry, self CPU <3% limiter, and external app tracker
        slowSampleTimer += dt;
        selfBudgetTimer += dt;
        if (slowSampleTimer >= 1.5f) {
            float sampleDt = slowSampleTimer;
            slowSampleTimer = 0.0f;

            stats.cpuPct = cpuSampler.SampleCpuPct();
            MEMORYSTATUSEX ms{};
            ms.dwLength = sizeof(ms);
            if (GlobalMemoryStatusEx(&ms)) {
                stats.ramPct = static_cast<float>(ms.dwMemoryLoad);
                stats.usedRamGB = static_cast<float>(ms.ullTotalPhys - ms.ullAvailPhys) / (1024.0f * 1024.0f * 1024.0f);
            }
            netSampler.SampleKBps(sampleDt, stats.netDownKBps, stats.netUpKBps);

            if (HWND fg = GetForegroundWindow()) {
                std::wstring pn = WindowGlassifier::GetWindowProcessName(fg);
                if (!pn.empty() && pn != L"lequos.exe" && pn != L"explorer.exe") {
                    lastExternalProc = std::move(pn);
                }
            }
        }

        if (selfBudgetTimer >= 1.5f) {
            selfBudgetTimer = 0.0f;
            FILETIME ct{}, et{}, kt{}, ut{};
            if (GetProcessTimes(GetCurrentProcess(), &ct, &et, &kt, &ut)) {
                auto toU64 = [](FILETIME f) -> ULONGLONG {
                    return (static_cast<ULONGLONG>(f.dwHighDateTime) << 32) | f.dwLowDateTime;
                };
                ULONGLONG k = toU64(kt), u = toU64(ut);
                double wallSec = static_cast<double>(now.QuadPart - prevSelfWall.QuadPart) / std::max<LONGLONG>(1, freq.QuadPart);
                if (hasPrevSelf && wallSec > 0.2) {
                    double cpuSec = static_cast<double>((k - prevProcKernel) + (u - prevProcUser)) / 10000000.0;
                    selfCpuPct = static_cast<float>((cpuSec / (wallSec * std::max(1u, hw.cpuCores))) * 100.0);
                    if (selfCpuPct > 2.2f) {
                        budgetExtraSleepMs = std::min(180, budgetExtraSleepMs + 25);
                        if (selfCpuPct > 2.8f && cfg.liveWallpaper && wallpaperReady) {
                            wallpaper.Shutdown();
                            wallpaperReady = false;
                            cfg.liveWallpaper = false;
                        }
                    } else if (selfCpuPct < 1.5f && budgetExtraSleepMs > 0) {
                        budgetExtraSleepMs = std::max(0, budgetExtraSleepMs - 10);
                    }
                }
                prevProcKernel = k;
                prevProcUser = u;
                prevSelfWall = now;
                hasPrevSelf = true;
            }
        }

        glassSweepTimer += dt;
        if (glassSweepTimer >= 1.2f) {
            glassSweepTimer = 0.0f;
            glassifier.Tick();
        }

        enforceTimer += dt;
        if (enforceTimer >= 0.35f) {
            enforceTimer = 0.0f;
            SystemThemer::EnforceTaskbarAndDesktop(cfg.hideNativeTaskbar, cfg.hideDesktopIconsOnIdle);
        }

        dayNightTimer += dt;
        if (dayNightTimer >= 30.0f) {
            dayNightTimer = 0.0f;
            if (cfg.autoDayNight) {
                ThemePreset nextT = ResolveActiveTheme(cfg);
                if (nextT.darkMode != activeTheme.darkMode) {
                    activeTheme = nextT;
                    SystemThemer::ApplySystemTheme(cfg, activeTheme, hw);
                    glassifier.UpdateSettings(cfg, activeTheme, hw);
                }
            }
        }

        // Hot corners detection (350ms dwell)
        if (!cfg.gamingFocusMode && shellOverlay.Mode() == ShellMode::Closed) {
            POINT pt{};
            GetCursorPos(&pt);
            HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            GetMonitorInfoW(prim, &mi);
            int corner = -1;
            const int th = 5;
            if (pt.x <= mi.rcMonitor.left + th && pt.y <= mi.rcMonitor.top + th) corner = 0;
            else if (pt.x >= mi.rcMonitor.right - th && pt.y <= mi.rcMonitor.top + th) corner = 1;
            else if (pt.x <= mi.rcMonitor.left + th && pt.y >= mi.rcMonitor.bottom - th) corner = 2;
            else if (pt.x >= mi.rcMonitor.right - th && pt.y >= mi.rcMonitor.bottom - th) corner = 3;

            if (corner != activeCorner) {
                activeCorner = corner;
                cornerDwell = 0.0f;
                cornerFired = false;
            } else if (corner >= 0 && !cornerFired) {
                cornerDwell += dt;
                if (cornerDwell >= 0.35f) {
                    cornerFired = true;
                    HotCornerAction actions[4] = {
                        cfg.cornerTopLeft, cfg.cornerTopRight, cfg.cornerBottomLeft, cfg.cornerBottomRight
                    };
                    executeHotCorner(actions[corner]);
                }
            }
        }

        const AudioBands bands = audio.GetBands();
        const NowPlayingInfo media = audio.GetNowPlaying();

        if (cfg.liveWallpaper && wallpaperReady) {
            wallpaper.RenderTick(dt, totalTime, cfg, activeTheme, hw, bands);
        }
        topBar.UpdateAndRender(dt, totalTime, cfg, activeTheme, hw, bands, media, stats.cpuPct, stats.ramPct);
        dock.UpdateAndRender(dt, totalTime, cfg, activeTheme, hw);
        controlCenter.UpdateAndRender(dt, cfg, activeTheme, hw);
        spotlightWin.Render(totalTime, activeTheme, hw);
        widgetsOverlay.UpdateAndRender(dt, totalTime, cfg, activeTheme, stats, media);
        shellOverlay.UpdateAndRender(dt, totalTime, cfg, activeTheme, hw, media);
        studio.UpdateAndRender(totalTime, cfg, activeTheme, hw, wallpaperReady ? wallpaper.AverageGpuFrameMs() : 0.0,
                               stats.cpuPct, stats.ramPct, cachedZeroFlash,
                               wallpaperReady ? wallpaper.IsOccludedPaused() : true, lastExternalProc, selfCpuPct);
        trafficLights.UpdateAndRender(cfg, activeTheme);
        snapper.Update(cfg, activeTheme, topBar.IsVisible(), dock.IsVisible());

        // Event-driven wait: wakes immediately on user input/hover, sleeps ~115ms+ at rest (<0.3% idle CPU)
        const bool activeAnim = dock.IsAnimating() || topBar.IsAnimating() ||
                                (shellOverlay.Mode() != ShellMode::Closed) ||
                                ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
        DWORD waitMs = activeAnim
            ? 16
            : ((cfg.liveWallpaper && wallpaperReady && !wallpaper.IsOccludedPaused() && !cfg.gamingFocusMode) ? 33 : 115);
        waitMs += static_cast<DWORD>(budgetExtraSleepMs);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, waitMs, QS_ALLINPUT);
    }

    // Clean shutdown
    SetActiveSessionFlag(false);
    tray.Shutdown();
    trafficLights.Shutdown();
    studio.Shutdown();
    shellOverlay.Shutdown();
    widgetsOverlay.Shutdown();
    spotlightWin.Shutdown();
    controlCenter.Shutdown();
    dock.Shutdown();
    topBar.Shutdown();
    snapper.Shutdown();
    if (wallpaperReady) wallpaper.Shutdown();
    audio.Shutdown();
    glassifier.StopAndRestore();

    if (restoringExit) {
        if (BootPersistence::IsZeroFlashShellEnabled()) {
            BootPersistence::EnableZeroFlashShell(false, true);
        }
        BootPersistence::SetAutoStartEnabled(false);
        RestoreOriginalWindowsState();
    }

    glass.Shutdown();
    d3d.Shutdown();
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
