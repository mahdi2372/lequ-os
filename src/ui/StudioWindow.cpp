#include "StudioWindow.hpp"
#include <algorithm>
#include <cstdio>

namespace lequ {

StudioWindow* StudioWindow::s_inst_ = nullptr;

namespace {
const wchar_t* HotCornerName(HotCornerAction a) {
    switch (a) {
        case HotCornerAction::None: return L"None";
        case HotCornerAction::Launchpad: return L"Launchpad";
        case HotCornerAction::ControlCenter: return L"Control Center";
        case HotCornerAction::PeekDesktop: return L"Peek Desktop";
        case HotCornerAction::ZenLock: return L"Zen Lock";
        case HotCornerAction::Spotlight: return L"Spotlight";
        default: return L"None";
    }
}

HotCornerAction NextCornerAction(HotCornerAction a) {
    return static_cast<HotCornerAction>((static_cast<int>(a) + 1) % 6);
}

const wchar_t* RuleName(GlassRuleMode m) {
    switch (m) {
        case GlassRuleMode::FullLiquidGlass: return L"Full Liquid Glass";
        case GlassRuleMode::FastRoundedBorder: return L"Fast Rounded Border";
        case GlassRuleMode::ExcludeNative: return L"Native (Excluded)";
        default: return L"Full Liquid Glass";
    }
}
} // namespace

LRESULT CALLBACK StudioWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_CLOSE:
            self->Close();
            return 0;
        case WM_LBUTTONDOWN: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dipX = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);

            if (dipY < 46 && dipX < 685) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            if (self->boundCfg_) {
                SetCapture(hwnd);
                self->HandleSliderDrag(dipX, dipY, *self->boundCfg_);
                self->HandleClick(dipX, dipY, *self->boundCfg_);
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (self->draggingSlider_ >= 0 && self->boundCfg_) {
                float scale = D3DContext::GetDpiScaleForWindow(hwnd);
                int dipX = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
                int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
                self->HandleSliderDrag(dipX, dipY, *self->boundCfg_);
            }
            return 0;
        case WM_LBUTTONUP:
            if (self->draggingSlider_ >= 0) {
                self->draggingSlider_ = -1;
                ReleaseCapture();
                if (self->cb_.onConfigChanged) self->cb_.onConfigChanged();
            }
            ReleaseCapture();
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool StudioWindow::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, const HardwareInfo& hw, StudioCallbacks cb) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    hw_ = hw;
    cb_ = std::move(cb);
    s_inst_ = this;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = WndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LequStudioClass";
    RegisterClassExW(&wc);

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    float dpi = D3DContext::GetPrimaryMonitorDpiScale();

    winW_ = static_cast<int>(740 * dpi);
    winH_ = static_cast<int>(520 * dpi);
    int x = mi.rcMonitor.left + ((mi.rcMonitor.right - mi.rcMonitor.left) - winW_) / 2;
    int y = mi.rcMonitor.top + ((mi.rcMonitor.bottom - mi.rcMonitor.top) - winH_) / 2;

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP,
        L"LequStudioClass", L"Lequ OS Studio", WS_POPUP,
        x, y, winW_, winH_, nullptr, nullptr, hInst_, nullptr);
    if (!hwnd_) return false;
    D3DContext::ApplyNativeGlassBackdrop(hwnd_, 12, false, true, hw.isWindows11);
    return ctx_->CreateCompSurface(hwnd_, winW_, winH_, surf_);
}

void StudioWindow::Shutdown() {
    if (ctx_) ctx_->DestroyCompSurface(surf_);
    if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    s_inst_ = nullptr;
}

