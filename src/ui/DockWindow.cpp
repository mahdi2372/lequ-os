#include "DockWindow.hpp"
#include "../core/WindowGlassifier.hpp"
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>

namespace fs = std::filesystem;

namespace lequ {

DockWindow* DockWindow::s_inst_ = nullptr;

namespace {
std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}
} // namespace

LRESULT CALLBACK DockWindow::PreviewWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK DockWindow::StackWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_KILLFOCUS) {
        self->HideFolderStackPopup();
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        float scale = D3DContext::GetDpiScaleForWindow(hwnd);
        int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
        int idx = (dipY - 42) / 34;
        if (idx >= 0 && idx < static_cast<int>(self->stackEntries_.size())) {
            std::wstring p = self->stackEntries_[idx].fullPath;
            self->HideFolderStackPopup();
            ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else {
            self->HideFolderStackPopup();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK DockWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE: {
            if (!self->mouseInside_) {
                self->mouseInside_ = true;
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
            }
            self->needsRedraw_ = true;
            break;
        }
        case WM_MOUSELEAVE:
            self->mouseInside_ = false;
            self->hoveredIndex_ = -1;
            self->HideDwmPreview();
            self->needsRedraw_ = true;
            break;
        case WM_LBUTTONUP: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dipX = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            int dipY = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
            self->HandleClick(dipX, dipY);
            break;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool DockWindow::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, const HardwareInfo& hw, DockCallbacks cb) {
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
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = L"LequDockClass";
    RegisterClassExW(&wc);

    WNDCLASSEXW wcPrev{};
    wcPrev.cbSize = sizeof(wcPrev);
    wcPrev.hInstance = hInst_;
    wcPrev.lpfnWndProc = PreviewWndProc;
    wcPrev.lpszClassName = L"LequDockPreviewClass";
    RegisterClassExW(&wcPrev);

    WNDCLASSEXW wcStack{};
    wcStack.cbSize = sizeof(wcStack);
    wcStack.hInstance = hInst_;
    wcStack.lpfnWndProc = StackWndProc;
    wcStack.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wcStack.lpszClassName = L"LequDockStackClass";
    RegisterClassExW(&wcStack);

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    float dpi = D3DContext::GetPrimaryMonitorDpiScale();

    winW_ = std::min<int>(mi.rcMonitor.right - mi.rcMonitor.left - 16, static_cast<int>(920 * dpi));
    winH_ = static_cast<int>(112 * dpi);
    winX_ = mi.rcMonitor.left + ((mi.rcMonitor.right - mi.rcMonitor.left) - winW_) / 2;
    winY_ = mi.rcMonitor.bottom - winH_ - static_cast<int>(6 * dpi);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE,
        L"LequDockClass", L"Lequ Dock", WS_POPUP | WS_VISIBLE,
        winX_, winY_, winW_, winH_, nullptr, nullptr, hInst_, nullptr);
    if (!hwnd_) return false;
    if (!ctx_->CreateCompSurface(hwnd_, winW_, winH_, surf_)) return false;

    int pw = static_cast<int>(240 * dpi);
    int ph = static_cast<int>(166 * dpi);
    previewHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE,
        L"LequDockPreviewClass", L"", WS_POPUP,
        0, 0, pw, ph, nullptr, nullptr, hInst_, nullptr);
    if (previewHwnd_) {
        D3DContext::ApplyNativeGlassBackdrop(previewHwnd_, 12, false, true, hw.isWindows11);
        ctx_->CreateCompSurface(previewHwnd_, pw, ph, previewSurf_);
    }

    int sw = static_cast<int>(280 * dpi);
    int sh = static_cast<int>(330 * dpi);
    stackHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP,
        L"LequDockStackClass", L"", WS_POPUP,
        0, 0, sw, sh, nullptr, nullptr, hInst_, nullptr);
    if (stackHwnd_) {
        D3DContext::ApplyNativeGlassBackdrop(stackHwnd_, 12, false, true, hw.isWindows11);
        ctx_->CreateCompSurface(stackHwnd_, sw, sh, stackSurf_);
    }

    return true;
}

