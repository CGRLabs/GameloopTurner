// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/intro.hpp — code-drawn startup splash / intro animation.
//
// Drawn purely with ImDrawList primitives and the loaded font atlas (no external
// video, image or DLL dependencies). It runs on the render thread while the
// real initialisation workers run in parallel, and fades out smoothly as soon
// as BOTH the minimum showcase time has elapsed and startup is ready (with a
// hard failsafe ceiling so a slow disk can never trap the user on a splash).
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

namespace glt::ui {

class App;

namespace intro {

[[nodiscard]] float clamp01(float v);
[[nodiscard]] float ease_out_cubic(float t);
[[nodiscard]] float ease_in_out_cubic(float t);
[[nodiscard]] float smoothstep(float edge0, float edge1, float x);

struct State {
    bool active = false;
    bool fading = false;
    float started_at = 0.0f;
    float fade_start = 0.0f;
    float fade_duration = 0.6f;
    float min_hold_s = 2.85f;
    float max_hold_s = 6.5f;
    float progress = 0.0f; // smoothed bar fill [0..1]
    float last_tick = 0.0f;

    void begin(float now_seconds, float min_hold_s = 2.85f);
    void request_skip(float now_seconds);
    // Advances state; returns overlay alpha in [0, 1] (0 means finished).
    float update(bool startup_ready, float now_seconds);
};

void draw_overlay(App& app, State& state);

} // namespace intro
} // namespace glt::ui
