#include "WindowGlassifier.hpp"
#include <dwmapi.h>
#include <algorithm>
#include <cwctype>

namespace lequ {

WindowGlassifier* WindowGlassifier::s_instance_ = nullptr;

namespace {
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWA_TEXT_COLOR
#define DWMWA_TEXT_COLOR 36
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

struct ACCENT_POLICY_WG {
    int AccentState;
    int AccentFlags;
    DWORD GradientColor;
    int AnimationId;
};
struct WCA_DATA_WG {
    int Attrib;
    PVOID pvData;
    SIZE_T cbData;
};
using SetWcaWgFn = BOOL(WINAPI*)(HWND, WCA_DATA_WG*);

void ApplyWcaGlass(HWND hwnd, DWORD abgrTint, int state) {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (!u32) return;
    auto fn = reinterpret_cast<SetWcaWgFn>(GetProcAddress(u32, "SetWindowCompositionAttribute"));
    if (!fn) return;
    ACCENT_POLICY_WG pol{ state, 2, abgrTint, 0 };
    WCA_DATA_WG data{ 19, &pol, sizeof(pol) };
    fn(hwnd, &data);
}

constexpr DWORD kDWMWCP_DEFAULT = 0;
constexpr DWORD kDWMWCP_ROUND = 2;
constexpr DWORD kDWMSBT_AUTO = 0;
constexpr DWORD kDWMSBT_TRANSIENTWINDOW = 3; // Acrylic
constexpr DWORD kDWMSBT_TABBEDWINDOW = 4;    // Mica Alt
constexpr DWORD kDWMWA_COLOR_DEFAULT = 0xFFFFFFFFu;

bool IsOwnProcessWindow(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid == GetCurrentProcessId();
}

bool IsSystemShellClass(HWND hwnd) {
    wchar_t cls[128]{};
    if (GetClassNameW(hwnd, cls, 128) == 0) return true;
    return wcscmp(cls, L"Progman") == 0 ||
           wcscmp(cls, L"WorkerW") == 0 ||
           wcscmp(cls, L"Shell_TrayWnd") == 0 ||
           wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
           wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0 ||
           wcscmp(cls, L"IME") == 0 ||
           wcscmp(cls, L"MSCTFIME UI") == 0;
}

bool IsFullscreenOnMonitor(HWND hwnd) {
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return false;
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;
    return rc.left <= mi.rcMonitor.left && rc.top <= mi.rcMonitor.top &&
           rc.right >= mi.rcMonitor.right && rc.bottom >= mi.rcMonitor.bottom;
}
} // namespace

std::wstring WindowGlassifier::GetWindowProcessName(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid) return {};
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return {};
    wchar_t path[MAX_PATH]{};
    DWORD len = MAX_PATH;
    std::wstring name;
    if (QueryFullProcessImageNameW(hProc, 0, path, &len)) {
        std::wstring full(path, len);
        size_t slash = full.find_last_of(L"\\/");
        name = (slash != std::wstring::npos) ? full.substr(slash + 1) : full;
        for (wchar_t& ch : name) ch = static_cast<wchar_t>(std::towlower(ch));
    }
    CloseHandle(hProc);
    return name;
}

GlassRuleMode WindowGlassifier::ResolveRuleForProcess(const std::wstring& procLower) const {
    for (const auto& r : cfg_.appRules) {
        std::wstring pat = r.processName;
        for (wchar_t& ch : pat) ch = static_cast<wchar_t>(std::towlower(ch));
        if (pat == procLower) return r.mode;
    }
    RenderTier tier = EffectiveTier(cfg_, hw_);
    if (tier == RenderTier::UltraEco || tier == RenderTier::Lite) {
        return GlassRuleMode::FastRoundedBorder;
    }
    return GlassRuleMode::FullLiquidGlass;
}

void CALLBACK WindowGlassifier::WinEventProc(HWINEVENTHOOK, DWORD, HWND hwnd,
                                             LONG idObject, LONG idChild, DWORD, DWORD) {
    if (!s_instance_ || !s_instance_->active_) return;
    if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd) return;
    s_instance_->StyleWindowIfEligible(hwnd);
}

