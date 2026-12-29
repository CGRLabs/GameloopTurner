// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/guide.hpp — first-run spotlight walkthrough.
//
// Dims the whole window except the widget the current step is talking about,
// with a short, plain explanation and Next / Back / Skip controls. Shown once
// after the startup animation; replayable from Settings.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include "glt/ui/pages.hpp"

#include <imgui.h>

namespace glt::ui {
class App;

namespace guide {

struct State {
    bool active = false;
    int step = 0;
};

// Clears last frame's anchors. Call once per frame before drawing pages.
void begin_frame();

// Pages call this while drawing the widget a step should spotlight.
void set_anchor(const char* id, ImVec2 min, ImVec2 max);

// Starts/replays the guide. finish() persists guide_done in settings.
void begin();
void finish();

// Starts automatically once, after startup and the intro are done.
void maybe_start(App& app, bool intro_active);

// Draws the dim, spotlight and guide card on the host window's draw list.
// Call at the end of render_frame, inside the host window, before End().
void draw(App& app, State& state);

} // namespace guide
} // namespace glt::ui
