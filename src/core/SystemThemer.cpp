#include "SystemThemer.hpp"
#include "ThemeBackup.hpp"
#include "../gfx/CursorPackGen.hpp"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace lequ {

namespace {

bool RegSetDword(HKEY root, const wchar_t* subkey, const wchar_t* name, uint32_t val) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    RegCloseKey(hKey);
    return r == ERROR_SUCCESS;
}

bool RegSetStr(HKEY root, const wchar_t* subkey, const wchar_t* name, const std::wstring& val, DWORD type = REG_SZ) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) return false;
    const wchar_t* valName = (name && name[0] == L'\0') ? nullptr : name;
    DWORD bytes = static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t));
    LONG r = RegSetValueExW(hKey, valName, 0, type, reinterpret_cast<const BYTE*>(val.c_str()), bytes);
    RegCloseKey(hKey);
    return r == ERROR_SUCCESS;
}

enum WINDOWCOMPOSITIONATTRIB {
    WCA_ACCENT_POLICY = 19
};

struct ACCENT_POLICY {
    int AccentState;
    int AccentFlags;
    DWORD GradientColor;
    int AnimationId;
};

struct WINDOWCOMPOSITIONATTRIBDATA {
    WINDOWCOMPOSITIONATTRIB Attrib;
    PVOID pvData;
    SIZE_T cbData;
};

using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);

void ApplyWcaAcrylic(HWND hwnd, DWORD abgrTint, int state = 4 /*ACCENT_ENABLE_ACRYLICBLURBEHIND*/) {
    if (!hwnd) return;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    auto fn = reinterpret_cast<SetWindowCompositionAttributeFn>(GetProcAddress(user32, "SetWindowCompositionAttribute"));
    if (!fn) return;
    ACCENT_POLICY pol{};
    pol.AccentState = state;
    pol.AccentFlags = 2;
    pol.GradientColor = abgrTint;
    WINDOWCOMPOSITIONATTRIBDATA data{ WCA_ACCENT_POLICY, &pol, sizeof(pol) };
    fn(hwnd, &data);
}

HWND FindShellDefView() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman) {
        HWND def = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
        if (def) return def;
    }
    struct Finder {
        HWND found = nullptr;
        static BOOL CALLBACK EnumProc(HWND h, LPARAM lp) {
            auto* f = reinterpret_cast<Finder*>(lp);
            HWND def = FindWindowExW(h, nullptr, L"SHELLDLL_DefView", nullptr);
            if (def) {
                f->found = def;
                return FALSE;
            }
            return TRUE;
        }
    } finder;
    EnumWindows(Finder::EnumProc, reinterpret_cast<LPARAM>(&finder));
    return finder.found;
}

} // namespace

void SystemThemer::ApplySystemTheme(const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw) {
    CaptureBackupIfNeeded();

    const wchar_t* kPers = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    const uint32_t lightBit = theme.darkMode ? 0u : 1u;
    RegSetDword(HKEY_CURRENT_USER, kPers, L"AppsUseLightTheme", lightBit);
    RegSetDword(HKEY_CURRENT_USER, kPers, L"SystemUsesLightTheme", lightBit);
    RegSetDword(HKEY_CURRENT_USER, kPers, L"EnableTransparency", 1);
    RegSetDword(HKEY_CURRENT_USER, kPers, L"ColorPrevalence", 1);

    const uint32_t abgrAccent = ColorToABGR(theme.accentGlow);
    const uint32_t argbCol = ColorToARGB(theme.accentGlow);
    const wchar_t* kDwm = L"SOFTWARE\\Microsoft\\Windows\\DWM";
    RegSetDword(HKEY_CURRENT_USER, kDwm, L"AccentColor", abgrAccent);
    RegSetDword(HKEY_CURRENT_USER, kDwm, L"ColorizationColor", argbCol);
    RegSetDword(HKEY_CURRENT_USER, kDwm, L"ColorPrevalence", 1);

    const wchar_t* kAdv = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
    RegSetDword(HKEY_CURRENT_USER, kAdv, L"UseCompactMode", 1);
    RegSetDword(HKEY_CURRENT_USER, kAdv, L"AutoCheckSelect", 0);

    SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"));
    SendNotifyMessageW(HWND_BROADCAST, WM_DWMCOLORIZATIONCOLORCHANGED, argbCol, 1);

    PatchWindowsTerminalAndConsole(theme);
    SetTaskbarVisibilityAndBlur(cfg.hideNativeTaskbar, theme, hw.isWindows11);
    ApplyGlassCursors(cfg.glassCursors, theme);
    SetDesktopIconsVisible(!cfg.hideDesktopIconsOnIdle);
}

