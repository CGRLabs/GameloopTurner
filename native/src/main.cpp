// ─────────────────────────────────────────────────────────────────────────────
// GameLoop Tuner — WinMain + DirectX 11 host.
//
// Replaces src/main.py's ctkinter.CTk shell. Responsibilities, in order:
//
//   1. DPI awareness BEFORE any window exists
//   2. DX11 device + swap chain on a resizable window
//   3. ImGui context, theme, font atlas
//   4. The frame loop, including the idle throttle that keeps background CPU
//      at 0%
//   5. Teardown in reverse
//
// UAC
// ---
// The Python build popped a messagebox at runtime and exited when it was not
// elevated. This build requests elevation through the embedded manifest
// (cmake/app.manifest.in), so Windows prompts BEFORE the process image is
// mapped and there is no runtime check to fail.
//
// IDLE THROTTLING
// ---------------
// An uncapped immediate-mode loop burns a core redrawing an unchanged window.
// This loop sleeps in tiers and, crucially, SKIPS the whole frame when nothing
// has invalidated it. Skipping is what makes "0% CPU in the tray" true rather
// than approximately true — sleeping after a full render still costs a
// present per wake-up.
// ─────────────────────────────────────────────────────────────────────────────
#include <windows.h>
#include <commctrl.h>
#include <d3d11.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <tchar.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "imgui.h"

#include "glt/core/i18n.hpp"
#include "glt/core/log.hpp"
#include "glt/core/backups.hpp"
#include "glt/core/db.hpp"
#include "glt/core/keymaps.hpp"
#include "glt/core/perf.hpp"
#include "glt/core/paths.hpp"
#include "glt/core/preflight.hpp"
#include "glt/core/procs.hpp"
#include "glt/core/registry.hpp"
#include "glt/core/report.hpp"
#include "glt/core/settings.hpp"

#include <nlohmann/json.hpp>
#include "glt/core/strings.hpp"
#include "glt/core/update.hpp"
#include "glt/ui/app.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/guide.hpp"
#include "glt/ui/icon.hpp"
#include "glt/ui/intro.hpp"
#include "glt/ui/page_dashboard.hpp"
#include "glt/ui/pages.hpp"
#include "glt/ui/sidebar.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

// imgui_impl_win32.h keeps the WndProc declaration inside `#if 0` in 1.91.x:
// the symbol exists in the .cpp but is not part of the published API. Without
// this forward declaration the window procedure cannot hand messages to ImGui,
// and every widget silently stops receiving mouse and keyboard input.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

// ── Frame budget ─────────────────────────────────────────────────────────────

// Sleep between frames, per state. The tiers are deliberately coarse: finer
// granularity buys nothing visible and costs wake-ups.
constexpr int kSleepActiveMs = 0;     // being interacted with
constexpr int kSleepHoverMs = 33;     // ~30 fps while hovered but idle
constexpr int kSleepVisibleMs = 250;  // ~4 fps while visible but unfocused
constexpr int kSleepHiddenMs = 1000;  // ~1 fps while minimised

// How long a frame stays "active" after the last input, so a click does not
// drop to 4 fps the instant the button is released.
constexpr ULONGLONG kActiveHoldMs = 400;

constexpr int kMinWidth = 900;
constexpr int kMinHeight = 640;
constexpr int kDefaultWidth = 1180;
constexpr int kDefaultHeight = 780;

constexpr wchar_t kWindowClass[] = L"GameLoopTunerHost";
constexpr wchar_t kWindowTitle[] = L"GameLoop Tuner";

struct Host {
    HWND hwnd = nullptr;
    bool running = true;
    bool resized = true;
    bool foreground = true;

    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    IDXGISwapChain* swap_chain = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;

    UINT dpi = 96;
    ULONGLONG last_input = 0;  // GetTickCount64 at the last interaction
    bool hovered = false;
    bool was_minimised = false;

    void create_render_target();
    void destroy_render_target();
    bool create_device_d3d(HWND wnd);
    void cleanup_device_d3d();
    void resize_from_client();
};

Host g_host;

// Set once, before the frame loop. The idle policy needs to ask the App whether
// a worker is running or a modal is pending, and Host is a plain struct that
// deliberately does not own the App.
glt::ui::App* g_app = nullptr;

void mark_interaction() {
    g_host.last_input = ::GetTickCount64();
    g_host.hovered = true;
}

// ── Idle policy ──────────────────────────────────────────────────────────────

// Frame pacing is timer-driven in wWinMain (~60 fps while animating/hovered,
// ~30 fps idle, slower unfocused/minimised). That guarantees worker posts, log
// lines and toasts are rendered even when the mouse is completely still.

// ── DX11 ─────────────────────────────────────────────────────────────────────

void Host::create_render_target() {
    ID3D11Texture2D* back = nullptr;
    if (SUCCEEDED(swap_chain->GetBuffer(0, IID_PPV_ARGS(&back))) && back != nullptr) {
        device->CreateRenderTargetView(back, nullptr, &rtv);
        back->Release();
    }
}

void Host::destroy_render_target() {
    if (rtv) {
        rtv->Release();
        rtv = nullptr;
    }
}

void Host::resize_from_client() {
    if (!swap_chain) return;

    destroy_render_target();

    RECT cr{};
    ::GetClientRect(hwnd, &cr);
    const auto w = static_cast<UINT>(cr.right);
    const auto h = static_cast<UINT>(cr.bottom);

    if (w == 0 || h == 0) {
        // Minimised: the buffers stay at their current size and are rebuilt on
        // restore. Resizing a swap chain to 0x0 fails.
        return;
    }

    if (FAILED(swap_chain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0))) {
        // Device removed / reset: drop everything so the next frame rebuilds.
        cleanup_device_d3d();
        return;
    }
    create_render_target();
    resized = true;
}

bool Host::create_device_d3d(HWND wnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = wnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    // DISCARD rather than FLIP: flip-model needs a flip-model-compatible
    // buffer format, which older Intel/AMD laptop drivers do not always offer.
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got{};

    HRESULT hr = ::D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels,
        static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &sd, &swap_chain, &device,
        &got, &context);

    if (hr == DXGI_ERROR_UNSUPPORTED) {
        // WARP keeps the UI usable on a machine whose GPU driver is disabled or
        // mismatched, instead of showing "cannot start".
        hr = ::D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels,
            static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &sd, &swap_chain,
            &device, &got, &context);
    }
    if (FAILED(hr)) return false;

    create_render_target();
    return rtv != nullptr;
}

void Host::cleanup_device_d3d() {
    destroy_render_target();
    if (swap_chain) {
        swap_chain->Release();
        swap_chain = nullptr;
    }
    if (context) {
        context->Release();
        context = nullptr;
    }
    if (device) {
        device->Release();
        device = nullptr;
    }
}

// ── WndProc ──────────────────────────────────────────────────────────────────

