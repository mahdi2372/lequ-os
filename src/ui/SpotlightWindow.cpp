#include "SpotlightWindow.hpp"
#include <algorithm>

namespace lequ {

SpotlightWindow* SpotlightWindow::s_inst_ = nullptr;

LRESULT CALLBACK SpotlightWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_KILLFOCUS:
            self->Close();
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                self->Close();
                return 0;
            }
            if (wp == VK_RETURN) {
                self->ExecuteSelected();
                return 0;
            }
            if (wp == VK_DOWN && !self->results_.empty()) {
                self->selectedIdx_ = (self->selectedIdx_ + 1) % static_cast<int>(self->results_.size());
                self->needsRedraw_ = true;
                return 0;
            }
            if (wp == VK_UP && !self->results_.empty()) {
                self->selectedIdx_ = (self->selectedIdx_ - 1 + static_cast<int>(self->results_.size())) %
                                     static_cast<int>(self->results_.size());
                self->needsRedraw_ = true;
                return 0;
            }
            if (wp == VK_BACK && !self->clipboardMode_ && !self->query_.empty()) {
                self->query_.pop_back();
                self->RefreshResults();
                return 0;
            }
            break;
        case WM_CHAR:
            if (!self->clipboardMode_ && wp >= 32 && wp != 127) {
                self->query_.push_back(static_cast<wchar_t>(wp));
                self->RefreshResults();
                return 0;
            }
            break;
        case WM_LBUTTONUP: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
            if (dipY >= 72) {
                int idx = (dipY - 72) / 50;
                if (idx >= 0 && idx < static_cast<int>(self->results_.size())) {
                    self->selectedIdx_ = idx;
                    self->ExecuteSelected();
                }
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool SpotlightWindow::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, SpotlightIndex* index,
                             const HardwareInfo& hw, std::function<void(const SpotlightEntry&)> onExecute) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    index_ = index;
    hw_ = hw;
    onExecute_ = std::move(onExecute);
    s_inst_ = this;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInst_;
    wc.lpfnWndProc = WndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
    wc.lpszClassName = L"LequSpotlightClass";
    RegisterClassExW(&wc);

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    float dpi = D3DContext::GetPrimaryMonitorDpiScale();

    winW_ = static_cast<int>(640 * dpi);
    winH_ = static_cast<int>(460 * dpi);
    int x = mi.rcMonitor.left + ((mi.rcMonitor.right - mi.rcMonitor.left) - winW_) / 2;
    int y = mi.rcMonitor.top + static_cast<int>(125 * dpi);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP,
        L"LequSpotlightClass", L"Lequ Spotlight", WS_POPUP,
        x, y, winW_, winH_, nullptr, nullptr, hInst_, nullptr);
    if (!hwnd_) return false;
    D3DContext::ApplyNativeGlassBackdrop(hwnd_, 12, false, true, hw.isWindows11);
    return ctx_->CreateCompSurface(hwnd_, winW_, winH_, surf_);
}

void SpotlightWindow::Shutdown() {
    if (ctx_) ctx_->DestroyCompSurface(surf_);
    if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    s_inst_ = nullptr;
}

void SpotlightWindow::RefreshResults() {
    results_.clear();
    if (clipboardMode_ && index_) {
        auto clips = index_->GetClipboardHistory();
        for (size_t i = 0; i < std::min<size_t>(7, clips.size()); ++i) {
            std::wstring title = clips[i];
            if (title.size() > 54) title = title.substr(0, 52) + L"…";
            results_.push_back({ SpotlightEntry::Kind::ClipItem, title, L"Click or Enter to copy to clipboard", L"copy:" + clips[i] });
        }
    } else if (index_) {
        results_ = index_->Query(query_, 7);
    }
    selectedIdx_ = 0;
    needsRedraw_ = true;
}

