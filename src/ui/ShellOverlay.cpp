#include "ShellOverlay.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lequ {

ShellOverlay* ShellOverlay::s_inst_ = nullptr;

LRESULT CALLBACK ShellOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_KEYDOWN:
            if (self->mode_ == ShellMode::ZenLock || wp == VK_ESCAPE) {
                self->Close();
                return 0;
            }
            if (self->mode_ == ShellMode::AltTabSwitcher) {
                if (wp == VK_TAB || wp == VK_RIGHT) {
                    if (!self->switcherWins_.empty()) {
                        self->switchSel_ = (self->switchSel_ + 1) % static_cast<int>(self->switcherWins_.size());
                        self->needsRedraw_ = true;
                    }
                    return 0;
                }
                if (wp == VK_LEFT) {
                    if (!self->switcherWins_.empty()) {
                        self->switchSel_ = (self->switchSel_ - 1 + static_cast<int>(self->switcherWins_.size())) %
                                           static_cast<int>(self->switcherWins_.size());
                        self->needsRedraw_ = true;
                    }
                    return 0;
                }
                if (wp == VK_RETURN) {
                    if (self->switchSel_ >= 0 && self->switchSel_ < static_cast<int>(self->switcherWins_.size())) {
                        HWND tgt = self->switcherWins_[self->switchSel_].target;
                        self->Close();
                        if (IsIconic(tgt)) ShowWindow(tgt, SW_RESTORE);
                        SetForegroundWindow(tgt);
                    } else {
                        self->Close();
                    }
                    return 0;
                }
            }
            break;
        case WM_MOUSEMOVE: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dipX = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
            if (self->mode_ == ShellMode::Launchpad) {
                float w = static_cast<float>(self->winW_) / scale;
                const int cols = 5;
                float gridW = 780.0f;
                float startX = (w - gridW) * 0.5f;
                float startY = 175.0f;
                int found = -1;
                for (size_t i = 0; i < std::min<size_t>(20, self->gridApps_.size()); ++i) {
                    int r = static_cast<int>(i) / cols;
                    int c = static_cast<int>(i) % cols;
                    float cx = startX + c * 156.0f + 78.0f;
                    float cy = startY + r * 140.0f + 60.0f;
                    if (std::fabs(dipX - cx) < 58.0f && std::fabs(dipY - cy) < 58.0f) {
                        found = static_cast<int>(i);
                        break;
                    }
                }
                if (found != self->hoverGridIdx_) {
                    self->hoverGridIdx_ = found;
                    self->needsRedraw_ = true;
                }
            }
            break;
        }
        case WM_LBUTTONUP: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dipX = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
            self->HandleClick(dipX, dipY);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool ShellOverlay::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, SpotlightIndex* index,
                          const HardwareInfo& hw, std::function<void(const std::wstring&)> onLaunchApp) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    index_ = index;
    hw_ = hw;
    onLaunchApp_ = std::move(onLaunchApp);
    s_inst_ = this;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = WndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LequShellOverlayClass";
    RegisterClassExW(&wc);

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    winW_ = mi.rcMonitor.right - mi.rcMonitor.left;
    winH_ = mi.rcMonitor.bottom - mi.rcMonitor.top;

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP,
        L"LequShellOverlayClass", L"Lequ OS Shell", WS_POPUP,
        mi.rcMonitor.left, mi.rcMonitor.top, winW_, winH_, nullptr, nullptr, hInst_, nullptr);
    if (!hwnd_) return false;
    D3DContext::ApplyNativeGlassBackdrop(hwnd_, 0, false, true, hw.isWindows11);
    return ctx_->CreateCompSurface(hwnd_, winW_, winH_, surf_);
}

void ShellOverlay::Shutdown() {
    ClearThumbnails();
    if (ctx_) ctx_->DestroyCompSurface(surf_);
    if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    s_inst_ = nullptr;
}

void ShellOverlay::ClearThumbnails() {
    for (auto& sw : switcherWins_) {
        if (sw.thumb) DwmUnregisterThumbnail(sw.thumb);
    }
    switcherWins_.clear();
}