LRESULT WINAPI wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    // ImGui gets first refusal on every message so its own input handling
    // (cursor shape, key capture, nav) works without special-casing here.
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;

    switch (msg) {
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) {
                g_host.resize_from_client();
            }
            mark_interaction();
            return 0;

        case WM_DPICHANGED: {
            // Per-monitor v2. Applying the suggested rect avoids a visible jump;
            // the font atlas is rebuilt at the new scale further down the loop.
            g_host.dpi = HIWORD(wp);
            if (auto* rect = reinterpret_cast<RECT*>(lp)) {
                ::SetWindowPos(hwnd, nullptr, rect->left, rect->top, rect->right - rect->left,
                               rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            g_host.resized = true;
            mark_interaction();
            return 0;
        }

        case WM_GETMINMAXINFO:
            if (auto* mmi = reinterpret_cast<MINMAXINFO*>(lp)) {
                RECT wa{};
                if (::SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
                    const int mw = (std::max)(720, static_cast<int>(wa.right - wa.left) - 16);
                    const int mh = (std::max)(520, static_cast<int>(wa.bottom - wa.top) - 16);
                    mmi->ptMinTrackSize.x = (std::min)(kMinWidth, mw);
                    mmi->ptMinTrackSize.y = (std::min)(kMinHeight, mh);
                } else {
                    mmi->ptMinTrackSize.x = 800;
                    mmi->ptMinTrackSize.y = 600;
                }
            }
            return 0;

        case WM_SETCURSOR:
            // Hand the cursor back to ImGui while it wants it (I-beam over text,
            // hand over buttons) instead of letting the class default win.
            if (LOWORD(lp) == HTCLIENT && ImGui::GetIO().WantCaptureMouse) return 0;
            break;

        case WM_MOUSEMOVE:
            mark_interaction();
            break;

        case WM_MOUSELEAVE:
            g_host.hovered = false;
            break;

        case WM_ACTIVATEAPP:
            g_host.foreground = (wp != FALSE);
            if (g_host.foreground) mark_interaction();
            return 0;

        case WM_DESTROY:
            g_host.running = false;
            ::PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

// ── Modal ────────────────────────────────────────────────────────────────────

// The confirmation dialog. answer_prompt() invokes the stored callback, which
// App guarantees runs on the render thread — so it is safe to call here.
void draw_modal(glt::ui::App& app) {
    if (!app.has_pending_prompt()) return;

    ImGui::OpenPopup("##confirm");
    ImGui::SetNextWindowSize(ImVec2(460.0f, 0.0f), ImGuiCond_Appearing);

    bool open = true;
    if (ImGui::BeginPopupModal("##confirm", &open,
                               ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings)) {
        const auto& details = app.pending_prompt_details();
        ImGui::PushFont(glt::ui::fonts::current().heading);
        ImGui::TextUnformatted(details.title.c_str());
        ImGui::PopFont();

        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::TextUnformatted(app.pending_prompt().c_str());
        ImGui::PopTextWrapPos();

        // Detailed confirmations list exactly what will change and what will
        // NOT be covered, so nothing is a surprise after pressing the button.
        auto draw_list = [&](const char* heading, const std::vector<std::string>& items,
                             ImU32 marker, ImU32 text_col) {
            if (items.empty()) return;
            ImGui::Dummy(ImVec2(0, 10));
            ImGui::PushFont(glt::ui::fonts::current().small_text);
            ImGui::PushStyleColor(ImGuiCol_Text, glt::ui::theme::vec(glt::ui::theme::kTextPrimary));
            ImGui::TextUnformatted(heading);
            ImGui::PopStyleColor();
            ImGui::Dummy(ImVec2(0, 4));
            for (const auto& line : items) {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float lh = ImGui::GetTextLineHeight();
                ImGui::GetWindowDrawList()->AddCircleFilled(
                    ImVec2(p.x + 5.0f, p.y + lh * 0.5f), 3.0f, marker, 12);
                ImGui::Dummy(ImVec2(14.0f, 0.0f));
                ImGui::SameLine(0, 4.0f);
                ImGui::PushStyleColor(ImGuiCol_Text, text_col);
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
                ImGui::TextUnformatted(line.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
                ImGui::Dummy(ImVec2(0, 3));
            }
            ImGui::PopFont();
        };
        draw_list("Will be restored:", details.restores,
                  glt::ui::theme::u32(glt::ui::theme::vec(glt::ui::theme::kOk)),
                  glt::ui::theme::u32(glt::ui::theme::vec(glt::ui::theme::kTextMuted)));
        draw_list("Not covered by this button:", details.not_covered,
                  glt::ui::theme::u32(glt::ui::theme::vec(glt::ui::theme::kWarn)),
                  glt::ui::theme::u32(glt::ui::theme::vec(glt::ui::theme::kTextDim)));

        ImGui::Dummy(ImVec2(0, 14));

        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            ImGui::CloseCurrentPopup();
            app.answer_prompt(false);
            ImGui::EndPopup();
            if (!open) app.answer_prompt(false);
            return;
        }

        const float avail = ImGui::GetContentRegionAvail().x;
        if (details.confirm_label == "Yes") {
            const float half = (avail - 8.0f) * 0.5f;
            if (glt::ui::widgets::primary_button(glt::i18n::tr(details.confirm_label.c_str()), {},
                                                 half, true, 36.0f)) {
                ImGui::CloseCurrentPopup();
                app.answer_prompt(true);
            }
            ImGui::SameLine(0, 10.0f);
            if (glt::ui::widgets::secondary_button(glt::i18n::tr(details.cancel_label.c_str()), {},
                                                   half, true, 36.0f)) {
                ImGui::CloseCurrentPopup();
                app.answer_prompt(false);
            }
        } else {
            // Wide, explicit confirm label for the restore-point dialog.
            const float cancel_w = 120.0f;
            const float confirm_w = std::max(180.0f, avail - cancel_w - 10.0f);
            if (glt::ui::widgets::primary_button(glt::i18n::tr(details.confirm_label.c_str()),
                                                 "\uE72C", confirm_w, true, 38.0f)) {
                ImGui::CloseCurrentPopup();
                app.answer_prompt(true);
            }
            ImGui::SameLine(0, 10.0f);
            if (glt::ui::widgets::secondary_button(glt::i18n::tr(details.cancel_label.c_str()), {},
                                                   cancel_w, true, 38.0f)) {
                ImGui::CloseCurrentPopup();
                app.answer_prompt(false);
            }
        }

        ImGui::EndPopup();
    }

    // Esc, or clicking outside, closes the popup without answering.
    if (!open) app.answer_prompt(false);
}

// ── Frame ────────────────────────────────────────────────────────────────────

void render_frame(glt::ui::App& app, glt::ui::intro::State& intro_state,
                  glt::ui::guide::State& guide_state) {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    glt::ui::guide::begin_frame();

    // Background work first, so THIS frame displays its results.
    app.drain();
    app.pump_drift();

    // ── The one and only ImGui window ─────────────────────────────────────
    //
    // The app MUST open a window. If it does not, ImGui files every widget into
    // its implicit "Debug" window, which draws a title bar, a border, rounded
    // corners and a collapsing header of its own AROUND the whole application —
    // the UI then reads as a window inside a window instead of as the app.
    //
    // This one is pinned to the entire client area and stripped of every piece
    // of chrome: the OS frame already supplies the title bar and the resize
    // border, so a second set is pure duplication. Rounding and the border are
    // zeroed for the same reason — a rounded rectangle inset inside the OS
    // frame is the other half of the "app in an app" look.
    //
    // The theme's WindowPadding (kPagePadX / kPagePadY) is deliberately left
    // in place: it is what puts the pages inside their margins. Every page
    // pushes padding to zero for its own children via theme::push_transparent,
    // so they draw against the app chrome rather than nesting a second inset.
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(viewport->WorkSize, ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    ImGui::Begin("##glt_host", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoSavedSettings);

    const bool intro_blocking = intro_state.active && !intro_state.fading;
    if (!intro_blocking) {
    draw_sidebar(app);

    ImGui::SameLine(0, 0);
    switch (app.page()) {
        case glt::ui::Page::Dashboard:   glt::ui::draw_dashboard(app);   break;
        case glt::ui::Page::Keymaps:     glt::ui::draw_keymaps(app);     break;
        case glt::ui::Page::Performance: glt::ui::draw_performance(app); break;
        case glt::ui::Page::VmPriority:  glt::ui::draw_performance(app); break;
        case glt::ui::Page::Network:     glt::ui::draw_network(app);     break;
        case glt::ui::Page::Backups:     glt::ui::draw_backups(app);     break;
        case glt::ui::Page::Logs:        glt::ui::draw_logs(app);        break;
        case glt::ui::Page::Settings:    glt::ui::draw_settings(app);    break;
    }

    // Opened while the host window is the current one, so the modal dims only
    // this window rather than something with no parent at all.
    draw_modal(app);

    // Floating toast notification at bottom right corner
    {
        const auto& toast = app.current_toast();
        if (toast.active) {
            if (std::chrono::steady_clock::now() > toast.expires_at) {
                app.dismiss_toast();
            } else {
                const ImGuiViewport* vp = ImGui::GetMainViewport();
                const float pad = 24.0f;
                const ImVec2 pos(vp->WorkPos.x + vp->WorkSize.x - pad,
                                 vp->WorkPos.y + vp->WorkSize.y - pad);

                ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(1.0f, 1.0f));
                ImGui::SetNextWindowBgAlpha(0.95f);

                ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 12.0f));

                const bool is_err = toast.level == glt::log::Level::Error;
                const bool is_warn = toast.level == glt::log::Level::Warning;
                const ImVec4 bg_col = is_err ? ImVec4(0.16f, 0.06f, 0.09f, 0.97f)
                                      : is_warn ? ImVec4(0.15f, 0.11f, 0.05f, 0.97f)
                                                : ImVec4(0.06f, 0.10f, 0.17f, 0.97f);
                const ImVec4 border_col = is_err ? glt::ui::theme::vec(glt::ui::theme::kError)
                                          : is_warn ? glt::ui::theme::vec(glt::ui::theme::kWarn)
                                                    : glt::ui::theme::vec(glt::ui::theme::kAccent);

                ImGui::PushStyleColor(ImGuiCol_WindowBg, bg_col);
                ImGui::PushStyleColor(ImGuiCol_Border, border_col);

                if (ImGui::Begin("##toast_overlay", nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                     ImGuiWindowFlags_NoSavedSettings |
                                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
                    const char* icon = (toast.level == glt::log::Level::Error) ? "\xE2\x9C\x97" :
                                       (toast.level == glt::log::Level::Warning) ? "\xE2\x9A\xA0" :
                                       "\xE2\x9C\x93";
                    ImGui::TextColored(border_col, "%s", icon);
                    ImGui::SameLine(0, 8.0f);
                    ImGui::TextUnformatted(toast.message.c_str());
                    ImGui::SameLine(0, 14.0f);
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
                    if (ImGui::SmallButton("\xC3\x97")) {
                        app.dismiss_toast();
                    }
                    ImGui::PopStyleColor();
                    ImGui::End();
                }

                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(3);
            }
        }
    }

    } // !intro_blocking

    // Startup intro is painted on the host window's foreground drawlist so it
    // always covers the whole client area, then fades into the UI.
    if (intro_state.active) {
        glt::ui::intro::draw_overlay(app, intro_state);
    }

    // First-run spotlight guide: dim everything except the highlighted widget.
    if (guide_state.active && !intro_state.active) {
        // Capture clicks on the dimmed area so they cannot reach controls below.
        if (!app.has_pending_prompt()) {
            ImGui::SetCursorScreenPos(ImGui::GetWindowPos());
            ImGui::InvisibleButton("##guide_blocker", ImGui::GetWindowSize());
        }
        glt::ui::guide::draw(app, guide_state);
    }

    ImGui::End();
    ImGui::PopStyleVar(2);

    ImGui::Render();
}

} // namespace