void StudioWindow::Open() {
    open_ = true;
    needsRedraw_ = true;
    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void StudioWindow::Close() {
    open_ = false;
    draggingSlider_ = -1;
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

void StudioWindow::HandleSliderDrag(int dipX, int dipY, AppConfig& cfg) {
    if (activeTab_ != 0) return;
    auto checkSlider = [&](int idx, int rowY, float& target, float minV, float maxV) {
        if (draggingSlider_ == idx || (draggingSlider_ < 0 && dipX >= 410 && dipX <= 700 && dipY >= rowY && dipY <= rowY + 26)) {
            draggingSlider_ = idx;
            if (!cfg.useCustomTheme) {
                cfg.customTheme = ResolveActiveTheme(cfg);
                cfg.customTheme.id = L"custom";
                cfg.customTheme.name = L"Custom Liquid Glass";
                cfg.useCustomTheme = true;
            }
            float t = std::clamp(static_cast<float>(dipX - 414) / 280.0f, 0.0f, 1.0f);
            target = minV + (maxV - minV) * t;
            needsRedraw_ = true;
            if (cb_.onLiveThemePreview) cb_.onLiveThemePreview();
            return true;
        }
        return false;
    };

    if (checkSlider(0, 232, cfg.customTheme.waveSpeed, 0.1f, 1.6f)) return;
    if (checkSlider(1, 274, cfg.customTheme.refraction, 0.0f, 1.5f)) return;
    if (checkSlider(2, 316, cfg.customTheme.chromaticEdge, 0.0f, 1.5f)) return;
    if (checkSlider(3, 358, cfg.customTheme.blurStrength, 0.1f, 1.0f)) return;
}

void StudioWindow::HandleClick(int dipX, int dipY, AppConfig& cfg) {
    // Close button top-right
    if (dipY < 46 && dipX >= 690) {
        Close();
        return;
    }

    // Sidebar tabs (x = 16..182)
    if (dipX >= 16 && dipX <= 182 && dipY >= 72) {
        int tab = (dipY - 72) / 48;
        if (tab >= 0 && tab <= 4) {
            activeTab_ = tab;
            needsRedraw_ = true;
            return;
        }
    }

    if (dipX < 200) return;

    if (activeTab_ == 0) {
        // Preset pills (5 presets across 2 rows)
        auto presets = GetBuiltinPresets();
        for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
            int col = i % 2;
            int row = i / 2;
            int bx = 212 + col * 248;
            int by = 68 + row * 42;
            if (dipX >= bx && dipX <= bx + 238 && dipY >= by && dipY <= by + 34) {
                cfg.useCustomTheme = false;
                cfg.activeThemeId = presets[i].id;
                cfg.customTheme = presets[i];
                if (cb_.onConfigChanged) cb_.onConfigChanged();
                needsRedraw_ = true;
                return;
            }
        }
        // Auto Day/Night toggle button at i=5 slot (row 2 col 1)
        if (dipX >= 460 && dipX <= 698 && dipY >= 152 && dipY <= 186) {
            cfg.autoDayNight = !cfg.autoDayNight;
            if (cb_.onConfigChanged) cb_.onConfigChanged();
            needsRedraw_ = true;
            return;
        }
        // Bottom action buttons (y = 422..460)
        if (dipY >= 422 && dipY <= 460) {
            if (dipX >= 212 && dipX <= 448 && cb_.onSyncWallpaper) cb_.onSyncWallpaper();
            else if (dipX >= 460 && dipX <= 698 && cb_.onExportPreset) cb_.onExportPreset();
            return;
        }
    } else if (activeTab_ == 1) {
        // Performance tier row (y = 196..234)
        if (dipY >= 196 && dipY <= 234) {
            const RenderTier tiers[] = { RenderTier::Auto, RenderTier::UltraEco, RenderTier::Lite, RenderTier::Balanced, RenderTier::Ultra };
            for (int i = 0; i < 5; ++i) {
                int bx = 212 + i * 98;
                if (dipX >= bx && dipX <= bx + 90) {
                    cfg.preferredTier = tiers[i];
                    if (cb_.onConfigChanged) cb_.onConfigChanged();
                    needsRedraw_ = true;
                    return;
                }
            }
        }
        // Benchmark button (y = 250..290)
        if (dipY >= 250 && dipY <= 290 && dipX >= 212 && dipX <= 480) {
            if (cb_.onRunBenchmark) cb_.onRunBenchmark();
            needsRedraw_ = true;
            return;
        }
        // Toggles (y = 310..440)
        if (dipY >= 312 && dipY <= 348 && dipX >= 212 && dipX <= 448) { cfg.autoPauseFullscreen = !cfg.autoPauseFullscreen; }
        else if (dipY >= 312 && dipY <= 348 && dipX >= 460 && dipX <= 698) { cfg.musicReactive = !cfg.musicReactive; }
        else if (dipY >= 358 && dipY <= 394 && dipX >= 212 && dipX <= 448) { cfg.liveWallpaper = !cfg.liveWallpaper; }
        else if (dipY >= 358 && dipY <= 394 && dipX >= 460 && dipX <= 698) { cfg.gamingFocusMode = !cfg.gamingFocusMode; }
        else return;
        if (cb_.onConfigChanged) cb_.onConfigChanged();
        needsRedraw_ = true;
    } else if (activeTab_ == 2) {
        if (dipY >= 72 && dipY <= 108) {
            if (dipX <= 448) cfg.dockAutoHide = !cfg.dockAutoHide;
            else cfg.glassCursors = !cfg.glassCursors;
        } else if (dipY >= 118 && dipY <= 154) {
            if (dipX <= 448) cfg.glassSounds = !cfg.glassSounds;
            else cfg.hideNativeTaskbar = !cfg.hideNativeTaskbar;
        } else if (dipY >= 164 && dipY <= 200) {
            if (dipX <= 448) cfg.hideDesktopIconsOnIdle = !cfg.hideDesktopIconsOnIdle;
            else cfg.focusDimming = !cfg.focusDimming;
        } else if (dipY >= 260 && dipY <= 296) {
            if (dipX <= 448) cfg.cornerTopLeft = NextCornerAction(cfg.cornerTopLeft);
            else cfg.cornerTopRight = NextCornerAction(cfg.cornerTopRight);
        } else if (dipY >= 306 && dipY <= 342) {
            if (dipX <= 448) cfg.cornerBottomLeft = NextCornerAction(cfg.cornerBottomLeft);
            else cfg.cornerBottomRight = NextCornerAction(cfg.cornerBottomRight);
        } else return;
        if (cb_.onConfigChanged) cb_.onConfigChanged();
        needsRedraw_ = true;
    } else if (activeTab_ == 3) {
        if (dipY >= 72 && dipY <= 110 && dipX >= 212 && dipX <= 460) {
            cfg.windowGlassifier = !cfg.windowGlassifier;
            if (cb_.onConfigChanged) cb_.onConfigChanged();
            needsRedraw_ = true;
            return;
        }
        if (dipY >= 72 && dipY <= 110 && dipX >= 472 && dipX <= 698 && !lastExternalProc_.empty()) {
            bool found = false;
            for (auto& r : cfg.appRules) {
                if (r.processName == lastExternalProc_) {
                    r.mode = GlassRuleMode::ExcludeNative;
                    found = true;
                    break;
                }
            }
            if (!found) {
                if (cfg.appRules.size() >= 8) cfg.appRules.pop_back();
                cfg.appRules.insert(cfg.appRules.begin(), { lastExternalProc_, GlassRuleMode::ExcludeNative });
            }
            if (cb_.onConfigChanged) cb_.onConfigChanged();
            needsRedraw_ = true;
            return;
        }
        // App rules rows starting at y = 148, 36px step
        for (size_t i = 0; i < std::min<size_t>(8, cfg.appRules.size()); ++i) {
            int ry = 148 + static_cast<int>(i) * 38;
            if (dipY >= ry && dipY <= ry + 32 && dipX >= 212 && dipX <= 698) {
                cfg.appRules[i].mode = static_cast<GlassRuleMode>((static_cast<int>(cfg.appRules[i].mode) + 1) % 3);
                if (cb_.onConfigChanged) cb_.onConfigChanged();
                needsRedraw_ = true;
                return;
            }
        }
    } else if (activeTab_ == 4) {
        if (dipY >= 76 && dipY <= 114 && dipX >= 212 && dipX <= 698) {
            cfg.autoStartTask = !cfg.autoStartTask;
            if (cb_.onConfigChanged) cb_.onConfigChanged();
            needsRedraw_ = true;
        } else if (dipY >= 126 && dipY <= 164 && dipX >= 212 && dipX <= 698) {
            if (cb_.onToggleZeroFlash) cb_.onToggleZeroFlash(!zeroFlashActive_);
            needsRedraw_ = true;
        } else if (dipY >= 176 && dipY <= 214 && dipX >= 212 && dipX <= 448) {
            cfg.syncNativeWallpaper = !cfg.syncNativeWallpaper;
            if (cb_.onConfigChanged) cb_.onConfigChanged();
            needsRedraw_ = true;
        } else if (dipY >= 176 && dipY <= 214 && dipX >= 460 && dipX <= 698) {
            cfg.restartBootSpeed = (cfg.restartBootSpeed == BootSpeed::InstantFade) ? BootSpeed::CinematicReveal : BootSpeed::InstantFade;
            if (cb_.onConfigChanged) cb_.onConfigChanged();
            needsRedraw_ = true;
        } else if (dipY >= 416 && dipY <= 462 && dipX >= 212 && dipX <= 698) {
            if (cb_.onRestoreAndExit) cb_.onRestoreAndExit();
        }
    }
}

void StudioWindow::UpdateAndRender(float totalTime, AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw,
                                   double avgGpuMs, float cpuPct, float ramPct, bool zeroFlashActive, bool occluded,
                                   const std::wstring& lastExternalProc, float selfCpuPct) {
    boundCfg_ = &cfg;
    zeroFlashActive_ = zeroFlashActive;
    lastGpuMs_ = avgGpuMs;
    lastCpu_ = cpuPct;
    lastRam_ = ramPct;
    lastSelfCpu_ = selfCpuPct;
    lastOccluded_ = occluded;
    if (!lastExternalProc.empty()) lastExternalProc_ = lastExternalProc;

    if (!open_ || !hwnd_ || !ctx_ || !glass_) return;

    if (activeTab_ == 1) {
        perfRedrawTimer_ += 0.016f;
        if (perfRedrawTimer_ >= 0.45f) {
            perfRedrawTimer_ = 0.0f;
            needsRedraw_ = true;
        }
    }

    if (!needsRedraw_) return;
    needsRedraw_ = false;

    D3DContext::ApplyNativeGlassBackdrop(hwnd_, 12, theme.darkMode, true, hw.isWindows11);
    if (!ctx_->BeginDraw(surf_)) return;

    auto* dc = ctx_->D2DContext();
    float w = static_cast<float>(surf_.width) / surf_.dpiScale;
    float h = static_cast<float>(surf_.height) / surf_.dpiScale;

    glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, 12.0f, theme, 0.25f);

    const ColorF textMain = theme.darkMode ? ColorF{ 0.97f, 0.99f, 1.0f, 0.96f } : ColorF{ 0.08f, 0.12f, 0.20f, 0.96f };
    const ColorF textSub = theme.darkMode ? ColorF{ 0.78f, 0.86f, 0.96f, 0.78f } : ColorF{ 0.22f, 0.30f, 0.42f, 0.80f };

    // Header & Close pill
    glass_->DrawLequEmblem(34.0f, 28.0f, 12.0f, theme, totalTime);
    glass_->DrawTextStr(L"Lequ OS Studio", { 56.0f, 10.0f, 400.0f, 44.0f }, 17.0f, DWRITE_FONT_WEIGHT_BOLD, textMain);
    glass_->DrawGlassButton({ 694.0f, 12.0f, 724.0f, 40.0f }, 14.0f, L"×", theme, false, false, 16.0f);

    // Sidebar
    ComPtr<ID2D1SolidColorBrush> divBr;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, theme.darkMode ? 0.14f : 0.34f), &divBr);
    if (divBr) dc->DrawLine({ 196.0f, 56.0f }, { 196.0f, h - 18.0f }, divBr.Get(), 1.0f);

    const wchar_t* tabs[] = {
        L"◈  Themes & Shader",
        L"⚡  Low-End & Perf",
        L"◫  Dock & Corners",
        L"❖  App Glass Rules",
        L"↺  Boot & Restore"
    };
    for (int i = 0; i < 5; ++i) {
        float ty = 72.0f + i * 48.0f;
        glass_->DrawGlassButton({ 16.0f, ty, 182.0f, ty + 38.0f }, 12.0f, tabs[i], theme, false, activeTab_ == i, 12.5f);
    }

    if (activeTab_ == 0) {
        auto presets = GetBuiltinPresets();
        for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
            float bx = 212.0f + (i % 2) * 248.0f;
            float by = 68.0f + (i / 2) * 42.0f;
            bool act = (!cfg.useCustomTheme && cfg.activeThemeId == presets[i].id);
            glass_->DrawGlassButton({ bx, by, bx + 238.0f, by + 34.0f }, 11.0f, presets[i].name, theme, false, act, 12.5f);
        }
        glass_->DrawGlassButton({ 460.0f, 152.0f, 698.0f, 186.0f }, 11.0f,
                                cfg.autoDayNight ? L"◐ Auto Day/Night: ON" : L"◐ Auto Day/Night: OFF",
                                theme, false, cfg.autoDayNight, 12.5f);

        glass_->DrawTextStr(L"Shader Lab (Drag Sliders)", { 212.0f, 200.0f, 680.0f, 224.0f }, 13.0f,
                            DWRITE_FONT_WEIGHT_SEMI_BOLD, textMain);

        const ThemePreset& activeT = cfg.useCustomTheme ? cfg.customTheme : theme;
        auto drawSlider = [&](int rowY, const wchar_t* label, float val, float minV, float maxV) {
            glass_->DrawTextStr(label, { 212.0f, static_cast<float>(rowY), 400.0f, static_cast<float>(rowY + 24) },
                                12.5f, DWRITE_FONT_WEIGHT_MEDIUM, textSub);
            D2D1_RECT_F tr = { 414.0f, static_cast<float>(rowY + 6), 694.0f, static_cast<float>(rowY + 18) };
            ComPtr<ID2D1SolidColorBrush> trBr, fgBr;
            dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.20f), &trBr);
            dc->CreateSolidColorBrush(GlassRenderer::ToD2D(theme.accentGlow, 0.94f), &fgBr);
            if (trBr) dc->FillRoundedRectangle(D2D1::RoundedRect(tr, 6.0f, 6.0f), trBr.Get());
            float norm = std::clamp((val - minV) / (maxV - minV), 0.0f, 1.0f);
            if (fgBr) {
                float fw = std::max(12.0f, (tr.right - tr.left) * norm);
                dc->FillRoundedRectangle(D2D1::RoundedRect({ tr.left, tr.top, tr.left + fw, tr.bottom }, 6.0f, 6.0f), fgBr.Get());
            }
        };
        drawSlider(232, L"Fluid Wave Speed", activeT.waveSpeed, 0.1f, 1.6f);
        drawSlider(274, L"Glass Refraction", activeT.refraction, 0.0f, 1.5f);
        drawSlider(316, L"Chromatic Dispersion", activeT.chromaticEdge, 0.0f, 1.5f);
        drawSlider(358, L"Frost Blur Softness", activeT.blurStrength, 0.1f, 1.0f);

        glass_->DrawGlassButton({ 212.0f, 422.0f, 448.0f, 460.0f }, 12.0f, L"Sync Wallpaper & Lockscreen", theme, false, false, 12.5f);
        glass_->DrawGlassButton({ 460.0f, 422.0f, 698.0f, 460.0f }, 12.0f, L"Export .lequ Theme", theme, false, false, 12.5f);
    } else if (activeTab_ == 1) {
        RenderTier eff = EffectiveTier(cfg, hw);
        wchar_t hwBuf[256];
        std::swprintf(hwBuf, 256, L"GPU: %s  (%llu MB VRAM)\nRAM: %llu MB  |  CPU Cores: %u  |  Active Tier: %s",
                      hw.gpuName.c_str(), hw.dedicatedVramMB, hw.totalRamMB, hw.cpuCores, TierDisplayName(eff));
        glass_->DrawLiquidGlassPanel({ 212.0f, 68.0f, 698.0f, 134.0f }, 16.0f, theme, 0.1f);
        glass_->DrawTextStr(hwBuf, { 226.0f, 76.0f, 684.0f, 126.0f }, 12.0f, DWRITE_FONT_WEIGHT_MEDIUM, textMain);

        wchar_t statBuf[128];
        std::swprintf(statBuf, 128, L"Lequ CPU: %.2f%% (<3%% Cap)  |  PC CPU: %.0f%%  |  RAM: %.0f%%  |  Shader: %s",
                      lastSelfCpu_, lastCpu_, lastRam_,
                      cfg.liveWallpaper ? (lastOccluded_ ? L"Paused" : L"Live") : L"Static (0% GPU)");
        glass_->DrawTextStr(statBuf, { 212.0f, 144.0f, 698.0f, 174.0f }, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme.accentGlow);

        const wchar_t* tierLabels[] = { L"Auto", L"Eco", L"Lite", L"Balanced", L"Ultra" };
        const RenderTier tiers[] = { RenderTier::Auto, RenderTier::UltraEco, RenderTier::Lite, RenderTier::Balanced, RenderTier::Ultra };
        for (int i = 0; i < 5; ++i) {
            float bx = 212.0f + i * 98.0f;
            glass_->DrawGlassButton({ bx, 196.0f, bx + 90.0f, 234.0f }, 11.0f, tierLabels[i], theme, false, cfg.preferredTier == tiers[i], 12.0f);
        }

        glass_->DrawGlassButton({ 212.0f, 250.0f, 480.0f, 290.0f }, 12.0f, L"⚡ Run 2s Optimize for My PC", theme, false, true, 12.5f);

        glass_->DrawGlassButton({ 212.0f, 312.0f, 448.0f, 348.0f }, 11.0f,
                                cfg.autoPauseFullscreen ? L"Fullscreen Pause: ON" : L"Fullscreen Pause: OFF", theme, false, cfg.autoPauseFullscreen, 12.0f);
        glass_->DrawGlassButton({ 460.0f, 312.0f, 698.0f, 348.0f }, 11.0f,
                                cfg.musicReactive ? L"WASAPI Audio Beat: ON" : L"WASAPI Audio Beat: OFF", theme, false, cfg.musicReactive, 12.0f);
        glass_->DrawGlassButton({ 212.0f, 358.0f, 448.0f, 394.0f }, 11.0f,
                                cfg.liveWallpaper ? L"Live Wallpaper: ON" : L"Live Wallpaper: OFF (Static)", theme, false, cfg.liveWallpaper, 12.0f);
        glass_->DrawGlassButton({ 460.0f, 358.0f, 698.0f, 394.0f }, 11.0f,
                                cfg.gamingFocusMode ? L"Gaming Focus Mode: ON" : L"Gaming Focus Mode: OFF", theme, false, cfg.gamingFocusMode, 12.0f);
    } else if (activeTab_ == 2) {
        glass_->DrawGlassButton({ 212, 72, 448, 108 }, 11.0f, cfg.dockAutoHide ? L"Dock Auto-Hide: ON" : L"Dock Auto-Hide: OFF", theme, false, cfg.dockAutoHide, 12.5f);
        glass_->DrawGlassButton({ 460, 72, 698, 108 }, 11.0f, cfg.glassCursors ? L"Glass Cursors: ON" : L"Glass Cursors: OFF", theme, false, cfg.glassCursors, 12.5f);
        glass_->DrawGlassButton({ 212, 118, 448, 154 }, 11.0f, cfg.glassSounds ? L"Glass Chime Sounds: ON" : L"Glass Chime Sounds: OFF", theme, false, cfg.glassSounds, 12.5f);
        glass_->DrawGlassButton({ 460, 118, 698, 154 }, 11.0f, cfg.hideNativeTaskbar ? L"Hide Stock Taskbar: ON" : L"Blur Stock Taskbar: ON", theme, false, cfg.hideNativeTaskbar, 12.5f);
        glass_->DrawGlassButton({ 212, 164, 448, 200 }, 11.0f, cfg.hideDesktopIconsOnIdle ? L"Hide Desktop Icons: ON" : L"Hide Desktop Icons: OFF", theme, false, cfg.hideDesktopIconsOnIdle, 12.5f);
        glass_->DrawGlassButton({ 460, 164, 698, 200 }, 11.0f, cfg.focusDimming ? L"Focus Dimming: ON" : L"Focus Dimming: OFF", theme, false, cfg.focusDimming, 12.5f);

        glass_->DrawTextStr(L"macOS Hot Corners (Click to Cycle)", { 212, 224, 680, 250 }, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, textMain);
        glass_->DrawGlassButton({ 212, 260, 448, 296 }, 11.0f, std::wstring(L"Top-Left: ") + HotCornerName(cfg.cornerTopLeft), theme, false, false, 12.0f);
        glass_->DrawGlassButton({ 460, 260, 698, 296 }, 11.0f, std::wstring(L"Top-Right: ") + HotCornerName(cfg.cornerTopRight), theme, false, false, 12.0f);
        glass_->DrawGlassButton({ 212, 306, 448, 342 }, 11.0f, std::wstring(L"Bottom-Left: ") + HotCornerName(cfg.cornerBottomLeft), theme, false, false, 12.0f);
        glass_->DrawGlassButton({ 460, 306, 698, 342 }, 11.0f, std::wstring(L"Bottom-Right: ") + HotCornerName(cfg.cornerBottomRight), theme, false, false, 12.0f);

        glass_->DrawTextStr(L"Shortcuts: Alt+Space Spotlight  •  Win+Alt+L Launchpad  •  Win+Alt+Z Zen  •  Win+Alt+V Clipboard  •  Win+Alt+Arrows Snap",
                            { 212, 376, 698, 434 }, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, textSub);
    } else if (activeTab_ == 3) {
        glass_->DrawGlassButton({ 212, 72, 460, 110 }, 11.0f,
                                cfg.windowGlassifier ? L"Global Window Glassifier: ON" : L"Global Window Glassifier: OFF",
                                theme, false, cfg.windowGlassifier, 12.5f);
        std::wstring addBtn = lastExternalProc_.empty() ? L"+ Add Last Active App" : (L"+ Exclude " + lastExternalProc_);
        glass_->DrawGlassButton({ 472, 72, 698, 110 }, 11.0f, addBtn, theme, false, false, 12.0f);
        glass_->DrawTextStr(L"Per-App Rules (Click a row to cycle Glass / Fast Border / Excluded):",
                            { 212, 120, 698, 142 }, 12.0f, DWRITE_FONT_WEIGHT_MEDIUM, textSub);

        for (size_t i = 0; i < std::min<size_t>(8, cfg.appRules.size()); ++i) {
            float ry = 148.0f + static_cast<float>(i) * 38.0f;
            std::wstring label = cfg.appRules[i].processName + L"   →   " + RuleName(cfg.appRules[i].mode);
            glass_->DrawGlassButton({ 212.0f, ry, 698.0f, ry + 32.0f }, 10.0f, label, theme, false,
                                    cfg.appRules[i].mode == GlassRuleMode::FullLiquidGlass, 12.0f);
        }
    } else if (activeTab_ == 4) {
        glass_->DrawGlassButton({ 212, 76, 698, 114 }, 12.0f,
                                cfg.autoStartTask ? L"Standard Logon Auto-Start Task (No Admin): ON" : L"Standard Logon Auto-Start Task: OFF",
                                theme, false, cfg.autoStartTask, 12.5f);
        glass_->DrawGlassButton({ 212, 126, 698, 164 }, 12.0f,
                                zeroFlashActive_ ? L"Zero-Flash Boot Shell (0.0s Old Windows Flash): ACTIVE" : L"Enable Zero-Flash Boot Shell (0.0s Flash, 1-Time UAC)",
                                theme, false, zeroFlashActive_, 12.5f);
        glass_->DrawGlassButton({ 212, 176, 448, 214 }, 12.0f,
                                cfg.syncNativeWallpaper ? L"Pre-Boot PNG Sync: ON" : L"Pre-Boot PNG Sync: OFF",
                                theme, false, cfg.syncNativeWallpaper, 12.0f);
        glass_->DrawGlassButton({ 460, 176, 698, 214 }, 12.0f,
                                cfg.restartBootSpeed == BootSpeed::InstantFade ? L"Boot Reveal: Instant (0.3s)" : L"Boot Reveal: Cinematic (0.8s)",
                                theme, false, true, 12.0f);

        glass_->DrawLiquidGlassPanel({ 212, 238, 698, 390 }, 16.0f, theme, 0.08f);
        glass_->DrawTextStr(
            L"Zero-Flash Safety Guarantee:\n"
            L"• Launches LequOS.exe BEFORE explorer.exe paints the old Windows desktop.\n"
            L"• Hold SHIFT during Windows sign-in anytime to boot straight into stock Explorer.\n"
            L"• Clicking 'Restore Original Windows' reverts Winlogon Shell, Registry, Cursors, Wallpaper & Taskbar cleanly.",
            { 226, 248, 684, 380 }, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, textMain);

        glass_->DrawGlassButton({ 212, 416, 698, 462 }, 14.0f, L"↺  Restore Original Windows & Exit Completely", theme, true, false, 13.5f);
    }

    ctx_->EndDraw(surf_);
}

} // namespace lequ