void DockWindow::Shutdown() {
    HideDwmPreview();
    HideFolderStackPopup();
    if (ctx_) {
        ctx_->DestroyCompSurface(stackSurf_);
        ctx_->DestroyCompSurface(previewSurf_);
        ctx_->DestroyCompSurface(surf_);
    }
    if (stackHwnd_) { DestroyWindow(stackHwnd_); stackHwnd_ = nullptr; }
    if (previewHwnd_) { DestroyWindow(previewHwnd_); previewHwnd_ = nullptr; }
    if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    s_inst_ = nullptr;
}

void DockWindow::SetVisible(bool visible) {
    visible_ = visible;
    if (!visible) HideDwmPreview();
    if (hwnd_) ShowWindow(hwnd_, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
}

void DockWindow::SyncPins(const AppConfig& cfg) {
    items_.clear();

    // Launchpad & Spotlight built-ins first
    DockItem lp{};
    lp.title = L"Launchpad";
    lp.target = L"builtin:launchpad";
    lp.isBuiltinAction = true;
    items_.push_back(std::move(lp));

    for (const auto& pin : cfg.dockPins) {
        DockItem di{};
        di.title = pin.title;
        di.target = pin.targetPath;
        di.args = pin.args;
        di.isFolderStack = pin.isFolderStack;
        items_.push_back(std::move(di));
    }

    DockItem sep{};
    sep.isSeparator = true;
    items_.push_back(std::move(sep));

    // Downloads Folder Stack
    wchar_t* dlPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &dlPath)) && dlPath) {
        DockItem dl{};
        dl.title = L"Downloads";
        dl.target = dlPath;
        dl.isFolderStack = true;
        items_.push_back(std::move(dl));
        CoTaskMemFree(dlPath);
    }

    DockItem st{};
    st.title = L"Lequ Studio";
    st.target = L"builtin:studio";
    st.isBuiltinAction = true;
    items_.push_back(std::move(st));

    DockItem tr{};
    tr.title = L"Recycle Bin";
    tr.target = L"shell:RecycleBinFolder";
    tr.isBuiltinAction = true;
    items_.push_back(std::move(tr));

    needsRedraw_ = true;
}