void SpotlightWindow::OpenSpotlight() {
    if (open_) { Close(); return; }
    if (GetTickCount64() - lastClosedTick_ < 200) return;
    clipboardMode_ = false;
    query_.clear();
    RefreshResults();
    open_ = true;
    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void SpotlightWindow::OpenClipboardHistory() {
    if (open_ && clipboardMode_) { Close(); return; }
    if (GetTickCount64() - lastClosedTick_ < 200) return;
    clipboardMode_ = true;
    query_.clear();
    RefreshResults();
    open_ = true;
    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void SpotlightWindow::Close() {
    if (open_) lastClosedTick_ = GetTickCount64();
    open_ = false;
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

void SpotlightWindow::ExecuteSelected() {
    if (selectedIdx_ >= 0 && selectedIdx_ < static_cast<int>(results_.size())) {
        SpotlightEntry chosen = results_[selectedIdx_];
        Close();
        if (onExecute_) onExecute_(chosen);
    } else {
        Close();
    }
}

void SpotlightWindow::Render(float timeSec, const ThemePreset& theme, const HardwareInfo& hw) {
    if (!open_ || !hwnd_ || !ctx_ || !glass_) return;
    if (!needsRedraw_) return;
    needsRedraw_ = false;

    D3DContext::ApplyNativeGlassBackdrop(hwnd_, 12, theme.darkMode, true, hw.isWindows11);
    if (!ctx_->BeginDraw(surf_)) return;

    float w = static_cast<float>(surf_.width) / surf_.dpiScale;
    float h = static_cast<float>(surf_.height) / surf_.dpiScale;
    glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, 12.0f, theme, 0.35f);

    const ColorF textMain = theme.darkMode ? ColorF{ 0.97f, 0.98f, 1.0f, 0.96f } : ColorF{ 0.08f, 0.12f, 0.20f, 0.96f };
    const ColorF textSub = theme.darkMode ? ColorF{ 0.78f, 0.86f, 0.96f, 0.76f } : ColorF{ 0.22f, 0.30f, 0.42f, 0.80f };

    // Search header
    glass_->DrawLequEmblem(34.0f, 36.0f, 13.0f, theme, timeSec);
    std::wstring headerText = clipboardMode_
        ? L"Glass Clipboard History  (Enter to copy)"
        : (query_.empty() ? L"Lequ Spotlight — Search apps, math (250*1.15), commands…" : query_ + L"|");
    glass_->DrawTextStr(headerText, { 58.0f, 14.0f, w - 20.0f, 58.0f }, 18.0f,
                        query_.empty() && !clipboardMode_ ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_SEMI_BOLD,
                        query_.empty() && !clipboardMode_ ? textSub : textMain);

    auto* dc = ctx_->D2DContext();
    ComPtr<ID2D1SolidColorBrush> divBr;
    dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, theme.darkMode ? 0.14f : 0.34f), &divBr);
    if (divBr) dc->DrawLine({ 18.0f, 66.0f }, { w - 18.0f, 66.0f }, divBr.Get(), 1.0f);

    for (size_t i = 0; i < results_.size(); ++i) {
        float y = 74.0f + static_cast<float>(i) * 50.0f;
        D2D1_RECT_F rowRc = { 14.0f, y, w - 14.0f, y + 46.0f };
        const bool sel = (static_cast<int>(i) == selectedIdx_);
        if (sel) {
            glass_->DrawGlassButton(rowRc, 12.0f, L"", theme, true, true, 12.0f);
        }

        if (results_[i].kind == SpotlightEntry::Kind::App) {
            glass_->DrawAppIconSquircle({ 24.0f, y + 7.0f, 56.0f, y + 39.0f },
                                        results_[i].title, results_[i].actionId, theme, timeSec);
        } else {
            const wchar_t* badge = (results_[i].kind == SpotlightEntry::Kind::MathResult) ? L"=" :
                                   (results_[i].kind == SpotlightEntry::Kind::ClipItem ? L"⎘" : L"◈");
            glass_->DrawTextStr(badge, { 24.0f, y + 6.0f, 58.0f, y + 40.0f }, 19.0f, DWRITE_FONT_WEIGHT_BOLD,
                                sel ? ColorF{ 1,1,1,1 } : theme.accentGlow, DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        glass_->DrawTextStr(results_[i].title, { 68.0f, y + 5.0f, w - 26.0f, y + 26.0f }, 14.0f,
                            DWRITE_FONT_WEIGHT_SEMI_BOLD, sel ? ColorF{ 1,1,1,0.98f } : textMain);
        glass_->DrawTextStr(results_[i].subtitle, { 68.0f, y + 25.0f, w - 26.0f, y + 43.0f }, 11.5f,
                            DWRITE_FONT_WEIGHT_NORMAL, sel ? ColorF{ 0.92f,0.96f,1.0f,0.90f } : textSub);
    }

    if (results_.empty()) {
        glass_->DrawTextStr(clipboardMode_ ? L"Clipboard history is empty — copy any text first." : L"No matching apps or commands.",
                            { 24.0f, 120.0f, w - 24.0f, 180.0f }, 14.0f, DWRITE_FONT_WEIGHT_NORMAL, textSub,
                            DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    ctx_->EndDraw(surf_);
}

} // namespace lequ