void SystemThemer::SetTaskbarVisibilityAndBlur(bool hideTaskbar, const ThemePreset& theme, bool /*isWin11*/) {
    HWND tb = FindWindowW(L"Shell_TrayWnd", nullptr);
    HWND tb2 = FindWindowW(L"Shell_SecondaryTrayWnd", nullptr);

    if (hideTaskbar) {
        // Do NOT set ABS_AUTOHIDE so Windows never pops the taskbar up when hovering the bottom Dock!
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        abd.lParam = 0;
        SHAppBarMessage(ABM_SETSTATE, &abd);

        if (tb) {
            if (HRGN r = CreateRectRgn(0, 0, 0, 0); r && !SetWindowRgn(tb, r, TRUE)) DeleteObject(r);
            ShowWindow(tb, SW_HIDE);
        }
        if (tb2) {
            if (HRGN r = CreateRectRgn(0, 0, 0, 0); r && !SetWindowRgn(tb2, r, TRUE)) DeleteObject(r);
            ShowWindow(tb2, SW_HIDE);
        }

        // Reserve top 34px for the macOS Menu Bar cleanly & let bottom reclaim taskbar space
        HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(prim, &mi)) {
            HDC hdc = GetDC(nullptr);
            int logpx = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
            if (hdc) ReleaseDC(nullptr, hdc);
            int barH = static_cast<int>(34.0f * (logpx >= 96 ? logpx / 96.0f : 1.0f));
            RECT wa = mi.rcMonitor;
            wa.top += barH;
            SystemParametersInfoW(SPI_SETWORKAREA, 0, &wa, SPIF_SENDCHANGE);
        }
    } else {
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        abd.lParam = ABS_ALWAYSONTOP;
        SHAppBarMessage(ABM_SETSTATE, &abd);

        DWORD tint = theme.darkMode ? 0x88101624u : 0x55EAF4FFu;
        if (tb) {
            SetWindowRgn(tb, nullptr, TRUE);
            ShowWindow(tb, SW_SHOW);
            ApplyWcaAcrylic(tb, tint, 4);
        }
        if (tb2) {
            SetWindowRgn(tb2, nullptr, TRUE);
            ShowWindow(tb2, SW_SHOW);
            ApplyWcaAcrylic(tb2, tint, 4);
        }
    }
}

void SystemThemer::EnforceTaskbarAndDesktop(bool hideTaskbar, bool hideDesktopIcons) {
    if (hideTaskbar) {
        if (HWND tb = FindWindowW(L"Shell_TrayWnd", nullptr); tb && IsWindowVisible(tb)) {
            if (HRGN r = CreateRectRgn(0, 0, 0, 0); r && !SetWindowRgn(tb, r, TRUE)) DeleteObject(r);
            ShowWindow(tb, SW_HIDE);
        }
        if (HWND tb2 = FindWindowW(L"Shell_SecondaryTrayWnd", nullptr); tb2 && IsWindowVisible(tb2)) {
            if (HRGN r = CreateRectRgn(0, 0, 0, 0); r && !SetWindowRgn(tb2, r, TRUE)) DeleteObject(r);
            ShowWindow(tb2, SW_HIDE);
        }
    }
    if (hideDesktopIcons) {
        if (HWND defView = FindShellDefView()) {
            HWND listView = FindWindowExW(defView, nullptr, L"SysListView32", nullptr);
            if (listView && IsWindowVisible(listView)) ShowWindow(listView, SW_HIDE);
        }
    }
}