// ── Single-instance guard ────────────────────────────────────────────────────

// Named mutex guarding "the tuner is already running".
//
// WHY THIS MATTERS
// ----------------
// Every instance of this app:
//   * starts a drift-monitor thread polling Configs.db every 30 s
//   * opens its own SQLite connection to the same Configs.db
//   * holds the rebuilt output binary open on disk, so an incremental build
//     fails with a bare LNK1104 that gives no hint what is actually wrong
//
// A double-click from a user who thinks the first click did nothing is all it
// takes. With two instances the drift threads interleave, and a rebuild cannot
// replace the binary it is running from.
//
// `Global\` (rather than `Local\`) so the guard also covers a second elevation
// from a different session, and because this process is elevated anyway.
constexpr wchar_t kSingleInstanceMutex[] = L"Global\\GameLoopTunerSingleInstance";

// Returns true when the caller should give up — i.e. when another instance
// already held the mutex AND was located. The mutex is released before return
// only in that case; on success the caller holds it for the process lifetime.
[[nodiscard]] bool another_instance_is_running(HINSTANCE inst) {
    HANDLE mutex = ::CreateMutexW(nullptr, TRUE, kSingleInstanceMutex);
    const bool existed = ::GetLastError() == ERROR_ALREADY_EXISTS;

    if (!existed) {
        // This process now owns the mutex. Leaving the handle open for the
        // lifetime of the process is what keeps the name reserved, so it is
        // intentionally never closed.
        return false;
    }

    ::CloseHandle(mutex);

    const HWND peer = ::FindWindowW(kWindowClass, nullptr);
    if (peer) {
        // A minimise to the tray is the common case for "I don't see it".
        if (::IsIconic(peer)) ::ShowWindow(peer, SW_RESTORE);
        ::ShowWindow(peer, SW_SHOW);

        // SetForegroundWindow is normally blocked by the foreground lock, but
        // both processes are elevated with the same token here, so it works.
        // Where it is blocked, FlashWindow gives the taskbar a visible cue.
        if (!::SetForegroundWindow(peer)) {
            FLASHWINFO fw{};
            fw.cbSize = sizeof(fw);
            fw.hwnd = peer;
            fw.dwFlags = FLASHW_ALL | FLASHW_TIMERNOFG;
            fw.uCount = 1;
            fw.dwTimeout = 0;
            ::FlashWindowEx(&fw);
        }
    } else {
        // The mutex exists but no window: an instance is mid-startup or a
        // crashed one leaked the name. Report it rather than silently
        // starting a second process that will fight over Configs.db.
        ::MessageBoxW(nullptr,
                      L"GameLoop Tuner is already running.\n\n"
                      L"If you cannot see it, check the task manager for a "
                      L"stale GameLoopTuner.exe.",
                      kWindowTitle, MB_ICONINFORMATION | MB_OK);
    }

    return true;
}