void DockWindow::UpdateRunningState() {
    for (auto& it : items_) {
        it.isRunning = false;
        it.runningHwnd = nullptr;
    }

    struct Ctx { std::vector<DockItem>* items; } ctx{ &items_ };
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(hwnd)) return TRUE;
        LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
        LONG st = GetWindowLongW(hwnd, GWL_STYLE);
        if ((ex & WS_EX_TOOLWINDOW) || !(st & WS_CAPTION)) return TRUE;

        std::wstring proc = WindowGlassifier::GetWindowProcessName(hwnd);
        if (proc.empty()) return TRUE;

        auto* c = reinterpret_cast<Ctx*>(lp);
        for (auto& item : *c->items) {
            if (item.isSeparator || item.isBuiltinAction || item.isFolderStack) continue;
            std::wstring tgt = Lower(item.target);
            if (tgt.find(proc) != std::wstring::npos) {
                item.isRunning = true;
                if (!item.runningHwnd) item.runningHwnd = hwnd;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
}

void DockWindow::HideDwmPreview() {
    if (dwmThumb_) {
        DwmUnregisterThumbnail(dwmThumb_);
        dwmThumb_ = nullptr;
    }
    thumbSourceHwnd_ = nullptr;
    if (previewHwnd_ && IsWindowVisible(previewHwnd_)) {
        ShowWindow(previewHwnd_, SW_HIDE);
    }
}

void DockWindow::UpdateDwmPreview(int hoveredIndex, float itemCenterDipX, const ThemePreset& theme) {
    if (!previewHwnd_ || hoveredIndex < 0 || hoveredIndex >= static_cast<int>(items_.size())) {
        HideDwmPreview();
        return;
    }
    const DockItem& item = items_[hoveredIndex];
    if (!item.isRunning || !item.runningHwnd || !IsWindow(item.runningHwnd)) {
        HideDwmPreview();
        return;
    }

    if (thumbSourceHwnd_ != item.runningHwnd) {
        HideDwmPreview();
        if (SUCCEEDED(DwmRegisterThumbnail(previewHwnd_, item.runningHwnd, &dwmThumb_)) && dwmThumb_) {
            thumbSourceHwnd_ = item.runningHwnd;
            wchar_t title[128]{};
            GetWindowTextW(item.runningHwnd, title, 128);
            previewTitle_ = (title[0] != L'\0') ? title : item.title;
        }
    }

    if (!dwmThumb_) return;

    float dpi = D3DContext::GetDpiScaleForWindow(hwnd_);
    int pw = previewSurf_.width;
    int ph = previewSurf_.height;
    int px = winX_ + static_cast<int>(itemCenterDipX * dpi) - pw / 2;
    int py = winY_ - ph - static_cast<int>(6 * dpi);
    SetWindowPos(previewHwnd_, HWND_TOPMOST, px, py, pw, ph, SWP_NOACTIVATE | SWP_SHOWWINDOW);

    DWM_THUMBNAIL_PROPERTIES props{};
    props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY | DWM_TNP_SOURCECLIENTAREAONLY;
    props.fVisible = TRUE;
    props.opacity = 245;
    props.fSourceClientAreaOnly = FALSE;
    int pad = static_cast<int>(12 * dpi);
    int topPad = static_cast<int>(30 * dpi);
    props.rcDestination = { pad, topPad, pw - pad, ph - pad };
    DwmUpdateThumbnailProperties(dwmThumb_, &props);

    if (ctx_->BeginDraw(previewSurf_)) {
        float w = static_cast<float>(pw) / dpi;
        float h = static_cast<float>(ph) / dpi;
        glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, 16.0f, theme, 0.3f);
        ColorF tc = theme.darkMode ? ColorF{ 0.96f, 0.98f, 1.0f, 0.95f } : ColorF{ 0.08f, 0.12f, 0.20f, 0.95f };
        glass_->DrawTextStr(previewTitle_, { 12.0f, 4.0f, w - 12.0f, 26.0f }, 12.0f,
                            DWRITE_FONT_WEIGHT_SEMI_BOLD, tc, DWRITE_TEXT_ALIGNMENT_CENTER);
        ctx_->EndDraw(previewSurf_);
    }
}

void DockWindow::HideFolderStackPopup() {
    stackOpen_ = false;
    if (stackHwnd_ && IsWindowVisible(stackHwnd_)) ShowWindow(stackHwnd_, SW_HIDE);
}

void DockWindow::ShowFolderStackPopup(const DockItem& item, float itemCenterDipX) {
    if (!stackHwnd_ || !ctx_ || !glass_) return;
    if (stackOpen_ && stackFolder_ == item.target) {
        HideFolderStackPopup();
        return;
    }

    stackFolder_ = item.target;
    stackEntries_.clear();
    std::error_code ec;
    if (fs::exists(item.target, ec)) {
        for (const auto& entry : fs::directory_iterator(item.target, fs::directory_options::skip_permission_denied, ec)) {
            if (stackEntries_.size() >= 7) break;
            std::wstring nm = entry.path().filename().wstring();
            if (!nm.empty() && nm[0] != L'.') {
                stackEntries_.push_back({ nm, entry.path().wstring() });
            }
        }
    }
    stackEntries_.push_back({ L"↗ Open Folder in Explorer", item.target });

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);

    float dpi = surf_.dpiScale;
    int px = std::clamp(winX_ + static_cast<int>(itemCenterDipX * dpi) - stackSurf_.width / 2,
                        static_cast<int>(mi.rcMonitor.left + 8),
                        static_cast<int>(mi.rcMonitor.right - stackSurf_.width - 8));
    int py = winY_ - stackSurf_.height - static_cast<int>(6 * dpi);
    stackOpen_ = true;
    HideDwmPreview();
    D3DContext::ApplyNativeGlassBackdrop(stackHwnd_, 12, lastTheme_.darkMode, true, hw_.isWindows11);
    SetWindowPos(stackHwnd_, HWND_TOPMOST, px, py, stackSurf_.width, stackSurf_.height, SWP_SHOWWINDOW);
    SetForegroundWindow(stackHwnd_);
    RenderFolderStack(lastTheme_);
}

