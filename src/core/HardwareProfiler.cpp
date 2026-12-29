#include "HardwareProfiler.hpp"
#include <windows.h>
#include <dxgi1_4.h>
#include <algorithm>

namespace lequ {

namespace {
unsigned long QueryRealWindowsBuild() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return 19045;
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
    if (!fn) return 19045;
    OSVERSIONINFOW osv{};
    osv.dwOSVersionInfoSize = sizeof(osv);
    if (fn(&osv) == 0) return osv.dwBuildNumber;
    return 19045;
}
} // namespace

HardwareInfo ProbeHardware() {
    HardwareInfo info{};

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        info.totalRamMB = mem.ullTotalPhys / (1024ULL * 1024ULL);
    }

    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    info.cpuCores = std::max(1u, static_cast<unsigned int>(si.dwNumberOfProcessors));

    SYSTEM_POWER_STATUS pwr{};
    if (GetSystemPowerStatus(&pwr)) {
        info.onBattery = (pwr.ACLineStatus == 0);
    }

    info.isRemoteSession = (GetSystemMetrics(SM_REMOTESESSION) != 0);
    info.windowsBuild = QueryRealWindowsBuild();
    info.isWindows11 = (info.windowsBuild >= 22000);
    info.isWin11_24H2OrNewer = (info.windowsBuild >= 26100);

    IDXGIFactory1* factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) && factory) {
        IDXGIAdapter1* adapter = nullptr;
        uint64_t bestScore = 0;
        for (UINT idx = 0; factory->EnumAdapters1(idx, &adapter) != DXGI_ERROR_NOT_FOUND; ++idx) {
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc))) {
                if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                    uint64_t vramMB = desc.DedicatedVideoMemory / (1024ULL * 1024ULL);
                    uint64_t sharedMB = desc.SharedSystemMemory / (1024ULL * 1024ULL);
                    uint64_t score = vramMB * 4 + sharedMB + 1;
                    if (score > bestScore) {
                        bestScore = score;
                        info.gpuName = desc.Description;
                        info.vendorId = desc.VendorId;
                        info.dedicatedVramMB = vramMB;
                        info.sharedVramMB = sharedMB;
                        // Intel integrated (0x8086) or low dedicated VRAM (< 512MB)
                        info.isIntegratedGpu = (desc.VendorId == 0x8086 && vramMB < 1024) || (vramMB < 512);
                    }
                }
            }
            adapter->Release();
        }
        factory->Release();
    }

    if (info.gpuName.empty()) {
        info.gpuName = L"Basic Display / Software";
        info.isIntegratedGpu = true;
    }

    // Smart low-end tier selection
    if (info.isRemoteSession || info.totalRamMB <= 4300 || (info.dedicatedVramMB < 256 && info.cpuCores <= 2)) {
        info.recommendedTier = RenderTier::UltraEco;
    } else if (info.isIntegratedGpu || info.totalRamMB <= 8500 || info.onBattery) {
        info.recommendedTier = RenderTier::Lite;
    } else if (info.dedicatedVramMB >= 3500 && info.totalRamMB >= 15000 && !info.onBattery) {
        info.recommendedTier = RenderTier::Ultra;
    } else {
        info.recommendedTier = RenderTier::Balanced;
    }

    return info;
}

RenderTier EffectiveTier(const AppConfig& cfg, const HardwareInfo& hw) {
    if (cfg.gamingFocusMode) return RenderTier::UltraEco;
    if (cfg.preferredTier == RenderTier::Auto) return hw.recommendedTier;
    return cfg.preferredTier;
}

float TierResolutionScale(RenderTier tier) {
    switch (tier) {
        case RenderTier::UltraEco: return 0.35f;
        case RenderTier::Lite:     return 0.50f;
        case RenderTier::Balanced: return 0.75f;
        case RenderTier::Ultra:    return 1.00f;
        default:                   return 0.75f;
    }
}

int TierTargetFps(RenderTier tier) {
    switch (tier) {
        case RenderTier::UltraEco: return 30;
        case RenderTier::Lite:     return 45;
        case RenderTier::Balanced: return 60;
        case RenderTier::Ultra:    return 60;
        default:                   return 60;
    }
}

int TierIdleFps(RenderTier tier) {
    switch (tier) {
        case RenderTier::UltraEco: return 10;
        case RenderTier::Lite:     return 15;
        case RenderTier::Balanced: return 24;
        case RenderTier::Ultra:    return 30;
        default:                   return 20;
    }
}

int TierKawasePasses(RenderTier tier) {
    switch (tier) {
        case RenderTier::UltraEco: return 1;
        case RenderTier::Lite:     return 2;
        case RenderTier::Balanced: return 3;
        case RenderTier::Ultra:    return 4;
        default:                   return 2;
    }
}

const wchar_t* TierDisplayName(RenderTier tier) {
    switch (tier) {
        case RenderTier::Auto:     return L"Auto (Hardware Detected)";
        case RenderTier::UltraEco: return L"Ultra-Eco (0.35x Low-End Safe)";
        case RenderTier::Lite:     return L"Lite (0.5x Smooth Integrated GPU)";
        case RenderTier::Balanced: return L"Balanced (0.75x 60 FPS)";
        case RenderTier::Ultra:    return L"Ultra (1.0x Full Native Glass)";
        default:                   return L"Balanced";
    }
}

RenderTier RecommendTierFromFrameTimeMs(double avgFrameMs, const HardwareInfo& hw) {
    if (avgFrameMs <= 4.5 && !hw.isIntegratedGpu && hw.dedicatedVramMB >= 2048) {
        return RenderTier::Ultra;
    }
    if (avgFrameMs <= 10.5) {
        return RenderTier::Balanced;
    }
    if (avgFrameMs <= 18.0) {
        return RenderTier::Lite;
    }
    return RenderTier::UltraEco;
}

} // namespace lequ