void ShellOverlay::PopulateAltTabWindows() {
    ClearThumbnails();
    struct Ctx { std::vector<SwitcherWin>* out; } ctx{ &switcherWins_ };
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(h)) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId()) return TRUE;
        LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
        LONG st = GetWindowLongW(h, GWL_STYLE);
        if ((ex & WS_EX_TOOLWINDOW) || !(st & WS_CAPTION)) return TRUE;
        wchar_t title[96]{};
        if (GetWindowTextW(h, title, 96) <= 0) return TRUE;
        auto* c = reinterpret_cast<Ctx*>(lp);
        if (c->out->size() < 6) {
            SwitcherWin sw{};
            sw.target = h;
            sw.title = title;
            c->out->push_back(std::move(sw));
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    float dpi = D3DContext::GetDpiScaleForWindow(hwnd_);
    float wDip = static_cast<float>(winW_) / dpi;
    float hDip = static_cast<float>(winH_) / dpi;
    int n = static_cast<int>(switcherWins_.size());
    if (n == 0) return;

    float cardW = 220.0f, cardH = 152.0f, gap = 16.0f;
    float totalW = n * cardW + (n - 1) * gap;
    float startX = (wDip - totalW) * 0.5f;
    float cardY = (hDip - cardH) * 0.5f;

    for (int i = 0; i < n; ++i) {
        float x = startX + i * (cardW + gap);
        RECT dst{
            static_cast<LONG>((x + 12.0f) * dpi),
            static_cast<LONG>((cardY + 12.0f) * dpi),
            static_cast<LONG>((x + cardW - 12.0f) * dpi),
            static_cast<LONG>((cardY + cardH - 36.0f) * dpi)
        };
        switcherWins_[i].thumbDst = dst;
        if (SUCCEEDED(DwmRegisterThumbnail(hwnd_, switcherWins_[i].target, &switcherWins_[i].thumb)) && switcherWins_[i].thumb) {
            DWM_THUMBNAIL_PROPERTIES props{};
            props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
            props.fVisible = TRUE;
            props.opacity = 240;
            props.rcDestination = dst;
            DwmUpdateThumbnailProperties(switcherWins_[i].thumb, &props);
        }
    }
    switchSel_ = (n > 1) ? 1 : 0;
}