void DockWindow::RenderFolderStack(const ThemePreset& theme) {
    if (!stackOpen_ || !stackHwnd_ || !ctx_->BeginDraw(stackSurf_)) return;
    float w = static_cast<float>(stackSurf_.width) / stackSurf_.dpiScale;
    float h = static_cast<float>(stackSurf_.height) / stackSurf_.dpiScale;
    glass_->DrawLiquidGlassPanel({ 0.5f, 0.5f, w - 0.5f, h - 0.5f }, 12.0f, theme, 0.25f);
    ColorF tc = theme.darkMode ? ColorF{ 0.96f, 0.98f, 1.0f, 0.95f } : ColorF{ 0.08f, 0.12f, 0.20f, 0.95f };
    glass_->DrawTextStr(L"Folder Stack", { 16.0f, 10.0f, w - 16.0f, 34.0f }, 13.5f, DWRITE_FONT_WEIGHT_BOLD, tc);

    for (size_t i = 0; i < stackEntries_.size(); ++i) {
        float y = 42.0f + static_cast<float>(i) * 34.0f;
        glass_->DrawGlassButton({ 12.0f, y, w - 12.0f, y + 30.0f }, 9.0f, stackEntries_[i].name, theme, false,
                                i + 1 == stackEntries_.size(), 12.0f);
    }
    ctx_->EndDraw(stackSurf_);
}

void DockWindow::HandleClick(int dipX, int dipY) {
    int clicked = hoveredIndex_;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].isSeparator) continue;
        const auto& rc = items_[i].hitRc;
        if (dipX >= rc.left - 4.0f && dipX <= rc.right + 4.0f && dipY >= rc.top - 10.0f && dipY <= rc.bottom + 14.0f) {
            clicked = static_cast<int>(i);
            break;
        }
    }
    if (clicked < 0 || clicked >= static_cast<int>(items_.size())) return;
    DockItem& item = items_[clicked];
    if (item.isSeparator) return;
    item.bounceSpring.velocity = 12.0f;

    if (item.isFolderStack) {
        ShowFolderStackPopup(item, (item.hitRc.left + item.hitRc.right) * 0.5f);
    } else if (item.target == L"builtin:launchpad") {
        if (cb_.onLaunchpad) cb_.onLaunchpad();
    } else if (item.target == L"builtin:studio") {
        if (cb_.onOpenStudio) cb_.onOpenStudio();
    } else if (item.target == L"shell:RecycleBinFolder") {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", L"shell:RecycleBinFolder", nullptr, SW_SHOWNORMAL);
    } else if (item.isRunning && item.runningHwnd && IsWindow(item.runningHwnd)) {
        if (IsIconic(item.runningHwnd)) ShowWindow(item.runningHwnd, SW_RESTORE);
        SetForegroundWindow(item.runningHwnd);
    } else if (cb_.onLaunchItem) {
        cb_.onLaunchItem(item.target, item.args);
    }
}

