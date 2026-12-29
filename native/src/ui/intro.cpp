#include "glt/ui/intro.hpp"

#include "glt/core/i18n.hpp"
#include "glt/ui/app.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/icon.hpp"
#include "glt/ui/theme.hpp"

#include <imgui.h>

#include <array>
#include <chrono>
#include <cmath>
#include <vector>

namespace glt::ui::intro {

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

float ease_out_cubic(float t) {
    t = clamp01(t);
    const float u = 1.0f - t;
    return 1.0f - u * u * u;
}

float ease_in_out_cubic(float t) {
    t = clamp01(t);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f;
}

float smoothstep(float edge0, float edge1, float x) {
    if (edge1 <= edge0) return x >= edge1 ? 1.0f : 0.0f;
    const float t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

void State::begin(float now_seconds, float hold_s) {
    active = true;
    fading = false;
    started_at = now_seconds;
    fade_start = 0.0f;
    last_tick = now_seconds;
    progress = 0.0f;
    min_hold_s = hold_s;
    max_hold_s = 6.5f;
    fade_duration = 0.6f;
}

void State::request_skip(float now_seconds) {
    if (!active || fading) return;
    fading = true;
    fade_start = now_seconds;
}

float State::update(bool startup_ready, float now_seconds) {
    if (!active) return 0.0f;

    const float dt = clamp01(now_seconds - last_tick); // clamped to <=1s spikes
    last_tick = now_seconds;
    const float elapsed = std::max(0.0f, now_seconds - started_at);

    if (!fading && ((startup_ready && elapsed >= min_hold_s) || elapsed >= max_hold_s)) {
        fading = true;
        fade_start = now_seconds;
    }

    // Smooth progress toward target (time-driven until 88%, 100% when ready).
    const float time_frac = clamp01(elapsed / (min_hold_s > 0.1f ? min_hold_s : 2.85f));
    const float target = startup_ready ? 1.0f : time_frac * 0.88f;
    const float blend = clamp01((dt <= 1.0f ? dt : 0.016f) * 8.0f);
    progress += (target - progress) * blend;
    if (progress > target) progress = target;

    if (fading) {
        const float u = fade_duration > 0.01f ? clamp01((now_seconds - fade_start) / fade_duration)
                                             : 1.0f;
        const float alpha = 1.0f - ease_in_out_cubic(u);
        if (u >= 1.0f || alpha <= 0.002f) {
            active = false;
            return 0.0f;
        }
        return alpha;
    }
    return 1.0f;
}

namespace {

float mono_now() {
    return std::chrono::duration<float>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

ImU32 col32(theme::Rgb c, float alpha_mul) {
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(c.r, c.g, c.b, c.a * clamp01(alpha_mul)));
}

void draw_text_centered(ImDrawList* dl, ImFont* font, const ImVec2& center, const char* text,
                        ImU32 color) {
    if (!font || !text) return;
    const ImVec2 sz = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, text);
    dl->AddText(font, font->FontSize, ImVec2(center.x - sz.x * 0.5f, center.y - sz.y * 0.5f),
                color, text);
}

void draw_poly_progress(ImDrawList* dl, const std::array<ImVec2, 6>& pts, float fraction,
                        ImU32 col_main, ImU32 col_glow, float thickness) {
    if (fraction <= 0.001f) return;
    float lengths[6]{};
    float total = 0.0f;
    for (int i = 0; i < 6; ++i) {
        const ImVec2 d(pts[(i + 1) % 6].x - pts[i].x, pts[(i + 1) % 6].y - pts[i].y);
        lengths[i] = std::sqrt(d.x * d.x + d.y * d.y);
        total += lengths[i];
    }
    float budget = total * clamp01(fraction);
    for (int i = 0; i < 6 && budget > 0.0f; ++i) {
        const float seg = std::min(budget, lengths[i]);
        const float f = lengths[i] > 0.0f ? seg / lengths[i] : 0.0f;
        const ImVec2 p0 = pts[i];
        const ImVec2 p1(pts[i].x + (pts[(i + 1) % 6].x - pts[i].x) * f,
                        pts[i].y + (pts[(i + 1) % 6].y - pts[i].y) * f);
        dl->AddLine(p0, p1, col_glow, thickness + 6.0f);
        dl->AddLine(p0, p1, col_main, thickness);
        budget -= seg;
    }
}

void draw_glow(ImDrawList* dl, const ImVec2& center, float radius, theme::Rgb tint,
               float strength) {
    for (int i = 24; i >= 1; --i) {
        const float r = radius * (static_cast<float>(i) / 24.0f);
        const float falloff = 1.0f - (static_cast<float>(i - 1) / 24.0f);
        const float a = strength * falloff * falloff * 0.085f;
        dl->AddCircleFilled(center, r, col32(tint, a), 48);
    }
}

} // namespace

void draw_overlay(App& app, State& state) {
    if (!state.active) return;

    const float now = mono_now();
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        state.request_skip(now);
    }