void WindowGlassifier::Start(const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw) {
    cfg_ = cfg;
    theme_ = theme;
    hw_ = hw;
    active_ = cfg.windowGlassifier && !cfg.gamingFocusMode;
    s_instance_ = this;
    ++styleEpoch_;

    if (!active_) return;

    if (!hookCreate_) {
        hookCreate_ = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr,
                                      WinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    if (!hookForeground_) {
        hookForeground_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                          WinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    Tick();
}

void WindowGlassifier::UpdateSettings(const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw) {
    cfg_ = cfg;
    theme_ = theme;
    hw_ = hw;
    const bool want = cfg.windowGlassifier && !cfg.gamingFocusMode;
    if (!want) {
        StopAndRestore();
        return;
    }
    active_ = true;
    ++styleEpoch_;
    if (!hookCreate_ || !hookForeground_) Start(cfg, theme, hw);
    else Tick();
}

void WindowGlassifier::StopAndRestore() {
    active_ = false;
    if (hookCreate_) { UnhookWinEvent(hookCreate_); hookCreate_ = nullptr; }
    if (hookForeground_) { UnhookWinEvent(hookForeground_); hookForeground_ = nullptr; }

    for (const auto& kv : styledStamp_) {
        HWND hwnd = kv.first;
        if (!IsWindow(hwnd)) continue;
        DWORD defCorner = kDWMWCP_DEFAULT;
        DWORD defColor = kDWMWA_COLOR_DEFAULT;
        DWORD defBack = kDWMSBT_AUTO;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &defCorner, sizeof(defCorner));
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &defColor, sizeof(defColor));
        DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &defColor, sizeof(defColor));
        DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &defBack, sizeof(defBack));
        ApplyWcaGlass(hwnd, 0, 0);
        if (addedLayeredHwnds_.count(hwnd)) {
            LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
            SetWindowLongW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
        }
    }
    addedLayeredHwnds_.clear();
    styledStamp_.clear();
}

void WindowGlassifier::Tick() {
    if (!active_) return;
    struct EnumCtx {
        WindowGlassifier* self;
    } ctx{ this };

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<EnumCtx*>(lp);
        c->self->StyleWindowIfEligible(hwnd);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    // Prune closed HWNDs from LRU map
    for (auto it = styledStamp_.begin(); it != styledStamp_.end();) {
        if (!IsWindow(it->first)) {
            addedLayeredHwnds_.erase(it->first);
            it = styledStamp_.erase(it);
        } else ++it;
    }
}

void WindowGlassifier::StyleWindowIfEligible(HWND hwnd) {
    if (!active_ || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) return;
    if (IsOwnProcessWindow(hwnd) || IsSystemShellClass(hwnd)) return;

    const LONG exStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
    const LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) || !(style & WS_CAPTION)) return;
    if (IsIconic(hwnd) || IsFullscreenOnMonitor(hwnd)) return;

    auto it = styledStamp_.find(hwnd);
    if (it != styledStamp_.end() && it->second == styleEpoch_) return;

    const std::wstring proc = GetWindowProcessName(hwnd);
    if (proc.empty()) return;

    const GlassRuleMode mode = ResolveRuleForProcess(proc);
    if (mode == GlassRuleMode::ExcludeNative) {
        styledStamp_[hwnd] = styleEpoch_;
        return;
    }

    const BOOL dark = theme_.darkMode ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    if (hw_.isWindows11) {
        DWORD round = kDWMWCP_ROUND;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof(round));

        COLORREF borderCol = RGB(
            static_cast<int>(std::clamp(theme_.accentGlow.r * 255.0f, 0.0f, 255.0f)),
            static_cast<int>(std::clamp(theme_.accentGlow.g * 255.0f, 0.0f, 255.0f)),
            static_cast<int>(std::clamp(theme_.accentGlow.b * 255.0f, 0.0f, 255.0f))
        );
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &borderCol, sizeof(borderCol));

        COLORREF captionCol = theme_.darkMode ? RGB(20, 26, 40) : RGB(236, 244, 255);
        DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &captionCol, sizeof(captionCol));

        if (mode == GlassRuleMode::FullLiquidGlass) {
            DWORD backdrop = kDWMSBT_TRANSIENTWINDOW;
            DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
        }
    }

    if (mode == GlassRuleMode::FullLiquidGlass) {
        wchar_t cls[128]{};
        GetClassNameW(hwnd, cls, 128);
        const bool isExplorer = (proc == L"explorer.exe" || wcscmp(cls, L"CabinetWClass") == 0);
        const bool isConsole = (proc == L"cmd.exe" || proc == L"powershell.exe" || proc == L"pwsh.exe" || wcscmp(cls, L"ConsoleWindowClass") == 0);
        const bool isTerminal = (proc == L"windowsterminal.exe" || wcscmp(cls, L"CASCADIA_HOSTING_WINDOW_CLASS") == 0);
        const bool isNotepad = (proc == L"notepad.exe");

        DWORD wcaTint = theme_.darkMode ? 0x66121828u : 0x44EAF4FFu;
        ApplyWcaGlass(hwnd, wcaTint, 4);

        // Force subtle translucent glass through opaque WinUI Explorer / Console / Notepad client areas
        if ((isExplorer || isConsole || isNotepad) && !(exStyle & WS_EX_LAYERED)) {
            SetWindowLongW(hwnd, GWL_EXSTYLE, exStyle | WS_EX_LAYERED);
            BYTE alpha = isConsole ? 228 : 238;
            SetLayeredWindowAttributes(hwnd, 0, alpha, LWA_ALPHA);
            addedLayeredHwnds_.insert(hwnd);
        }
        (void)isTerminal;
    }

    styledStamp_[hwnd] = styleEpoch_;
}

} // namespace lequ
