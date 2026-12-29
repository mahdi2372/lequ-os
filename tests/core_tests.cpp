#include "../src/core/Types.hpp"
#include "../src/core/SpringPhysics.hpp"
#include "../src/core/HardwareProfiler.hpp"
#include "../src/core/ThemeBackup.hpp"
#include "../src/core/SpotlightIndex.hpp"
#include <cassert>
#include <cmath>
#include <iostream>

using namespace lequ;

int main() {
    // 1. Test SpringPhysics convergence
    SpringFloat sp;
    sp.Reset(0.0f);
    sp.target = 1.0f;
    for (int i = 0; i < 180; ++i) sp.Step(1.0f / 60.0f);
    assert(std::fabs(sp.value - 1.0f) < 0.01f);

    // 2. Test AppConfig JSON round-trip
    AppConfig cfg;
    PopulateDefaultConfig(cfg);
    cfg.activeThemeId = L"aurora_prism";
    cfg.preferredTier = RenderTier::Lite;
    cfg.zeroFlashShellBoot = true;
    cfg.widgets.stickyNoteText = L"Line1\nLine2 \"quoted\"";
    cfg.dockPins.push_back({ L"CustomApp", L"C:\\Tools\\app.exe", L"--fast", false });

    std::string json = SerializeConfigJson(cfg);
    AppConfig parsed;
    assert(DeserializeConfigJson(json, parsed));
    assert(parsed.activeThemeId == L"aurora_prism");
    assert(parsed.preferredTier == RenderTier::Lite);
    assert(parsed.zeroFlashShellBoot == true);
    assert(parsed.widgets.stickyNoteText == L"Line1\nLine2 \"quoted\"");
    assert(parsed.dockPins.size() == cfg.dockPins.size());

    // 3. Test WindowsBackupState JSON round-trip
    WindowsBackupState bak;
    bak.valid = true;
    bak.hadWallpaper = true;
    bak.wallpaper = L"C:\\Windows\\Web\\Wallpaper\\Windows\\img0.jpg";
    bak.appsUseLightTheme = 1;
    bak.taskbarStuckRects3 = { 0x30, 0x00, 0xAA, 0xFF };
    bak.winlogonUserinit = L"C:\\Windows\\system32\\userinit.exe,";
    bak.cursors.push_back({ L"Arrow", L"%SystemRoot%\\Cursors\\aero_arrow.cur", true });

    std::string bakJson = SerializeBackupJson(bak);
    WindowsBackupState bak2;
    assert(DeserializeBackupJson(bakJson, bak2));
    assert(bak2.valid == true);
    assert(bak2.wallpaper == bak.wallpaper);
    assert(bak2.taskbarStuckRects3 == bak.taskbarStuckRects3);
    assert(bak2.winlogonUserinit == bak.winlogonUserinit);
    assert(bak2.cursors.size() == 1 && bak2.cursors[0].valueName == L"Arrow");

    // 4. Test Spotlight Math & Unit Converter
    std::wstring ans, detail;
    assert(SpotlightIndex::TryEvaluateMathOrUnit(L"250 * 1.15", ans, detail));
    assert(ans == L"287.5");
    assert(SpotlightIndex::TryEvaluateMathOrUnit(L"50% of 1200", ans, detail));
    assert(ans == L"600");
    assert(SpotlightIndex::TryEvaluateMathOrUnit(L"100 c to f", ans, detail));
    assert(ans == L"212 f");
    assert(SpotlightIndex::TryEvaluateMathOrUnit(L"255 hex", ans, detail));
    assert(ans == L"0xFF");

    // 5. Test HardwareProfiler tier scaling
    HardwareInfo hw = ProbeHardware();
    assert(TierResolutionScale(RenderTier::UltraEco) < TierResolutionScale(RenderTier::Lite));
    assert(TierResolutionScale(RenderTier::Lite) < TierResolutionScale(RenderTier::Balanced));
    assert(TierResolutionScale(RenderTier::Balanced) < TierResolutionScale(RenderTier::Ultra));

    std::cout << "All Lequ OS core tests passed! Detected RAM: " << hw.totalRamMB << " MB\n";
    return 0;
}
