#pragma once
#include "Types.hpp"
#include <string>

namespace lequ {

struct HardwareInfo {
    std::wstring gpuName;
    unsigned int vendorId = 0;
    uint64_t dedicatedVramMB = 0;
    uint64_t sharedVramMB = 0;
    uint64_t totalRamMB = 0;
    unsigned int cpuCores = 2;
    bool isIntegratedGpu = false;
    bool onBattery = false;
    bool isRemoteSession = false;
    unsigned long windowsBuild = 19045;
    bool isWindows11 = false;
    bool isWin11_24H2OrNewer = false;
    RenderTier recommendedTier = RenderTier::Balanced;
};

HardwareInfo ProbeHardware();
RenderTier EffectiveTier(const AppConfig& cfg, const HardwareInfo& hw);
float TierResolutionScale(RenderTier tier);
int TierTargetFps(RenderTier tier);
int TierIdleFps(RenderTier tier);
int TierKawasePasses(RenderTier tier);
const wchar_t* TierDisplayName(RenderTier tier);
RenderTier RecommendTierFromFrameTimeMs(double avgFrameMs, const HardwareInfo& hw);

} // namespace lequ