void ShellOverlay::OpenLaunchpad() {
    if (mode_ == ShellMode::Launchpad) {
        Close();
        return;
    }
    ClearThumbnails();
    mode_ = ShellMode::Launchpad;
    if (index_) {
        auto all = index_->Query(L"", 30);
        gridApps_.clear();
        for (const auto& e : all) {
            if (e.kind == SpotlightEntry::Kind::App) gridApps_.push_back(e);
        }
        // If empty query returned commands, fallback to querying space/common letters or populate from index
        if (gridApps_.empty()) {
            const wchar_t* seeds[] = { L"e", L"a", L"s", L"c", L"t", L"w", L"m" };
            for (const wchar_t* sd : seeds) {
                for (auto& e : index_->Query(sd, 10)) {
                    if (e.kind == SpotlightEntry::Kind::App) {
                        bool dup = false;
                        for (const auto& ex : gridApps_) if (ex.title == e.title) { dup = true; break; }
                        if (!dup) gridApps_.push_back(e);
                    }
                }
            }
        }
    }
    alphaSpring_.target = 1.0f;
    needsRedraw_ = true;
    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void ShellOverlay::OpenZenLock() {
    ClearThumbnails();
    mode_ = ShellMode::ZenLock;
    alphaSpring_.target = 1.0f;
    needsRedraw_ = true;
    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void ShellOverlay::OpenOrCycleAltTab() {
    if (mode_ == ShellMode::AltTabSwitcher) {
        if (!switcherWins_.empty()) {
            switchSel_ = (switchSel_ + 1) % static_cast<int>(switcherWins_.size());
            needsRedraw_ = true;
        }
        return;
    }
    mode_ = ShellMode::AltTabSwitcher;
    PopulateAltTabWindows();
    if (switcherWins_.empty()) {
        mode_ = ShellMode::Closed;
        return;
    }
    alphaSpring_.target = 1.0f;
    needsRedraw_ = true;
    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void ShellOverlay::Close() {
    ClearThumbnails();
    mode_ = ShellMode::Closed;
    alphaSpring_.target = 0.0f;
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

void ShellOverlay::HandleClick(int dipX, int dipY) {
    if (mode_ == ShellMode::ZenLock) {
        Close();
        return;
    }
    if (mode_ == ShellMode::AltTabSwitcher) {
        float dpi = D3DContext::GetDpiScaleForWindow(hwnd_);
        for (size_t i = 0; i < switcherWins_.size(); ++i) {
            RECT r = switcherWins_[i].thumbDst;
            if (dipX >= r.left / dpi - 12 && dipX <= r.right / dpi + 12 &&
                dipY >= r.top / dpi - 12 && dipY <= r.bottom / dpi + 36) {
                HWND tgt = switcherWins_[i].target;
                Close();
                if (IsIconic(tgt)) ShowWindow(tgt, SW_RESTORE);
                SetForegroundWindow(tgt);
                return;
            }
        }
        Close();
        return;
    }
    if (mode_ == ShellMode::Launchpad) {
        if (hoverGridIdx_ >= 0 && hoverGridIdx_ < static_cast<int>(gridApps_.size())) {
            std::wstring path = gridApps_[hoverGridIdx_].actionId;
            Close();
            if (onLaunchApp_) onLaunchApp_(path);
        } else {
            Close();
        }
    }
}

void ShellOverlay::UpdateAndRender(float dt, float totalTime, const AppConfig& /*cfg*/, const ThemePreset& theme,
                                   const HardwareInfo& hw, const NowPlayingInfo& media) {
    if (mode_ == ShellMode::Closed || !hwnd_ || !ctx_ || !glass_) return;
    if (alphaSpring_.Step(dt)) needsRedraw_ = true;
    if (mode_ == ShellMode::ZenLock) needsRedraw_ = true;

    if (!needsRedraw_) return;
    needsRedraw_ = false;

    D3DContext::ApplyNativeGlassBackdrop(hwnd_, 0, theme.darkMode, true, hw.isWindows11);
    if (!ctx_->BeginDraw(surf_)) return;

    auto* dc = ctx_->D2DContext();
    float w = static_cast<float>(surf_.width) / surf_.dpiScale;
    float h = static_cast<float>(surf_.height) / surf_.dpiScale;
    float a = alphaSpring_.value;

    // Frosted fullscreen wash
    ColorF wash = theme.darkMode ? ColorF{ 0.04f, 0.06f, 0.12f, 0.72f * a } : ColorF{ 0.12f, 0.20f, 0.34f, 0.52f * a };
    ComPtr<ID2D1SolidColorBrush> bgBr;
    dc->CreateSolidColorBrush(GlassRenderer::ToD2D(wash), &bgBr);
    if (bgBr) dc->FillRectangle({ 0, 0, w, h }, bgBr.Get());

    if (mode_ == ShellMode::ZenLock) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        int h12 = st.wHour % 12;
        if (h12 == 0) h12 = 12;
        wchar_t tBuf[32];
        std::swprintf(tBuf, 32, L"%02d:%02d:%02d", h12, st.wMinute, st.wSecond);

        float cx = w * 0.5f, cy = h * 0.46f;
        glass_->DrawLiquidGlassPanel({ cx - 260, cy - 120, cx + 260, cy + 125 }, 36.0f, theme, 0.3f, a);
        glass_->DrawLequEmblem(cx, cy - 78.0f, 20.0f, theme, totalTime);
        glass_->DrawTextStr(tBuf, { cx - 240, cy - 52, cx + 240, cy + 56 }, 78.0f,
                            DWRITE_FONT_WEIGHT_BOLD, { 1, 1, 1, 0.96f * a }, DWRITE_TEXT_ALIGNMENT_CENTER);
        std::wstring sub = media.valid ? (L"♫ " + media.title) : L"Lequ OS Zen StandBy  •  Click or press any key to return";
        glass_->DrawTextStr(sub, { cx - 240, cy + 68, cx + 240, cy + 104 }, 14.0f,
                            DWRITE_FONT_WEIGHT_MEDIUM, { 0.88f, 0.94f, 1.0f, 0.82f * a }, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else if (mode_ == ShellMode::Launchpad) {
        glass_->DrawLequEmblem(w * 0.5f - 95.0f, 96.0f, 18.0f, theme, totalTime);
        glass_->DrawTextStr(L"Lequ OS Launchpad", { w * 0.5f - 68.0f, 70.0f, w * 0.5f + 160.0f, 122.0f },
                            24.0f, DWRITE_FONT_WEIGHT_BOLD, { 1, 1, 1, 0.96f * a });

        const int cols = 5;
        float gridW = 780.0f;
        float startX = (w - gridW) * 0.5f;
        float startY = 175.0f;
        for (size_t i = 0; i < std::min<size_t>(20, gridApps_.size()); ++i) {
            int r = static_cast<int>(i) / cols;
            int c = static_cast<int>(i) % cols;
            float x = startX + c * 156.0f + 22.0f;
            float y = startY + r * 140.0f + 8.0f;
            bool hov = (static_cast<int>(i) == hoverGridIdx_);
            D2D1_RECT_F cardRc = { x, y, x + 112.0f, y + 114.0f };
            glass_->DrawLiquidGlassPanel(cardRc, 22.0f, theme, hov ? 0.85f : 0.12f, a);
            if (ID2D1Bitmap1* bmp = glass_->GetOrLoadAppIcon(gridApps_[i].actionId)) {
                dc->DrawBitmap(bmp, { x + 28.0f, y + 14.0f, x + 84.0f, y + 70.0f });
            }
            glass_->DrawTextStr(gridApps_[i].title, { x + 6.0f, y + 76.0f, x + 106.0f, y + 106.0f },
                                12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, { 1, 1, 1, 0.95f * a }, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        glass_->DrawTextStr(L"Click anywhere outside to return to desktop  •  Win+Alt+L",
                            { 0, h - 56.0f, w, h - 22.0f }, 12.5f, DWRITE_FONT_WEIGHT_NORMAL,
                            { 1, 1, 1, 0.65f * a }, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else if (mode_ == ShellMode::AltTabSwitcher) {
        float dpi = surf_.dpiScale;
        for (size_t i = 0; i < switcherWins_.size(); ++i) {
            RECT r = switcherWins_[i].thumbDst;
            D2D1_RECT_F card = { r.left / dpi - 12.0f, r.top / dpi - 12.0f, r.right / dpi + 12.0f, r.bottom / dpi + 36.0f };
            bool sel = (static_cast<int>(i) == switchSel_);
            glass_->DrawLiquidGlassPanel(card, 18.0f, theme, sel ? 0.95f : 0.12f, a);
            glass_->DrawTextStr(switcherWins_[i].title, { card.left + 10.0f, card.bottom - 30.0f, card.right - 10.0f, card.bottom - 6.0f },
                                12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, { 1, 1, 1, 0.96f * a }, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    ctx_->EndDraw(surf_);
}

} // namespace lequ
