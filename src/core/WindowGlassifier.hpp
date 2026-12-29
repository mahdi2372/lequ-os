#pragma once
#include "Types.hpp"
#include "HardwareProfiler.hpp"
#include <windows.h>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace lequ {

class WindowGlassifier {
public:
    void Start(const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw);
    void StopAndRestore();
    void UpdateSettings(const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw);

    // Lightweight periodic sweep for newly created windows
    void Tick();

    static std::wstring GetWindowProcessName(HWND hwnd);

private:
    void StyleWindowIfEligible(HWND hwnd);
    GlassRuleMode ResolveRuleForProcess(const std::wstring& procLower) const;

    static void CALLBACK WinEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                      LONG idObject, LONG idChild, DWORD dwEventThread, DWORD dwmsEventTime);

    AppConfig cfg_{};
    ThemePreset theme_{};
    HardwareInfo hw_{};
    bool active_ = false;
    HWINEVENTHOOK hookCreate_ = nullptr;
    HWINEVENTHOOK hookForeground_ = nullptr;
    std::unordered_map<HWND, uint64_t> styledStamp_;
    std::unordered_set<HWND> addedLayeredHwnds_;
    uint64_t styleEpoch_ = 1;
    static WindowGlassifier* s_instance_;
};

} // namespace lequ
