// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_dashboard.hpp — the live status board.
//
// Ported from legacy-python/src/ui/dashboard.py. Read-only, one card per
// surface:
//
//   GameLoop Status · VM Allocation · Active Keymap · CODM Settings
//   Drive Health    · Service       · Install Health (preflight)
//
// Nothing on this page writes anything.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include "glt/ui/app.hpp"

namespace glt::ui {

void draw_dashboard(App& app);

} // namespace glt::ui