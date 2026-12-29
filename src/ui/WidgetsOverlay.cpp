#include "WidgetsOverlay.hpp"
#include <winhttp.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace lequ {

WidgetsOverlay* WidgetsOverlay::s_inst_ = nullptr;

namespace {
struct NoteEditorCtx {
    std::wstring text;
    bool saved = false;
    HWND editHwnd = nullptr;
};

LRESULT CALLBACK NoteEditWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<NoteEditorCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            ctx = reinterpret_cast<NoteEditorCtx*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
            ctx->editHwnd = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", ctx->text.c_str(),
                                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                                            14, 14, 312, 140, hwnd, reinterpret_cast<HMENU>(101), cs->hInstance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Save Note", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                            140, 166, 92, 30, hwnd, reinterpret_cast<HMENU>(IDOK), cs->hInstance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE,
                            240, 166, 86, 30, hwnd, reinterpret_cast<HMENU>(IDCANCEL), cs->hInstance, nullptr);
            SetFocus(ctx->editHwnd);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDOK && ctx) {
                int len = GetWindowTextLengthW(ctx->editHwnd);
                std::wstring buf(static_cast<size_t>(len + 1), L'\0');
                GetWindowTextW(ctx->editHwnd, buf.data(), len + 1);
                buf.resize(static_cast<size_t>(len));
                ctx->text = std::move(buf);
                ctx->saved = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wp) == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
} // namespace

LRESULT CALLBACK WidgetsOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = s_inst_;
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_LBUTTONDBLCLK: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dy = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
            if (self->activeLayout_ && self->cachedCfg_.widgets.showStickyNote &&
                dy >= self->cachedCfg_.widgets.noteY - 56 && dy <= self->cachedCfg_.widgets.noteY + 66) {
                WNDCLASSEXW wc{};
                wc.cbSize = sizeof(wc);
                wc.hInstance = self->hInst_;
                wc.lpfnWndProc = NoteEditWndProc;
                wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
                wc.lpszClassName = L"LequNoteEditorClass";
                RegisterClassExW(&wc);

                NoteEditorCtx nctx{ self->activeLayout_->stickyNoteText, false, nullptr };
                HWND ed = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LequNoteEditorClass",
                                          L"Edit Lequ Quick Note", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                          CW_USEDEFAULT, CW_USEDEFAULT, 356, 244, nullptr, nullptr, self->hInst_, &nctx);
                if (ed) {
                    MSG m{};
                    while (IsWindow(ed)) {
                        BOOL gr = GetMessageW(&m, nullptr, 0, 0);
                        if (gr <= 0) {
                            if (gr == 0) PostQuitMessage(static_cast<int>(m.wParam));
                            break;
                        }
                        TranslateMessage(&m);
                        DispatchMessageW(&m);
                    }
                    if (nctx.saved && self->activeLayout_) {
                        self->activeLayout_->stickyNoteText = std::move(nctx.text);
                        self->needsRedraw_ = true;
                        if (self->onLayoutChanged_) self->onLayoutChanged_(*self->activeLayout_);
                    }
                }
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float scale = D3DContext::GetDpiScaleForWindow(hwnd);
            int dx = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
            int dy = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
            SetCapture(hwnd);
            self->HandleMouseDown(dx, dy);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (self->dragging_ != W_None) {
                float scale = D3DContext::GetDpiScaleForWindow(hwnd);
                int dx = static_cast<int>(static_cast<short>(LOWORD(lp)) / scale);
                int dy = static_cast<int>(static_cast<short>(HIWORD(lp)) / scale);
                self->HandleMouseMove(dx, dy);
            }
            return 0;
        case WM_LBUTTONUP:
            if (self->dragging_ != W_None) {
                self->HandleMouseUp();
                ReleaseCapture();
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool WidgetsOverlay::Create(HINSTANCE hInst, D3DContext* ctx, GlassRenderer* glass, AudioEngine* audio,
                            const HardwareInfo& hw, std::function<void(const WidgetLayout&)> onLayoutChanged) {
    hInst_ = hInst;
    ctx_ = ctx;
    glass_ = glass;
    audio_ = audio;
    hw_ = hw;
    onLayoutChanged_ = std::move(onLayoutChanged);
    s_inst_ = this;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.hInstance = hInst_;
    wc.lpfnWndProc = WndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LequWidgetsClass";
    RegisterClassExW(&wc);

    HMONITOR prim = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(prim, &mi);
    float dpi = D3DContext::GetPrimaryMonitorDpiScale();

    // Left desktop widget column (sits cleanly behind active app windows!)
    winW_ = static_cast<int>(310 * dpi);
    winH_ = static_cast<int>(760 * dpi);
    int x = mi.rcMonitor.left + static_cast<int>(18 * dpi);
    int y = mi.rcMonitor.top + static_cast<int>(56 * dpi);

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE,
        L"LequWidgetsClass", L"Lequ Widgets", WS_POPUP | WS_VISIBLE,
        x, y, winW_, winH_, nullptr, nullptr, hInst_, nullptr);
    if (!hwnd_) return false;

    SetWindowPos(hwnd_, HWND_BOTTOM, x, y, winW_, winH_, SWP_NOACTIVATE);
    return ctx_->CreateCompSurface(hwnd_, winW_, winH_, surf_);
}