void DockWindow::UpdateAndRender(float dt, float totalTime, const AppConfig& cfg, const ThemePreset& theme, const HardwareInfo& hw) {
    lastTheme_ = theme;
    if (!visible_ || !hwnd_ || !ctx_ || !glass_) return;

    if (lastDark_ != theme.darkMode) {
        lastDark_ = theme.darkMode;
        needsRedraw_ = true;
    }

    runningCheckTimer_ += dt;
    if (runningCheckTimer_ >= 1.2f) {
        runningCheckTimer_ = 0.0f;
        UpdateRunningState();
        needsRedraw_ = true;
    }

    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);

    if (cfg.dockAutoHide) {
        bool nearBottom = (cursor.y >= mi.rcMonitor.bottom - 10) || mouseInside_;
        hideOffsetSpring_.target = nearBottom ? 0.0f : 86.0f;
    } else {
        hideOffsetSpring_.target = 0.0f;
    }

    bool animating = hideOffsetSpring_.Step(dt);

    float dpi = surf_.dpiScale;
    float wDip = static_cast<float>(winW_) / dpi;
    float hDip = static_cast<float>(winH_) / dpi;
    const float baseIcon = 44.0f * cfg.dockScale;
    const float gap = 10.0f * cfg.dockScale;

    // Compute natural centered layout width
    float totalW = 24.0f;
    for (const auto& it : items_) {
        totalW += it.isSeparator ? 14.0f : (baseIcon + gap);
    }
    float startX = (wDip - totalW) * 0.5f + 12.0f;

    float localMouseX = static_cast<float>(cursor.x - winX_) / dpi;
    float localMouseY = static_cast<float>(cursor.y - winY_) / dpi;
    bool cursorOverBar = mouseInside_ && (localMouseY >= 14.0f && localMouseY <= hDip);

    hoveredIndex_ = -1;
    float curX = startX;
    float hoveredCenterDipX = 0.0f;
    for (size_t i = 0; i < items_.size(); ++i) {
        auto& it = items_[i];
        if (it.isSeparator) {
            curX += 14.0f;
            continue;
        }
        float cx = curX + baseIcon * 0.5f;
        float dist = std::fabs(localMouseX - cx);
        float targetScale = 1.0f;
        if (cursorOverBar && dist < 110.0f) {
            float g = std::exp(-(dist * dist) / (2.0f * 46.0f * 46.0f));
            targetScale = 1.0f + (cfg.dockMagnification - 1.0f) * g;
            if (dist < (baseIcon * 0.58f)) {
                hoveredIndex_ = static_cast<int>(i);
                hoveredCenterDipX = cx;
            }
        }
        it.scaleSpring.target = targetScale;
        it.bounceSpring.target = 0.0f;
        if (it.scaleSpring.Step(dt)) animating = true;
        if (it.bounceSpring.Step(dt)) animating = true;
        curX += baseIcon + gap;
    }

    if (animating) needsRedraw_ = true;

    // Position window vertically if auto-hiding
    int desiredY = mi.rcMonitor.bottom - winH_ - static_cast<int>(6 * dpi) + static_cast<int>(hideOffsetSpring_.value * dpi);
    if (std::abs(desiredY - winY_) >= 1) {
        winY_ = desiredY;
        SetWindowPos(hwnd_, HWND_TOPMOST, winX_, winY_, winW_, winH_, SWP_NOACTIVATE);
    }

    if (hoveredIndex_ >= 0 && !cfg.dockAutoHide) {
        UpdateDwmPreview(hoveredIndex_, hoveredCenterDipX, theme);
    } else {
        HideDwmPreview();
    }

    if (!needsRedraw_) return;
    needsRedraw_ = false;

    if (!ctx_->BeginDraw(surf_)) return;

    // Recompute dynamic capsule width as icons magnify
    float capsulePad = 14.0f;
    float dynamicW = capsulePad * 2.0f;
    for (const auto& it : items_) {
        dynamicW += it.isSeparator ? 14.0f : (baseIcon * it.scaleSpring.value + gap);
    }
    dynamicW -= gap * 0.5f;
    float capLeft = (wDip - dynamicW) * 0.5f;
    float capRight = capLeft + dynamicW;
    float capTop = hDip - (baseIcon + 20.0f);
    float capBot = hDip - 6.0f;

    glass_->DrawLiquidGlassPanel({ capLeft, capTop, capRight, capBot }, 22.0f, theme, mouseInside_ ? 0.35f : 0.08f);

    auto* dc = ctx_->D2DContext();
    float drawX = capLeft + capsulePad;

    for (size_t i = 0; i < items_.size(); ++i) {
        auto& it = items_[i];
        if (it.isSeparator) {
            ComPtr<ID2D1SolidColorBrush> sepBr;
            dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, theme.darkMode ? 0.22f : 0.45f), &sepBr);
            if (sepBr) {
                dc->DrawLine({ drawX + 5.0f, capTop + 12.0f }, { drawX + 5.0f, capBot - 12.0f }, sepBr.Get(), 1.2f);
            }
            drawX += 14.0f;
            continue;
        }

        float sz = baseIcon * it.scaleSpring.value;
        float lift = (sz - baseIcon) * 0.85f + std::fabs(it.bounceSpring.value) * 3.0f;
        float ix = drawX;
        float iy = capBot - 12.0f - sz - lift;

        // Soft icon glass capsule backing
        D2D1_RECT_F iconRc = { ix, iy, ix + sz, iy + sz };
        it.hitRc = iconRc;
        if (it.target == L"builtin:launchpad" || it.target == L"builtin:studio") {
            glass_->DrawLiquidGlassPanel(iconRc, sz * 0.26f, theme, (hoveredIndex_ == static_cast<int>(i)) ? 0.8f : 0.3f);
            if (it.target == L"builtin:studio") {
                glass_->DrawLequEmblem(ix + sz * 0.5f, iy + sz * 0.5f, sz * 0.30f, theme, totalTime);
            } else {
                ColorF tc = { 1.0f, 1.0f, 1.0f, 0.95f };
                glass_->DrawTextStr(L"⊞", iconRc, sz * 0.46f, DWRITE_FONT_WEIGHT_BOLD, tc,
                                    DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        } else {
            ID2D1Bitmap1* bmp = glass_->GetOrLoadAppIcon(it.target);
            if (bmp) {
                dc->DrawBitmap(bmp, iconRc, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
            } else {
                glass_->DrawLiquidGlassPanel(iconRc, sz * 0.26f, theme, 0.3f);
                glass_->DrawTextStr(it.title.substr(0, 1), iconRc, sz * 0.44f, DWRITE_FONT_WEIGHT_BOLD,
                                    { 1.0f, 1.0f, 1.0f, 0.95f }, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }

        // Active running dot below icon
        if (it.isRunning) {
            ComPtr<ID2D1SolidColorBrush> dotBr;
            dc->CreateSolidColorBrush(GlassRenderer::ToD2D(theme.accentGlow, 0.98f), &dotBr);
            if (dotBr) {
                dc->FillEllipse(D2D1::Ellipse({ ix + sz * 0.5f, capBot - 5.5f }, 2.4f, 2.4f), dotBr.Get());
            }
        }

        // Floating glass tooltip pill above hovered icon
        if (hoveredIndex_ == static_cast<int>(i)) {
            float tw = std::max(72.0f, static_cast<float>(it.title.size()) * 7.8f + 22.0f);
            float tx = ix + sz * 0.5f - tw * 0.5f;
            float ty = std::max(2.0f, iy - 30.0f);
            D2D1_RECT_F tipRc = { tx, ty, tx + tw, ty + 24.0f };
            glass_->DrawLiquidGlassPanel(tipRc, 10.0f, theme, 0.3f, 0.95f);
            ColorF tc = theme.darkMode ? ColorF{ 0.97f, 0.99f, 1.0f, 0.96f } : ColorF{ 0.08f, 0.12f, 0.20f, 0.96f };
            glass_->DrawTextStr(it.title, tipRc, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, tc,
                                DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        drawX += sz + gap;
    }

    ctx_->EndDraw(surf_);
}

} // namespace lequ