// ── Entry point ──────────────────────────────────────────────────────────────

// ── --update-check console mode ────────────────────────────────────────────

int run_update_check_console() {
    const bool have_console = ::AttachConsole(ATTACH_PARENT_PROCESS) != 0;
    FILE* conout = nullptr;
    if (have_console) {
        // AttachConsole does not give the CRT stdio streams; CONOUT$ does.
        freopen_s(&conout, "CONOUT$", "w", stdout);
        freopen_s(&conout, "CONOUT$", "w", stderr);
    }
    auto report = [&](const char* verdict, const char* detail) {
        if (have_console) {
            std::printf("%s: %s\n", verdict, detail);
        } else {
            ::MessageBoxA(nullptr, detail, verdict, MB_ICONINFORMATION);
        }
    };

    try {
        const glt::update::Release rel = glt::update::fetch_latest();
        const bool newer = glt::update::is_newer(rel.tag, glt::report::kVersion);
        std::printf("latest release : %s\n", rel.tag.c_str());
        std::printf("current build  : v%s\n", glt::report::kVersion);
        std::printf("asset          : %s (%llu bytes)\n", rel.asset_name.c_str(),
                    static_cast<unsigned long long>(rel.asset_size));
        std::printf("sha256         : %s\n", rel.sha256.c_str());
        report(newer ? "RESULT: UPDATE AVAILABLE" : "RESULT: UP TO DATE",
               newer ? "A newer release is published on GitHub."
                     : "This build matches the latest release.");
        return newer ? 2 : 0;
    } catch (const std::exception& e) {
        std::printf("update check FAILED: %s\n", e.what());
        report("RESULT: CHECK FAILED", e.what());
        return 1;
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    // 0. --update-check: a console smoke mode for the updater. It must run
    //    BEFORE the single-instance guard and any UI: the point is to exercise
    //    the real network path (WinHTTP + JSON + digest) from a terminal, and
    //    print a verdict a human (or CI) can read. When the parent has no
    //    console (double-click), the verdict falls back to a MessageBox so it
    //    is never invisible.
    {
        int argc = 0;
        LPWSTR* const argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
        bool update_check_mode = false;
        if (argv) {
            for (int i = 1; i < argc; ++i) {
                if (::lstrcmpiW(argv[i], L"--update-check") == 0) update_check_mode = true;
            }
            ::LocalFree(argv);
        }
        if (update_check_mode) return run_update_check_console();
    }

    // ── CLI (headless) mode ────────────────────────────────────────────────
    // Any agent or script can drive the tuner without a window:
    //   --help                              show this help
    //   --version                           print version
    //   --list-backups                      list existing backups
    //   --create-bundle <path> [--title <t>]  capture all settings to .gltbak
    //   --open-bundle <path>                load and preview a .gltbak
    //   --apply-bundle <path> [--dry-run]
    //       [--no-configs] [--no-smk] [--no-registry]
    {
        int argc = 0;
        LPWSTR* const argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
        if (argv) {
            std::vector<std::wstring> args;
            args.reserve(static_cast<size_t>(argc) - 1);
            for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
            ::LocalFree(argv);

            bool cli_mode = false;
            std::wstring cmd;
            std::wstring bundle_path;
            std::wstring convert_in, convert_template, convert_out;
            std::string title;
            bool dry_run = false;
            bool json_out = false;
            bool apply_configs = true;
            bool apply_smk = true;
            bool apply_registry = true;

            for (size_t i = 0; i < args.size(); ++i) {
                std::wstring_view a = args[i];
                if (a == L"--help" || a == L"-h" || a == L"/?") {
                    cli_mode = true;
                    cmd = L"help";
                } else if (a == L"--version") {
                    cli_mode = true;
                    cmd = L"version";
                } else if (a == L"--list-backups") {
                    cli_mode = true;
                    cmd = L"list-backups";
                } else if (a == L"--diagnose") {
                    cli_mode = true;
                    cmd = L"diagnose";
                } else if (a == L"--create-bundle") {
                    cli_mode = true;
                    cmd = L"create-bundle";
                    if (i + 1 < args.size()) bundle_path = args[++i];
                } else if (a == L"--title") {
                    if (i + 1 < args.size()) title = glt::str::to_utf8(args[++i]);
                } else if (a == L"--open-bundle") {
                    cli_mode = true;
                    cmd = L"open-bundle";
                    if (i + 1 < args.size()) bundle_path = args[++i];
                } else if (a == L"--apply-bundle") {
                    cli_mode = true;
                    cmd = L"apply-bundle";
                    if (i + 1 < args.size()) bundle_path = args[++i];
                } else if (a == L"--convert-keymap") {
                    cli_mode = true;
                    cmd = L"convert-keymap";
                    if (i + 1 < args.size()) convert_in = args[++i];
                    if (i + 1 < args.size()) convert_template = args[++i];
                    if (i + 1 < args.size()) convert_out = args[++i];
                } else if (a == L"--dry-run") {
                    dry_run = true;
                } else if (a == L"--json") {
                    json_out = true;
                } else if (a == L"--no-configs") {
                    apply_configs = false;
                } else if (a == L"--no-smk") {
                    apply_smk = false;
                } else if (a == L"--no-registry") {
                    apply_registry = false;
                }
            }

            if (cli_mode) {
                // The manifest requests elevation, so an elevated child cannot
                // inherit the parent's console across integrity levels.
                // Try attaching to the parent console first; if that fails,
                // allocate our own. Output goes to both the console and a
                // temp file so agents/scripts can capture it either way.
                if (!::AttachConsole(ATTACH_PARENT_PROCESS)) {
                    ::AllocConsole();
                }
                auto hout = ::GetStdHandle(STD_OUTPUT_HANDLE);
                auto herr = ::GetStdHandle(STD_ERROR_HANDLE);
                auto wout = [hout](const std::string& s) {
                    DWORD written;
                    ::WriteFile(hout, s.data(), static_cast<DWORD>(s.size()), &written, nullptr);
                };
                auto werr = [herr](const std::string& s) {
                    DWORD written;
                    ::WriteFile(herr, s.data(), static_cast<DWORD>(s.size()), &written, nullptr);
                };
                auto tee = [&](const std::string& s) {
                    wout(s);
                    // Echo to a temp file so agents/scripts can capture output
                    // reliably regardless of console/redirection quirks.
                    std::wstring tf = glt::paths::temp_dir() + L"gameloop-tuner";
                    if (::CreateDirectoryW(tf.c_str(), nullptr) || ::GetLastError() == ERROR_ALREADY_EXISTS) {
                        tf += L"\\cli-output.txt";
                        FILE* f;
                        if (::fopen_s(&f, glt::str::to_utf8(tf).c_str(), "a") == 0) {
                            std::fputs(s.c_str(), f);
                            std::fclose(f);
                        }
                    }
                };

                // ── --diagnose: read-only snapshot of everything the tool
                //    discovers. For validating an install, for bug reports, and
                //    for agents driving the tuner headlessly. Never writes to
                //    GameLoop, so it is safe while the game is running.
                if (cmd == L"diagnose") {
                    // Machine-readable form for the Node/UI frontend. The
                    // human-readable text below is kept for terminals and CI.
                    if (json_out) {
                        using json = nlohmann::json;
                        json j;
                        j["version"] = glt::report::kVersion;

                        auto& jp = j["paths"];
                        auto put = [](json& node, const char* key, const std::wstring& v) {
                            node[key] = v.empty() ? json(nullptr) : json(glt::str::to_utf8(v));
                        };
                        put(jp, "install_root", glt::paths::install_root());
                        put(jp, "version_dir", glt::paths::app_version_dir());
                        put(jp, "adb", glt::paths::adb_exe());
                        put(jp, "ano_tmp", glt::paths::ano_tmp_dir());
                        put(jp, "ano_tmp_quarantine", glt::paths::ano_tmp_quarantine_dir());
                        put(jp, "configs_db", glt::paths::appdata_db());
                        put(jp, "smk_conf", glt::paths::smk_conf());
                        put(jp, "temp_dir", glt::paths::temp_dir());

                        {
                            const auto pf = glt::preflight::run();
                            auto& jpf = j["preflight"];
                            jpf["overall"] = pf.overall == glt::preflight::Status::Ok
                                                 ? "ok"
                                                 : (pf.overall == glt::preflight::Status::Warn
                                                        ? "warn"
                                                        : "fail");
                            jpf["summary"] = pf.summary_line();
                            jpf["checks"] = json::array();
                            for (const auto& c : pf.checks) {
                                jpf["checks"].push_back(
                                    {{"name", c.name},
                                     {"status", c.status == glt::preflight::Status::Ok
                                                    ? "ok"
                                                    : (c.status == glt::preflight::Status::Warn
                                                           ? "warn"
                                                           : "fail")},
                                     {"detail", c.detail}});
                            }
                        }

                        auto& jk = j["keymap"];
                        const std::wstring diag_db = glt::paths::appdata_db();
                        // Tex ids the engine's jump table can fire on. Filled
                        // below; the smk.conf block intersects it with the file.
                        std::vector<int> diag_jump_tex;
                        if (diag_db.empty()) {
                            jk["error"] = "Configs.db not found";
                        } else {
                            try {
                                glt::db::Connection con(diag_db, 5000);
                                const auto dr = glt::keymaps::drift_report(con, glt::paths::kPkg);
                                jk["lastmodeid"] =
                                    dr.lastmodeid ? json(*dr.lastmodeid) : json(nullptr);
                                jk["recentlyused"] =
                                    dr.recentlyused ? json(*dr.recentlyused) : json(nullptr);
                                jk["solutions"] = json::array();
                                for (const auto& s :
                                     glt::keymaps::solutions(con, glt::paths::kPkg)) {
                                    jk["solutions"].push_back({{"mode", s.mode},
                                                               {"solution", s.sol},
                                                               {"name", s.name},
                                                               {"rules", s.rule_count}});
                                }
                                jk["jump_mode_ids"] =
                                    glt::keymaps::jump_tags(con, glt::paths::kPkg);
                                // "" = every mode: the report should name every
                                // template the engine can jump on, not only the
                                // ones that leave the current mode.
                                diag_jump_tex =
                                    glt::keymaps::jump_tex_ids(con, glt::paths::kPkg, "");
                                jk["jump_tex_ids"] = diag_jump_tex;
                                // Engine-side guard triggers (the ones the
                                // keymap-lock script installs are named
                                // _cache_upd/_cache_ins/_cache_del).
                                jk["guard_triggers"] = json::array();
                                for (const auto& r : con.query(
                                         "SELECT name FROM sqlite_master WHERE type='trigger' "
                                         "ORDER BY name")) {
                                    if (!r.at(0).is_null()) {
                                        jk["guard_triggers"].push_back(r.at(0).as_text());
                                    }
                                }
                                jk["clarity"] =
                                    glt::perf::current_clarity(con, glt::paths::kPkg);
                                jk["local_user_config"] =
                                    glt::perf::local_user_config_raw(con, glt::paths::kPkg);
                                jk["host_config"] =
                                    glt::perf::host_config_raw(con, glt::paths::kPkg);
                            } catch (const std::exception& e) {
                                jk["error"] = e.what();
                            }
                        }

                        {
                            const auto a = glt::reg::perf_allocation();
                            auto num = [](const glt::reg::RegValue& v) {
                                return v ? json(*v) : json(nullptr);
                            };
                            auto& jr = j["registry"];
                            jr["cpu_cores"] = num(a.cpu_cores);
                            jr["memory_gb"] = num(a.memory_gb);
                            jr["performance_mode"] = num(a.performance_mode);
                            jr["render_mode"] = num(a.render_mode);
                            jr["render_mode_label"] =
                                glt::str::to_utf8(glt::reg::render_mode_label(a.render_mode));
                            jr["render_user_type"] = num(a.render_user_type);
                        }

                        // Host shape + the evidence-backed VM allocation. The
                        // Node UI has no Windows APIs, so the engine reports
                        // them instead of the frontend guessing.
                        {
                            const auto h = glt::procs::host_resources();
                            const auto rec = glt::perf::recommend_vm(
                                h.physical_cores, h.cores, h.mem_gb);
                            auto& jh = j["host"];
                            jh["logical_cores"] = h.cores;
                            jh["physical_cores"] = h.physical_cores;
                            jh["memory_gb"] = h.mem_gb;
                            auto& jv = j["vm_recommendation"];
                            jv["cores"] = rec.cores;
                            jv["memory_gb"] = rec.mem_gb;
                            jv["max_cores"] = rec.max_cores;
                            jv["max_memory_gb"] = rec.max_mem_gb;
                            jv["reason"] = rec.reason;
                        }

                        {
                            auto& jb = j["backups"];
                            jb["entries"] = json::array();
                            for (const auto& b : glt::backups::list_backups(diag_db)) {
                                jb["entries"].push_back(
                                    {{"filename", glt::str::to_utf8(b.filename)},
                                     {"kind", b.kind},
                                     {"bytes", b.bytes},
                                     {"path", glt::str::to_utf8(b.path)}});
                            }
                            jb["count"] = jb["entries"].size();
                        }

                        {
                            auto& js = j["smk_file"];
                            const std::wstring smk = glt::paths::smk_conf();
                            js["found"] = !smk.empty();
                            if (!smk.empty()) {
                                js["path"] = glt::str::to_utf8(smk);
                                js["readonly"] = glt::str::is_readonly(smk);
                                std::string text;
                                if (glt::str::read_file(smk, text)) {
                                    const auto ids = glt::keymaps::tex_ids_in_text(text);
                                    js["template_count"] = ids.size();
                                    // Dynamic list from the engine's own jump
                                    // table. A GameLoop update that renumbers
                                    // the triggers is followed automatically;
                                    // the old hardcoded list went stale when
                                    // modes became 13/2220/2221.
                                    auto jump = diag_jump_tex;
                                    if (jump.empty()) {
                                        // Pre-ModeID builds: the historically
                                        // known trigger ids.
                                        jump = {10004, 10046, 30004, 30046};
                                    }
                                    js["jump_tex_ids"] = jump;
                                    js["jump_related_present"] = json::array();
                                    for (const int id : jump) {
                                        if (std::find(ids.begin(), ids.end(), id) != ids.end()) {
                                            js["jump_related_present"].push_back(id);
                                        }
                                    }
                                } else {
                                    js["error"] = "unreadable";
                                }
                            }
                        }

                        tee(j.dump(2) + "\n");
                        ::FreeConsole();
                        return 0;
                    }

                    auto out = [&](const std::string& s) { tee(s + "\n"); };
                    auto path_line = [&](const char* label, const std::wstring& v) {
                        out(std::string("  ") + label + ": " +
                            (v.empty() ? std::string("NOT FOUND") : glt::str::to_utf8(v)));
                    };

                    out(std::string("GameLoop Tuner diagnose v") + glt::report::kVersion);
                    out("");
                    out("[paths]");
                    path_line("install root", glt::paths::install_root());
                    path_line("version dir", glt::paths::app_version_dir());
                    path_line("adb", glt::paths::adb_exe());
                    path_line("ano_tmp", glt::paths::ano_tmp_dir());
                    path_line("ano_tmp_quarantine", glt::paths::ano_tmp_quarantine_dir());
                    path_line("Configs.db", glt::paths::appdata_db());
                    path_line("smk.conf", glt::paths::smk_conf());
                    path_line("temp dir", glt::paths::temp_dir());

                    out("");
                    out("[preflight]");
                    {
                        const auto pf = glt::preflight::run();
                        const char* overall = pf.overall == glt::preflight::Status::Ok
                                                  ? "OK"
                                                  : (pf.overall == glt::preflight::Status::Warn
                                                         ? "WARN"
                                                         : "FAIL");
                        out(std::string("  overall: ") + overall + " (" +
                            pf.summary_line() + ")");
                        for (const auto& c : pf.checks) {
                            const char* st = c.status == glt::preflight::Status::Ok
                                                 ? "ok"
                                                 : (c.status == glt::preflight::Status::Warn
                                                        ? "warn"
                                                        : "fail");
                            out(std::string("  ") + st + " " + c.name +
                                (c.detail.empty() ? "" : ": " + c.detail));
                        }
                    }

                    const std::wstring diag_db = glt::paths::appdata_db();
                    out("");
                    out("[keymap]");
                    if (diag_db.empty()) {
                        out("  Configs.db not found");
                    } else {
                        try {
                            glt::db::Connection con(diag_db, 5000);
                            const auto dr = glt::keymaps::drift_report(con, glt::paths::kPkg);
                            out("  lastmodeid: " + dr.lastmodeid.value_or("?"));
                            out("  recentlyused: " + dr.recentlyused.value_or("?"));
                            for (const auto& s :
                                 glt::keymaps::solutions(con, glt::paths::kPkg)) {
                                out("  mode " + s.mode + " sol " + s.sol + " '" + s.name +
                                    "' rules=" + std::to_string(s.rule_count));
                            }
                            const auto jumps =
                                glt::keymaps::jump_tags(con, glt::paths::kPkg);
                            out("  jump ModeIDs (" + std::to_string(jumps.size()) + "):");
                            for (const auto& j : jumps) out("    " + j);
                            out("  clarity: " +
                                std::to_string(
                                    glt::perf::current_clarity(con, glt::paths::kPkg)));
                            out("  local_user_config: " +
                                glt::perf::local_user_config_raw(con, glt::paths::kPkg));
                            out("  host_config: " +
                                glt::perf::host_config_raw(con, glt::paths::kPkg));
                        } catch (const std::exception& e) {
                            out(std::string("  db error: ") + e.what());
                        }
                    }

                    out("");
                    out("[registry]");
                    {
                        const auto a = glt::reg::perf_allocation();
                        auto num = [](const glt::reg::RegValue& v) {
                            return v ? std::to_string(*v) : std::string("unset");
                        };
                        out("  PerformanceCpuCoreNum: " + num(a.cpu_cores));
                        out("  PerformanceMemoryGb : " + num(a.memory_gb));
                        out("  PerformanceMode     : " + num(a.performance_mode));
                        out("  RenderMode          : " + num(a.render_mode) + " (" +
                            glt::str::to_utf8(glt::reg::render_mode_label(a.render_mode)) + ")");
                        out("  RenderUserType      : " + num(a.render_user_type));
                    }

                    out("");
                    out("[backups]");
                    {
                        const auto list = glt::backups::list_backups(diag_db);
                        out("  " + std::to_string(list.size()) + " backup(s)");
                        for (const auto& b : list) {
                            out("  " + glt::str::to_utf8(b.filename) + " (" + b.kind +
                                ", " + std::to_string(b.bytes) + " B)");
                        }
                    }

                    out("");
                    out("[smk.conf file]");
                    {
                        const std::wstring smk = glt::paths::smk_conf();
                        if (smk.empty()) {
                            out("  not found");
                        } else {
                            std::string text;
                            if (glt::str::read_file(smk, text)) {
                                const auto ids = glt::keymaps::tex_ids_in_text(text);
                                out("  " + std::to_string(ids.size()) +
                                    " Tex templates, readonly=" +
                                    (glt::str::is_readonly(smk) ? "yes" : "no"));
                                std::string present;
                                for (const int id : {10004, 10012, 10020, 10022, 10046, 30004,
                                                     30046}) {
                                    if (std::find(ids.begin(), ids.end(), id) != ids.end()) {
                                        if (!present.empty()) present += ",";
                                        present += std::to_string(id);
                                    }
                                }
                                out("  jump-related present: " +
                                    (present.empty() ? std::string("none") : present));
                            } else {
                                out("  unreadable");
                            }
                        }
                    }

                    ::FreeConsole();
                    return 0;
                }

                // ── --convert-keymap: pure file conversion, no App needed.
                if (cmd == L"convert-keymap") {
                    int code = 0;
                    if (convert_in.empty() || convert_template.empty() ||
                        convert_out.empty()) {
                        werr("FAILED: --convert-keymap requires <hub.txt> <template.txt> "
                             "<out.txt>\n");
                        code = 1;
                    } else {
                        std::string hub, tpl;
                        if (!glt::str::read_file(convert_in, hub) ||
                            !glt::str::read_file(convert_template, tpl)) {
                            werr("FAILED: could not read the input files\n");
                            code = 1;
                        } else if (auto converted =
                                       glt::keymaps::convert_hub_export(hub, tpl)) {
                            if (glt::str::write_file(convert_out, *converted)) {
                                tee("OK: wrote " + glt::str::to_utf8(convert_out) + " (" +
                                    std::to_string(converted->size()) + " bytes)\n");
                            } else {
                                werr("FAILED: could not write the output file\n");
                                code = 1;
                            }
                        } else {
                            werr("FAILED: no <KeyMapSolution> found in the input or "
                                 "template\n");
                            code = 1;
                        }
                    }
                    ::FreeConsole();
                    return code;
                }

                glt::ui::App app;
                app.startup();
                int exit_code = 0;
                if (cmd == L"help") {
                    tee("GameLoop Tuner CLI (v1.2.0.beta)\nUsage:\n");
                    tee("  --help                              show this help\n");
                    tee("  --version                           print version\n");
                    tee("  --list-backups                      list existing backups\n");
                    tee("  --diagnose                          read-only install snapshot\n");
                    tee("      --json                          machine-readable output\n");
                    tee("  --create-bundle <path> [--title <t>]  capture all settings to .gltbak\n");
                    tee("  --open-bundle <path>                load and preview a .gltbak\n");
                    tee("  --apply-bundle <path> [--dry-run]\n");
                    tee("      [--no-configs] [--no-smk] [--no-registry]\n");
                    tee("  --convert-keymap <hub.txt> <template.txt> <out.txt>\n");
                    tee("                                      convert a Hub keymap export to this build's format\n");
                } else if (cmd == L"version") {
                    tee(std::string(glt::report::kVersion) + "\n");
                } else if (cmd == L"list-backups") {
                    tee(app.list_backups_sync());
                } else if (cmd == L"create-bundle") {
                    if (bundle_path.empty()) {
                        werr("FAILED: --create-bundle requires a path\n");
                        exit_code = 1;
                    } else {
                        tee(app.create_bundle_sync(bundle_path, title) + "\n");
                    }
                } else if (cmd == L"open-bundle") {
                    if (bundle_path.empty()) {
                        werr("FAILED: --open-bundle requires a path\n");
                        exit_code = 1;
                    } else if (!app.open_bundle(bundle_path)) {
                        werr("FAILED: could not open bundle\n");
                        exit_code = 1;
                    } else {
                        const auto& b = *app.current_bundle();
                        const auto& diffs = app.bundle_diffs();
                        std::size_t changed = 0, matches = 0, missing = 0;
                        for (const auto& d : diffs) {
                            if (d.matches) ++matches;
                            else if (d.live_value == "<missing on this system>" ||
                                     d.live_value == "<not found>" ||
                                     d.live_value == "<unreadable>")
                                ++missing;
                            else
                                ++changed;
                        }
                        std::ostringstream out;
                        out << "OK: bundle opened\n"
                            << "  title: " << b.title << "\n"
                            << "  created: " << b.created << "\n"
                            << "  source: " << b.source_system.hostname
                            << " / GameLoop " << b.source_system.gameloop_version
                            << " / CODM " << b.source_system.codm_version << "\n"
                            << "  sections: configs_db=" << b.configs_db.size()
                            << ", smk_conf=" << (b.smk_conf.empty() ? 0 : 1)
                            << ", registry=" << b.registry.size() << "\n"
                            << "  diff: " << diffs.size() << " fields ("
                            << matches << " match, " << changed
                            << " will change, " << missing << " missing)\n";
                        tee(out.str());
                    }
                } else if (cmd == L"apply-bundle") {
                    if (bundle_path.empty()) {
                        werr("FAILED: --apply-bundle requires a path\n");
                        exit_code = 1;
                    } else if (!app.open_bundle(bundle_path)) {
                        werr("FAILED: could not open bundle\n");
                        exit_code = 1;
                    } else {
                        app.set_apply_configs_db(apply_configs);
                        app.set_apply_smk_conf(apply_smk);
                        app.set_apply_registry(apply_registry);
                        tee(app.apply_bundle_sync(dry_run) + "\n");
                    }
                }
                app.shutdown();
                ::FreeConsole();
                return exit_code;
            }
        }
    }

    // A portable self-replace parks the previous binary as <exe>.old; this is
    // the one moment it is guaranteed deletable. Best-effort, silent.
    glt::update::cleanup_previous_update();

    // 1. DPI awareness before any window exists. The manifest also declares
    //    PerMonitorV2; this explicit call is what makes it work when the
    //    manifest is stripped from the build.
    ImGui_ImplWin32_EnableDpiAwareness();

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    ::InitCommonControlsEx(&icc);

    // 2. Single instance, BEFORE the App is constructed — startup() launches
    //    the drift thread, so a second instance would double the polling load.
    if (another_instance_is_running(inst)) return 0;

    // Settings and language must be loaded BEFORE window fonts/theme and intro.
    glt::settings::load();
    const glt::settings::UserSettings boot_cfg = glt::settings::get();
    (void)glt::i18n::init();

    glt::ui::App app;
    g_app = &app;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClass;
    // IDI_ICON1 is embedded from mythic.ico by cmake/glt_resources.rc.
    wc.hIcon = ::LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = wc.hIcon;
    if (!::RegisterClassExW(&wc)) {
        ::MessageBoxW(nullptr, L"Could not register the window class.", kWindowTitle,
                      MB_ICONERROR);
        return 1;
    }

    RECT work_area{};
    if (!::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_area, 0)) {
        work_area = {0, 0, 1280, 1024};
    }
    const int avail_w = static_cast<int>(work_area.right - work_area.left);
    const int avail_h = static_cast<int>(work_area.bottom - work_area.top);
    int win_w = (std::min)(kDefaultWidth, (std::max)(800, avail_w - 48));
    int win_h = (std::min)(kDefaultHeight, (std::max)(560, avail_h - 48));


    RECT wr{0, 0, win_w, win_h};
    ::AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    const int outer_w = wr.right - wr.left;
    const int outer_h = wr.bottom - wr.top;
    const int pos_x = work_area.left + (std::max)(0, (avail_w - outer_w) / 2);
    const int pos_y = work_area.top + (std::max)(0, (avail_h - outer_h) / 2);

    g_host.hwnd = ::CreateWindowW(kWindowClass, kWindowTitle, WS_OVERLAPPEDWINDOW,
                                  pos_x, pos_y, outer_w, outer_h,
                                  nullptr, nullptr, inst, nullptr);
    if (!g_host.hwnd) {
        ::MessageBoxW(nullptr, L"Could not create the main window.", kWindowTitle,
                      MB_ICONERROR);
        app.shutdown();
        return 1;
    }

    // Windows 11 / 10 Immersive Dark Mode for window frame and titlebar
    BOOL use_dark_mode = TRUE;
    ::DwmSetWindowAttribute(g_host.hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &use_dark_mode, sizeof(use_dark_mode));

    // Windows 11 Rounded corners preference (DWMWCP_ROUND = 2)
    DWORD corner_pref = 2;
    ::DwmSetWindowAttribute(g_host.hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner_pref, sizeof(corner_pref));

    g_host.last_input = ::GetTickCount64();

    if (!g_host.create_device_d3d(g_host.hwnd)) {
        ::MessageBoxW(nullptr,
                      L"Could not create a DirectX 11 device.\n\nThe tuner needs a "
                      L"D3D11-capable display driver. Updating the GPU driver usually "
                      L"fixes this.",
                      kWindowTitle, MB_ICONERROR);
        g_host.cleanup_device_d3d();
        ::DestroyWindow(g_host.hwnd);
        app.shutdown();
        return 1;
    }

    // Per-monitor DPI can differ from the system one on a multi-monitor desk.
    g_host.dpi = ::GetDpiForWindow(g_host.hwnd);
    if (g_host.dpi == 0) g_host.dpi = 96;

    ::ShowWindow(g_host.hwnd, SW_SHOWDEFAULT);
    ::UpdateWindow(g_host.hwnd);
    ::SetForegroundWindow(g_host.hwnd);

    // 2. ImGui.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // no gameloop_tuner.ini next to the exe
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.LogFilename = nullptr;

    ImGui::StyleColorsDark();
    glt::ui::theme::set_accent(boot_cfg.accent);
    ImGui::GetStyle().ScaleAllSizes(static_cast<float>(g_host.dpi) / 96.0f);

    ImGui_ImplWin32_Init(g_host.hwnd);
    ImGui_ImplDX11_Init(g_host.device, g_host.context);
    glt::ui::icon::init(g_host.device); // real app icon (IDI_ICON1) as a texture

    // 3. Start background initialisation and the intro.
    //    The window is already visible; startup runs in parallel workers.
    app.startup_gui_async();
    const float intro_t0 = std::chrono::duration<float>(
                               std::chrono::steady_clock::now().time_since_epoch()).count();
    glt::ui::intro::State intro_state;
    if (boot_cfg.show_intro) {
        intro_state.begin(intro_t0, 2.85f);
    }
    glt::ui::guide::State guide_state;

    ULONGLONG next_frame_ms = 0;
    bool quit = false;
    while (!quit && g_host.running && !app.exit_requested()) {
        MSG msg;
        while (::PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) quit = true;
        }
        if (quit) break;

        if (::IsIconic(g_host.hwnd)) {
            g_host.was_minimised = true;
            ::Sleep(150);
            next_frame_ms = 0;
            continue;
        }
        if (g_host.was_minimised) {
            g_host.was_minimised = false;
            g_host.resize_from_client();
        }

        // Settings -> "Play Intro" triggers a live replay on the render thread.
        if (app.consume_intro_replay()) {
            const float now_s = std::chrono::duration<float>(
                                    std::chrono::steady_clock::now().time_since_epoch()).count();
            intro_state.begin(now_s, 2.4f);
        }

        const ULONGLONG now_ms = ::GetTickCount64();
        const bool active_motion = intro_state.active || app.busy() ||
                                   app.has_pending_prompt() || app.current_toast().active;
        if (now_ms < next_frame_ms && !g_host.resized && !active_motion) {
            ::Sleep(8);
            continue;
        }

        const int scale = static_cast<int>(static_cast<float>(g_host.dpi) * 100.0f / 96.0f);
        if (glt::ui::fonts::rebuild(scale) != glt::ui::fonts::Rebuild::Unchanged) {
            ImGui_ImplDX11_InvalidateDeviceObjects();
            ImGui_ImplDX11_CreateDeviceObjects();
            for (const auto& note : glt::ui::fonts::diagnostics()) {
                app.log(note, glt::log::Level::Warning);
            }
        }

        if (!intro_state.active && !app.has_pending_prompt() &&
            ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
            app.refresh_dashboard();
            app.refresh_host();
        }

        glt::ui::guide::maybe_start(app, intro_state.active);
        if (!intro_state.active && !guide_state.active) {
            app.maybe_auto_update(); // check on launch and install verified updates
        }
        render_frame(app, intro_state, guide_state);

        if (!g_host.device || !g_host.swap_chain) break;

        const ImVec4 bg = glt::ui::theme::vec(glt::ui::theme::kBgPrimary);
        const float clear[4] = {bg.x, bg.y, bg.z, 1.0f};
        g_host.context->OMSetRenderTargets(1, &g_host.rtv, nullptr);
        g_host.context->ClearRenderTargetView(g_host.rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_host.swap_chain->Present(0, 0); // timer-paced presentation
        g_host.resized = false;

        // Target ~60fps for animation/interaction, ~30fps idle, slower unfocused.
        const bool interacting = ImGui::GetIO().WantCaptureMouse ||
                                 ImGui::IsAnyItemHovered() || ImGui::IsAnyItemActive();
        ULONGLONG interval = 33;
        if (intro_state.active || active_motion || interacting) {
            interval = 16;
        } else if (!g_host.foreground) {
            interval = 160;
        }
        next_frame_ms = now_ms + interval;
    }

    // 4. Teardown, reverse of setup.
    app.shutdown();

    glt::ui::icon::shutdown(); // release the icon SRV while the device is alive
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    g_host.cleanup_device_d3d();
    ::DestroyWindow(g_host.hwnd);
    ::UnregisterClassW(kWindowClass, inst);
    return 0;
}