    const float alpha = state.update(app.startup_finished(), now);
    if (!state.active || alpha <= 0.0f) return;

    const float elapsed = std::max(0.0f, now - state.started_at);

    // Drawn directly on the host window's foreground drawlist: a separate
    // top-level ImGui window would sit UNDER the focused host window.
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 origin = vp->WorkPos;
    const ImVec2 size = vp->WorkSize;
    const ImVec2 center(origin.x + size.x * 0.5f, origin.y + size.y * 0.50f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

        dl->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);

        // Solid background that fades smoothly over the underlying UI.
        dl->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y),
                          IM_COL32(11, 13, 20, static_cast<int>(alpha * 255.0f)));

        // Accent glow + subtle cool rim glow.
        const float pulse = 0.92f + 0.08f * std::sin(elapsed * 2.4f);
        draw_glow(dl, ImVec2(center.x, center.y - 40.0f), 340.0f * pulse,
                  theme::kAccent, alpha * (0.9f * ease_out_cubic(elapsed / 1.2f)));
        draw_glow(dl, ImVec2(origin.x + size.x * 0.18f, origin.y + size.y * 0.15f),
                  260.0f, theme::kInfo, alpha * 0.35f);

        // Subtle drifting technical grid.
        const float grid = 56.0f;
        const float drift = std::fmod(elapsed * 10.0f, grid);
        const ImU32 grid_col = IM_COL32(255, 255, 255, static_cast<int>(alpha * 9.0f));
        for (float x = origin.x; x <= origin.x + size.x; x += grid) {
            dl->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + size.y), grid_col, 1.0f);
        }
        for (float y = origin.y - grid; y <= origin.y + size.y + grid; y += grid) {
            const float yy = y - drift;
            dl->AddLine(ImVec2(origin.x, yy), ImVec2(origin.x + size.x, yy), grid_col, 1.0f);
        }

        // Floating light motes.
        for (int i = 0; i < 28; ++i) {
            const float fi = static_cast<float>(i);
            const float px = origin.x + size.x * std::fmod(0.13f * (fi * 7.31f + 0.37f), 1.0f);
            const float phase = std::fmod(0.11f * (fi * 3.77f + 0.21f) +
                                              elapsed * (0.05f + 0.003f * fi), 1.0f);
            const float py = origin.y + size.y * (1.0f - phase);
            const float r = 1.2f + 1.4f * std::fmod(fi * 0.37f, 1.0f);
            const float twinkle = 0.4f + 0.6f * std::sin(elapsed * 2.0f + fi);
            dl->AddCircleFilled(ImVec2(px, py), r,
                                col32(theme::kAccent, alpha * 0.35f * twinkle), 12);
        }

        // Corner HUD brackets.
        const float m = 28.0f, len = 26.0f;
        const ImU32 mark_col = col32(theme::kAccent, alpha * 0.45f);
        dl->AddLine(ImVec2(origin.x + m, origin.y + m), ImVec2(origin.x + m + len, origin.y + m), mark_col, 2.0f);
        dl->AddLine(ImVec2(origin.x + m, origin.y + m), ImVec2(origin.x + m, origin.y + m + len), mark_col, 2.0f);
        dl->AddLine(ImVec2(origin.x + size.x - m, origin.y + size.y - m),
                    ImVec2(origin.x + size.x - m - len, origin.y + size.y - m), mark_col, 2.0f);
        dl->AddLine(ImVec2(origin.x + size.x - m, origin.y + size.y - m),
                    ImVec2(origin.x + size.x - m, origin.y + size.y - m - len), mark_col, 2.0f);

        // ── Emblem: mythic diamond mark (matches mythic.png) ───────────────
        const ImVec2 emblem_c(center.x, center.y - 74.0f);
        const float intro_in = ease_out_cubic(elapsed / 0.85f);

        // Rotating tick ring + sweeping bright arc
        const float ring_r = 82.0f;
        for (int i = 0; i < 60; ++i) {
            const float ang = (static_cast<float>(i) / 60.0f) * 6.2831853f - 1.5707963f + elapsed * 0.35f;
            const float frac = static_cast<float>(i) / 60.0f;
            const float lit = clamp01((intro_in - frac * 0.7f) * 3.0f);
            if (lit <= 0.01f) continue;
            const bool major = (i % 5 == 0);
            const float r0 = ring_r - (major ? 9.0f : 5.0f);
            const ImVec2 a(emblem_c.x + std::cos(ang) * r0, emblem_c.y + std::sin(ang) * r0);
            const ImVec2 b(emblem_c.x + std::cos(ang) * ring_r, emblem_c.y + std::sin(ang) * ring_r);
            dl->AddLine(a, b, col32(theme::kAccent, alpha * 0.45f * lit), major ? 2.0f : 1.0f);
        }

        if (elapsed > 0.15f) {
            const float head = elapsed * 2.6f;
            for (int k = 0; k < 18; ++k) {
                const float a0 = head - k * 0.045f;
                const float a1 = head - (k + 1) * 0.045f;
                const ImVec2 p0(emblem_c.x + std::cos(a0) * (ring_r + 9.0f),
                                emblem_c.y + std::sin(a0) * (ring_r + 9.0f));
                const ImVec2 p1(emblem_c.x + std::cos(a1) * (ring_r + 9.0f),
                                emblem_c.y + std::sin(a1) * (ring_r + 9.0f));
                const float seg_a = (1.0f - static_cast<float>(k) / 18.0f) * intro_in;
                dl->AddLine(p0, p1, col32(theme::kAccent2, alpha * 0.80f * seg_a), 3.0f);
            }
        }

        // Expanding pulse rings (subtle, alive)
        for (int w = 0; w < 2; ++w) {
            const float cyc = std::fmod(elapsed + static_cast<float>(w) * 0.8f, 1.6f) / 1.6f;
            if (cyc > 0.05f) {
                const float pr = 62.0f + cyc * 52.0f;
                const float pa = (1.0f - cyc) * (1.0f - cyc) * 0.28f * intro_in;
                dl->AddCircle(emblem_c, pr, col32(theme::kAccent, alpha * pa), 64, 2.0f);
            }
        }

        // ── Emblem: the real app icon; code-drawn diamond only as fallback ──
        const float grow = 0.86f + 0.14f * ease_out_cubic(elapsed / 1.0f);
        if (const ImTextureID tex = icon::texture()) {
            const float pop = smoothstep(0.05f, 0.8f, elapsed);
            const float side = 132.0f * grow * (0.80f + 0.20f * pop);
            const ImVec2 p0(emblem_c.x - side * 0.5f, emblem_c.y - side * 0.5f);
            const ImVec2 p1(emblem_c.x + side * 0.5f, emblem_c.y + side * 0.5f);
            const ImU32 tint = IM_COL32(255, 255, 255,
                                        static_cast<int>(alpha * clamp01(pop * 1.5f) * 255.0f));
            dl->AddImage(tex, p0, p1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint);
        } else {
            // Fallback: diamond mark geometry (R = half diagonal)
            const float R = 58.0f;
            const float rr = R * grow;
            const std::array<ImVec2, 4> diamond = {
                ImVec2(emblem_c.x, emblem_c.y - rr), ImVec2(emblem_c.x + rr, emblem_c.y),
                ImVec2(emblem_c.x, emblem_c.y + rr), ImVec2(emblem_c.x - rr, emblem_c.y),
            };
            // Progressive outer diamond draw-on
            const float stroke_frac = ease_out_cubic((elapsed - 0.05f) / 1.0f);
            if (stroke_frac > 0.001f) {
                const float total_len = 4.0f * 1.41421356f * rr;
                float budget = total_len * clamp01(stroke_frac);
                for (int i = 0; i < 4 && budget > 0.0f; ++i) {
                    const ImVec2 a = diamond[i];
                    const ImVec2 b = diamond[(i + 1) % 4];
                    const float seg_len = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
                    const float f = seg_len > 0.0f ? std::min(1.0f, budget / seg_len) : 0.0f;
                    const ImVec2 e(a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f);
                    dl->AddLine(a, e, col32(theme::kAccent, alpha * 0.22f), 12.0f);
                    dl->AddLine(a, e, col32(theme::kAccent, alpha), 5.0f);
                    budget -= seg_len * f;
                }
            }

            // Inner solid diamond (scales/pops in)
            const float inner_t = smoothstep(0.35f, 1.05f, elapsed);
            if (inner_t > 0.01f) {
                const float ri = 24.0f * (0.55f + 0.45f * ease_out_cubic(inner_t));
                const std::array<ImVec2, 4> inner = {
                    ImVec2(emblem_c.x, emblem_c.y - ri), ImVec2(emblem_c.x + ri, emblem_c.y),
                    ImVec2(emblem_c.x, emblem_c.y + ri), ImVec2(emblem_c.x - ri, emblem_c.y),
                };
                dl->AddConvexPolyFilled(inner.data(), 4, col32(theme::kAccent, alpha * inner_t));
                const std::array<ImVec2, 3> facet = {
                    inner[0], inner[3], inner[2],
                };
                dl->AddConvexPolyFilled(facet.data(), 3, col32(theme::kAccent2, alpha * 0.20f * inner_t));
            }

            // Four corner triangles hugging the diamond's bounding square
            const float corner_t = smoothstep(0.75f, 1.35f, elapsed);
            if (corner_t > 0.01f) {
                const float b = rr;
                const float k = 20.0f * corner_t;
                const ImU32 cc = col32(theme::kAccent, alpha * corner_t);
                dl->AddTriangleFilled(ImVec2(emblem_c.x - b, emblem_c.y - b + k),
                                      ImVec2(emblem_c.x - b, emblem_c.y - b),
                                      ImVec2(emblem_c.x - b + k, emblem_c.y - b), cc);
                dl->AddTriangleFilled(ImVec2(emblem_c.x + b - k, emblem_c.y - b),
                                      ImVec2(emblem_c.x + b, emblem_c.y - b),
                                      ImVec2(emblem_c.x + b, emblem_c.y - b + k), cc);
                dl->AddTriangleFilled(ImVec2(emblem_c.x - b, emblem_c.y + b - k),
                                      ImVec2(emblem_c.x - b, emblem_c.y + b),
                                      ImVec2(emblem_c.x - b + k, emblem_c.y + b), cc);
                dl->AddTriangleFilled(ImVec2(emblem_c.x + b - k, emblem_c.y + b),
                                      ImVec2(emblem_c.x + b, emblem_c.y + b),
                                      ImVec2(emblem_c.x + b, emblem_c.y + b - k), cc);
            }
        }

        // ── Title & subtitle ───────────────────────────────────────────────
        const float title_t = smoothstep(0.45f, 1.2f, elapsed);
        ImFont* hero = fonts::current().hero ? fonts::current().hero : fonts::current().app_title;
        ImFont* body = fonts::current().body;
        ImFont* small = fonts::current().small_text;

        const char* p1 = "GameLoop ";
        const char* p2 = "Tuner";
        const float f1w = hero->CalcTextSizeA(hero->FontSize, FLT_MAX, 0.0f, p1).x;
        const float f2w = hero->CalcTextSizeA(hero->FontSize, FLT_MAX, 0.0f, p2).x;
        const float title_x = center.x - (f1w + f2w) * 0.5f;
        const float title_y = center.y + 38.0f + (1.0f - title_t) * 18.0f;
        dl->AddText(hero, hero->FontSize, ImVec2(title_x, title_y),
                    col32(theme::kTextPrimary, title_t * alpha), p1);
        dl->AddText(hero, hero->FontSize, ImVec2(title_x + f1w, title_y),
                    col32(theme::kAccent, title_t * alpha), p2);

        const float bar_w = (f1w + f2w) * ease_out_cubic((elapsed - 0.8f) / 0.8f);
        dl->AddRectFilled(ImVec2(center.x - bar_w * 0.5f, title_y + hero->FontSize + 8.0f),
                          ImVec2(center.x + bar_w * 0.5f, title_y + hero->FontSize + 11.0f),
                          col32(theme::kAccent, alpha * smoothstep(0.8f, 1.5f, elapsed) * 0.85f), 2.0f);

        const char* subtitle = i18n::tr("Keymap protection and performance");
        const float sub_a = smoothstep(0.85f, 1.6f, elapsed) * alpha;
        draw_text_centered(dl, small, ImVec2(center.x, title_y + hero->FontSize + 34.0f),
                           subtitle, col32(theme::kTextMuted, sub_a));

        // ── Real progress + status ─────────────────────────────────────────
        const float status_a = smoothstep(0.9f, 1.4f, elapsed) * alpha;
        const int steps = app.startup_steps_done();
        std::string status_text;
        if (app.startup_finished()) {
            status_text = i18n::tr("All checks complete — ready");
        } else if (steps <= 0) {
            status_text = i18n::tr("Scanning for GameLoop installations…");
        } else if (steps == 1) {
            status_text = i18n::tr("Verifying keymap state & drift baseline…");
        } else {
            status_text = i18n::tr("Reading live database & performance state…");
        }

        const float status_y = center.y + 188.0f;
        draw_text_centered(dl, body, ImVec2(center.x, status_y), status_text.c_str(),
                           col32(theme::kTextMuted, status_a));

        const float track_w = 380.0f;
        const float track_h = 5.0f;
        const float tx0 = center.x - track_w * 0.5f;
        const float ty = status_y + 30.0f;
        dl->AddRectFilled(ImVec2(tx0, ty), ImVec2(tx0 + track_w, ty + track_h),
                          IM_COL32(255, 255, 255, static_cast<int>(alpha * 28.0f)), 3.0f);
        dl->AddRectFilled(ImVec2(tx0, ty), ImVec2(tx0 + track_w * clamp01(state.progress), ty + track_h),
                          col32(theme::kAccent, status_a), 3.0f);

        if (elapsed > 1.0f && !state.fading) {
            const float hint_a = smoothstep(1.0f, 1.8f, elapsed) * alpha * 0.75f;
            draw_text_centered(dl, small, ImVec2(center.x, origin.y + size.y - 38.0f),
                               i18n::tr("Click anywhere or press Space to continue"),
                               col32(theme::kTextDim, hint_a));
        }

        if (!state.fading && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            state.request_skip(now);
        }

        dl->PopClipRect();
}

} // namespace glt::ui::intro