void SystemThemer::PatchWindowsTerminalAndConsole(const ThemePreset& theme) {
    // 1. Classic CMD / PowerShell console translucency
    RegSetDword(HKEY_CURRENT_USER, L"Console", L"ForceV2", 1);
    RegSetDword(HKEY_CURRENT_USER, L"Console", L"WindowAlpha", 214);

    // 2. Windows Terminal settings.json (useAcrylic + opacity + theme)
    wchar_t* localApp = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localApp)) || !localApp) return;
    std::wstring base(localApp);
    CoTaskMemFree(localApp);

    const std::wstring candidates[] = {
        base + L"\\Packages\\Microsoft.WindowsTerminal_8wekyb3d8bbwe\\LocalState\\settings.json",
        base + L"\\Packages\\Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe\\LocalState\\settings.json",
        base + L"\\Microsoft\\Windows Terminal\\settings.json"
    };

    std::wstring foundPath;
    for (const auto& c : candidates) {
        std::error_code ec;
        if (fs::exists(c, ec)) { foundPath = c; break; }
    }
    if (foundPath.empty()) return;

    const std::wstring wtBak = GetLequDataDir() + L"\\wt_settings_backup.json";
    std::error_code ec;
    if (!fs::exists(wtBak, ec)) {
        CopyFileW(foundPath.c_str(), wtBak.c_str(), TRUE);
        WindowsBackupState bs;
        if (LoadBackupState(bs) && bs.valid && bs.wtSettingsOrigin.empty()) {
            bs.wtSettingsOrigin = foundPath;
            SaveBackupState(bs);
        }
    }

    std::ifstream in(foundPath, std::ios::binary);
    if (!in) return;
    std::ostringstream ss;
    ss << in.rdbuf();
    in.close();
    std::string json = ss.str();
    if (json.empty()) return;

    auto replaceOrInsertInsideDefaults = [&](const std::string& key, const std::string& valExpr) {
        size_t profPos = json.find("\"profiles\"");
        if (profPos == std::string::npos) return;
        size_t defPos = json.find("\"defaults\"", profPos);
        if (defPos == std::string::npos) {
            size_t brace = json.find('{', profPos);
            if (brace == std::string::npos) return;
            json.insert(brace + 1, "\n        \"defaults\": {\n            \"" + key + "\": " + valExpr + "\n        },");
            return;
        }
        size_t defBrace = json.find('{', defPos);
        size_t defEnd = json.find('}', defBrace);
        if (defBrace == std::string::npos || defEnd == std::string::npos) return;
        std::string needle = "\"" + key + "\"";
        size_t kPos = json.find(needle, defBrace);
        if (kPos != std::string::npos && kPos < defEnd) {
            size_t colon = json.find(':', kPos + needle.size());
            if (colon != std::string::npos && colon < defEnd) {
                size_t valStart = colon + 1;
                while (valStart < defEnd && (json[valStart] == ' ' || json[valStart] == '\t')) ++valStart;
                size_t valEnd = json.find_first_of(",\r\n}", valStart);
                if (valEnd != std::string::npos && valEnd <= defEnd) {
                    json.replace(valStart, valEnd - valStart, valExpr);
                }
            }
        } else {
            json.insert(defBrace + 1, "\n            \"" + key + "\": " + valExpr + ",");
        }
    };

    replaceOrInsertInsideDefaults("useAcrylic", "true");
    replaceOrInsertInsideDefaults("opacity", "72");

    // Also ensure top-level theme matches Light/Dark glass
    size_t thPos = json.find("\"theme\"");
    if (thPos != std::string::npos && thPos < json.find("\"profiles\"")) {
        size_t colon = json.find(':', thPos);
        size_t q1 = json.find('"', colon);
        size_t q2 = (q1 != std::string::npos) ? json.find('"', q1 + 1) : std::string::npos;
        if (q1 != std::string::npos && q2 != std::string::npos) {
            json.replace(q1, q2 - q1 + 1, theme.darkMode ? "\"dark\"" : "\"light\"");
        }
    }

    std::ofstream out(foundPath, std::ios::binary | std::ios::trunc);
    if (out) out.write(json.data(), static_cast<std::streamsize>(json.size()));
}

void SystemThemer::SetDesktopIconsVisible(bool visible) {
    RegSetDword(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                L"HideIcons", visible ? 0u : 1u);
    if (HWND defView = FindShellDefView()) {
        HWND listView = FindWindowExW(defView, nullptr, L"SysListView32", nullptr);
        if (listView) ShowWindow(listView, visible ? SW_SHOW : SW_HIDE);
    }
}

void SystemThemer::ApplyGlassCursors(bool enable, const ThemePreset& theme) {
    if (!enable) {
        WindowsBackupState bak;
        if (LoadBackupState(bak) && bak.valid) {
            for (const auto& ce : bak.cursors) {
                if (ce.existed) RegSetStr(HKEY_CURRENT_USER, L"Control Panel\\Cursors", ce.valueName.c_str(), ce.valueData, REG_EXPAND_SZ);
            }
            SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        }
        return;
    }

    GeneratedCursorPaths paths{};
    if (!GenerateGlassCursorPack(theme, paths)) return;

    const wchar_t* kCur = L"Control Panel\\Cursors";
    RegSetStr(HKEY_CURRENT_USER, kCur, L"", L"Lequ OS Liquid Glass");
    RegSetStr(HKEY_CURRENT_USER, kCur, L"Arrow", paths.arrow);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"Hand", paths.hand);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"IBeam", paths.ibeam);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"Wait", paths.wait);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"AppStarting", paths.appStarting);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"SizeNS", paths.sizeNS);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"SizeWE", paths.sizeWE);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"SizeNWSE", paths.sizeNWSE);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"SizeNESW", paths.sizeNESW);
    RegSetStr(HKEY_CURRENT_USER, kCur, L"SizeAll", paths.sizeAll);
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