void WidgetsOverlay::Shutdown() {
    if (ctx_) ctx_->DestroyCompSurface(surf_);
    if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    s_inst_ = nullptr;
}

void WidgetsOverlay::SetVisible(bool visible) {
    visible_ = visible;
    if (hwnd_) ShowWindow(hwnd_, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
}

void WidgetsOverlay::HandleMouseDown(int dipX, int dipY) {
    const auto& wl = cachedCfg_.widgets;
    // Check Now Playing transport buttons first (card height 124)
    if (wl.showNowPlaying && dipX >= 8 && dipX <= 284 && dipY >= wl.mediaY - 56 && dipY <= wl.mediaY + 68) {
        float relY = static_cast<float>(dipY) - (wl.mediaY - 56.0f);
        if (relY >= 74.0f && audio_) {
            if (dipX < 100) audio_->MediaPrev();
            else if (dipX < 190) audio_->MediaPlayPause();
            else audio_->MediaNext();
            needsRedraw_ = true;
            return;
        }
        dragging_ = W_Media;
        dragOffY_ = static_cast<float>(dipY) - wl.mediaY;
        return;
    }

    if (wl.showClock && dipY >= wl.clockY - 56 && dipY <= wl.clockY + 86) {
        dragging_ = W_Clock;
        dragOffY_ = static_cast<float>(dipY) - wl.clockY;
    } else if (wl.showTelemetry && dipY >= wl.teleY - 56 && dipY <= wl.teleY + 94) {
        dragging_ = W_Telemetry;
        dragOffY_ = static_cast<float>(dipY) - wl.teleY;
    } else if (wl.showStickyNote && dipY >= wl.noteY - 56 && dipY <= wl.noteY + 84) {
        dragging_ = W_Note;
        dragOffY_ = static_cast<float>(dipY) - wl.noteY;
    }
    (void)dragOffX_;
}

void WidgetsOverlay::HandleMouseMove(int /*dipX*/, int dipY) {
    if (!activeLayout_) return;
    float newY = std::clamp(static_cast<float>(dipY) - dragOffY_, 60.0f, 680.0f);
    switch (dragging_) {
        case W_Clock: activeLayout_->clockY = newY; break;
        case W_Telemetry: activeLayout_->teleY = newY; break;
        case W_Media: activeLayout_->mediaY = newY; break;
        case W_Note: activeLayout_->noteY = newY; break;
        default: break;
    }
    needsRedraw_ = true;
}

void WidgetsOverlay::HandleMouseUp() {
    if (dragging_ != W_None && activeLayout_ && onLayoutChanged_) {
        onLayoutChanged_(*activeLayout_);
    }
    dragging_ = W_None;
}

void WidgetsOverlay::FetchWeatherAsyncIfNeeded(const std::wstring& /*city*/) {
    if (weatherFetched_) return;
    weatherFetched_ = true;
    std::thread([this]() {
        HINTERNET hSession = WinHttpOpen(L"LequOS/2.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
        if (!hSession) return;
        HINTERNET hConn = WinHttpConnect(hSession, L"api.open-meteo.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (hConn) {
            HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET",
                L"/v1/forecast?latitude=23.81&longitude=90.41&current=temperature_2m,weather_code",
                nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
            if (hReq && WinHttpSendRequest(hReq, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(hReq, nullptr)) {
                DWORD avail = 0;
                std::string body;
                while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                    std::string chunk(avail, '\0');
                    DWORD read = 0;
                    if (WinHttpReadData(hReq, chunk.data(), avail, &read)) {
                        chunk.resize(read);
                        body += chunk;
                    } else break;
                }
                size_t p = body.find("\"temperature_2m\":");
                if (p != std::string::npos) {
                    // Find second occurrence inside "current" object
                    size_t p2 = body.find("\"temperature_2m\":", p + 17);
                    size_t target = (p2 != std::string::npos) ? p2 + 17 : p + 17;
                    double temp = std::strtod(body.c_str() + target, nullptr);
                    wchar_t buf[64];
                    std::swprintf(buf, 64, L"%.1f°C  Live Weather", temp);
                    weatherText_ = buf;
                    needsRedraw_ = true;
                }
            }
            if (hReq) WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
        }
        WinHttpCloseHandle(hSession);
    }).detach();
}

void WidgetsOverlay::UpdateAndRender(float /*dt*/, float totalTime, AppConfig& cfg, const ThemePreset& theme,
                                     const TelemetryStats& stats, const NowPlayingInfo& media) {
    activeLayout_ = &cfg.widgets;
    cachedCfg_ = cfg;

    if (!cfg.widgets.enabled || !visible_) {
        if (hwnd_ && IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
        return;
    }
    if (hwnd_ && !IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        lastBottomFg_ = nullptr;
    }
    // Only re-assert HWND_BOTTOM when foreground window changes (zero per-frame SetWindowPos spam)
    HWND curFg = GetForegroundWindow();
    if (curFg != lastBottomFg_) {
        lastBottomFg_ = curFg;
        SetWindowPos(hwnd_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    if (cfg.widgets.showWeather) FetchWeatherAsyncIfNeeded(cfg.widgets.weatherCity);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    if (st.wSecond != lastSec_) {
        lastSec_ = st.wSecond;
        needsRedraw_ = true;
    }

    if (!needsRedraw_ || !ctx_ || !glass_) return;
    needsRedraw_ = false;

    if (!ctx_->BeginDraw(surf_)) return;

    auto* dc = ctx_->D2DContext();
    const ColorF textMain = theme.darkMode ? ColorF{ 0.97f, 0.99f, 1.0f, 0.96f } : ColorF{ 0.08f, 0.12f, 0.22f, 0.96f };
    const ColorF textSub = theme.darkMode ? ColorF{ 0.80f, 0.88f, 0.98f, 0.80f } : ColorF{ 0.20f, 0.28f, 0.40f, 0.82f };

    // 1. Refractive Liquid Clock Card
    if (cfg.widgets.showClock) {
        float y = cfg.widgets.clockY - 56.0f;
        D2D1_RECT_F rc = { 6.0f, y, 286.0f, y + 134.0f };
        glass_->DrawLiquidGlassPanel(rc, 24.0f, theme, 0.20f);

        int h12 = st.wHour % 12;
        if (h12 == 0) h12 = 12;
        wchar_t timeBuf[32], dateBuf[64];
        std::swprintf(timeBuf, 32, L"%02d:%02d", h12, st.wMinute);
        const wchar_t* days[] = { L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday" };
        const wchar_t* months[] = { L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec" };
        std::swprintf(dateBuf, 64, L"%s, %s %d  •  %s", days[st.wDayOfWeek % 7], months[(st.wMonth - 1) % 12],
                      st.wDay, cfg.widgets.showWeather ? weatherText_.c_str() : L"Lequ OS");

        glass_->DrawTextStr(timeBuf, { 22.0f, y + 12.0f, 270.0f, y + 84.0f }, 52.0f,
                            DWRITE_FONT_WEIGHT_BOLD, textMain);
        glass_->DrawTextStr(dateBuf, { 24.0f, y + 86.0f, 270.0f, y + 114.0f }, 12.5f,
                            DWRITE_FONT_WEIGHT_SEMI_BOLD, textSub);
        glass_->DrawLequEmblem(252.0f, y + 34.0f, 14.0f, theme, totalTime);
    }

    // 2. Telemetry Orbs Card (CPU / RAM / Network)
    if (cfg.widgets.showTelemetry) {
        float y = cfg.widgets.teleY - 56.0f;
        D2D1_RECT_F rc = { 6.0f, y, 286.0f, y + 144.0f };
        glass_->DrawLiquidGlassPanel(rc, 24.0f, theme, 0.15f);
        glass_->DrawTextStr(L"System Telemetry", { 20.0f, y + 12.0f, 266.0f, y + 32.0f },
                            12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, textSub);

        auto drawBar = [&](float rowY, const wchar_t* lbl, float pct, const wchar_t* valStr) {
            glass_->DrawTextStr(lbl, { 20.0f, rowY, 80.0f, rowY + 20.0f }, 12.0f, DWRITE_FONT_WEIGHT_MEDIUM, textMain);
            glass_->DrawTextStr(valStr, { 188.0f, rowY, 268.0f, rowY + 20.0f }, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                textSub, DWRITE_TEXT_ALIGNMENT_TRAILING);
            D2D1_RECT_F tr = { 78.0f, rowY + 6.0f, 184.0f, rowY + 14.0f };
            ComPtr<ID2D1SolidColorBrush> trBr, fgBr;
            dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f), &trBr);
            dc->CreateSolidColorBrush(GlassRenderer::ToD2D(theme.accentGlow, 0.92f), &fgBr);
            if (trBr) dc->FillRoundedRectangle(D2D1::RoundedRect(tr, 4.0f, 4.0f), trBr.Get());
            if (fgBr) {
                float wFill = std::max(6.0f, (tr.right - tr.left) * std::clamp(pct / 100.0f, 0.0f, 1.0f));
                dc->FillRoundedRectangle(D2D1::RoundedRect({ tr.left, tr.top, tr.left + wFill, tr.bottom }, 4.0f, 4.0f), fgBr.Get());
            }
        };

        wchar_t cBuf[32], rBuf[32], nBuf[48];
        std::swprintf(cBuf, 32, L"%.0f%%", stats.cpuPct);
        std::swprintf(rBuf, 32, L"%.1f/%.0fG", stats.usedRamGB, stats.totalRamGB);
        std::swprintf(nBuf, 48, L"↓%.0f  ↑%.0f KB/s", stats.netDownKBps, stats.netUpKBps);
        drawBar(y + 42.0f, L"CPU", stats.cpuPct, cBuf);
        drawBar(y + 72.0f, L"RAM", stats.ramPct, rBuf);
        glass_->DrawTextStr(L"Net", { 20.0f, y + 104.0f, 68.0f, y + 126.0f }, 12.0f, DWRITE_FONT_WEIGHT_MEDIUM, textMain);
        glass_->DrawTextStr(nBuf, { 76.0f, y + 104.0f, 268.0f, y + 126.0f }, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            theme.accentGlow, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // 3. Now Playing Card
    if (cfg.widgets.showNowPlaying) {
        float y = cfg.widgets.mediaY - 56.0f;
        D2D1_RECT_F rc = { 6.0f, y, 286.0f, y + 118.0f };
        glass_->DrawLiquidGlassPanel(rc, 24.0f, theme, 0.15f);
        glass_->DrawTextStr(media.valid ? media.title : L"No Media Playing",
                            { 20.0f, y + 14.0f, 268.0f, y + 38.0f }, 13.5f, DWRITE_FONT_WEIGHT_BOLD, textMain);
        glass_->DrawTextStr(media.valid && !media.artist.empty() ? media.artist : L"Play music on PC for live beat sync",
                            { 20.0f, y + 38.0f, 268.0f, y + 58.0f }, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, textSub);

        glass_->DrawGlassButton({ 20.0f, y + 68.0f, 96.0f, y + 102.0f }, 11.0f, L"⏮", theme, false, false, 14.0f);
        glass_->DrawGlassButton({ 106.0f, y + 68.0f, 186.0f, y + 102.0f }, 11.0f,
                                media.isPlaying ? L"❚❚" : L"▶", theme, false, media.isPlaying, 14.0f);
        glass_->DrawGlassButton({ 196.0f, y + 68.0f, 272.0f, y + 102.0f }, 11.0f, L"⏭", theme, false, false, 14.0f);
    }

    // 4. Quick Glass Sticky Note
    if (cfg.widgets.showStickyNote) {
        float y = cfg.widgets.noteY - 56.0f;
        D2D1_RECT_F rc = { 6.0f, y, 286.0f, y + 118.0f };
        glass_->DrawLiquidGlassPanel(rc, 24.0f, theme, 0.12f);
        glass_->DrawTextStr(L"Quick Note", { 20.0f, y + 12.0f, 268.0f, y + 32.0f },
                            12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme.accentGlow);
        glass_->DrawTextStr(cfg.widgets.stickyNoteText, { 20.0f, y + 34.0f, 268.0f, y + 106.0f },
                            12.5f, DWRITE_FONT_WEIGHT_NORMAL, textMain,
                            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    }

    ctx_->EndDraw(surf_);
}

} // namespace lequ