bool SystemThemer::SyncNativeWallpaperAndLockScreen(const ThemePreset& theme, int width, int height) {
    width = std::clamp(width, 640, 1280);
    height = std::clamp(height, 360, 720);

    // Render crisp fluid liquid-glass gradient snapshot into BGRA buffer (CPU fast path once per theme change)
    std::vector<uint8_t> bgra(static_cast<size_t>(width) * height * 4);
    const float invW = 1.0f / static_cast<float>(width);
    const float invH = 1.0f / static_cast<float>(height);
    const float aspect = static_cast<float>(width) * invH;

    for (int y = 0; y < height; ++y) {
        float v = static_cast<float>(y) * invH;
        for (int x = 0; x < width; ++x) {
            float u = static_cast<float>(x) * invW;
            float px = (u - 0.5f) * aspect;
            float py = (v - 0.5f);

            float f1 = std::sin(px * 2.1f + std::cos(py * 1.7f)) + std::cos(py * 2.4f + std::sin(px * 1.9f)) * 0.85f;
            float f2 = std::sin((px + f1 * 0.2f) * 1.5f) + std::cos((py - f1 * 0.15f) * 1.7f);
            float wA = std::clamp(0.5f + 0.5f * std::sin(f1 * 1.15f + 0.4f), 0.0f, 1.0f);
            float wB = std::clamp(0.5f + 0.5f * std::cos(f2 * 1.25f - 0.7f), 0.0f, 1.0f);
            float caustic = std::pow(std::clamp(1.0f - std::fabs(std::sin(f1 + f2)), 0.0f, 1.0f), 4.0f);

            ColorF col = LerpColor(theme.bgBase, theme.colorA, wA * 0.78f);
            col = LerpColor(col, theme.colorB, wB * 0.65f);
            col.r += theme.colorC.r * caustic * 0.28f;
            col.g += theme.colorC.g * caustic * 0.28f;
            col.b += theme.colorC.b * caustic * 0.28f;

            // Soft refractive glass orb sheen
            float od = std::hypot(px + 0.15f, py + 0.05f);
            if (od < 0.26f) {
                float rim = std::pow(od / 0.26f, 3.0f) * 0.36f;
                col.r += theme.colorC.r * rim;
                col.g += theme.colorC.g * rim;
                col.b += theme.colorC.b * rim;
            }

            size_t idx = (static_cast<size_t>(y) * width + x) * 4;
            bgra[idx + 0] = static_cast<uint8_t>(std::clamp(col.b, 0.0f, 1.0f) * 255.0f);
            bgra[idx + 1] = static_cast<uint8_t>(std::clamp(col.g, 0.0f, 1.0f) * 255.0f);
            bgra[idx + 2] = static_cast<uint8_t>(std::clamp(col.r, 0.0f, 1.0f) * 255.0f);
            bgra[idx + 3] = 255;
        }
    }

    const std::wstring outPng = GetLequDataDir() + L"\\lequ_synced_wallpaper.png";
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool didInit = SUCCEEDED(hr);

    bool saved = false;
    IWICImagingFactory* wic = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IWICImagingFactory, reinterpret_cast<void**>(&wic))) && wic) {
        IWICStream* stream = nullptr;
        IWICBitmapEncoder* enc = nullptr;
        IWICBitmapFrameEncode* frame = nullptr;
        if (SUCCEEDED(wic->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromFilename(outPng.c_str(), GENERIC_WRITE)) &&
            SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
            SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
            SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) &&
            SUCCEEDED(frame->Initialize(nullptr)) &&
            SUCCEEDED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height)))) {
            WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
            frame->SetPixelFormat(&fmt);
            frame->WritePixels(static_cast<UINT>(height), static_cast<UINT>(width * 4),
                               static_cast<UINT>(bgra.size()), bgra.data());
            frame->Commit();
            enc->Commit();
            saved = true;
        }
        if (frame) frame->Release();
        if (enc) enc->Release();
        if (stream) stream->Release();
        wic->Release();
    }

    if (saved) {
        RegSetStr(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"WallpaperStyle", L"10");
        RegSetStr(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"TileWallpaper", L"0");
        SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, const_cast<wchar_t*>(outPng.c_str()),
                              SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);

        // If elevated, also sync Windows Lock Screen policy path
        const wchar_t* kCsp = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\PersonalizationCSP";
        HKEY hk = nullptr;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kCsp, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hk, nullptr) == ERROR_SUCCESS) {
            DWORD status = 1;
            RegSetValueExW(hk, L"LockScreenImageStatus", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&status), sizeof(status));
            RegSetValueExW(hk, L"LockScreenImagePath", 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(outPng.c_str()),
                           static_cast<DWORD>((outPng.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(hk);
        }
    }

    if (didInit) CoUninitialize();
    return saved;
}

} // namespace lequ
