// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/widgets.hpp — drawing primitives shared by every page.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <imgui.h>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "glt/core/log.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/theme.hpp"

namespace glt::ui {

class App;

namespace widgets {

// ── Key/value rows ───────────────────────────────────────────────────────────
void kv_row(std::string_view label, std::string_view value,
            const ImVec4* value_color = nullptr);
void kv_row_continued(std::string_view value, const ImVec4* value_color = nullptr);
void gauge(std::string_view label, float value, float maximum, std::string_view unit,
           float warn_below = 0.0f);

// ── Legacy checkboxes (kept for compatibility) ───────────────────────────────
void fix_checkbox(bool* value, std::string_view label, std::string_view why);
void fix_hero_checkbox(bool* value, std::string_view label, std::string_view why);

// ── Pills, badges, dots ──────────────────────────────────────────────────────
void status_pill(std::string_view text, const ImVec4& fg, const ImVec4& bg);
void badge(std::string_view text, theme::Rgb fg, theme::Rgb bg, bool dot = false);
void status_dot(const ImVec4& color, float diameter = 8.0f);
void level_icon(log::Level level);

// ── Modern buttons (v3 style) ────────────────────────────────────────────────
enum class ButtonKind {
    Primary,   // accent gradient fill, high-contrast text
    Secondary, // elevated surface + hairline border, accent border on hover
    Danger,    // soft red tint + red text/border
    Ghost,     // text-only until hovered
};

// Core button. width == 0 fills the available content width.
bool button(std::string_view label, ButtonKind kind = ButtonKind::Secondary, bool enabled = true,
            float width = 0.0f, float height = 36.0f, std::string_view icon = {});

bool primary_button(std::string_view label, std::string_view icon = {}, float width = 0.0f,
                    bool enabled = true, float height = 38.0f);
bool secondary_button(std::string_view label, std::string_view icon = {}, float width = 0.0f,
                      bool enabled = true, float height = 34.0f);
bool danger_button(std::string_view label, std::string_view icon = {}, float width = 0.0f,
                   bool enabled = true, float height = 34.0f);
bool ghost_button(std::string_view label, std::string_view icon = {}, float width = 0.0f,
                  bool enabled = true, float height = 32.0f);

// Backwards-compatible wrappers used by existing pages.
bool action_button(std::string_view label, bool enabled, const ImVec4& accent);
int action_row(std::string_view primary, std::string_view secondary, bool enabled);

// Segmented tab control. Returns the newly clicked index, or -1.
int segmented_tabs(std::string_view id, const char* const* labels, int count, int* selected);

// Modern horizontal integer slider with visible track, accent fill and thumb.
// Returns true while the value changed (drag / click / arrow keys).
bool slider_int(std::string_view id, int* value, int min_v, int max_v, float width = 0.0f);

// Windows 11-style animated toggle switch.
bool toggle_switch(std::string_view str_id, bool* v);

// Setting card row: icon, title, description, right-aligned toggle, optional badge.
bool setting_row(std::string_view str_id, std::string_view icon, std::string_view label,
                 std::string_view desc, bool* value, std::string_view badge = {});

// Info banner with left accent bar.
void infobar(std::string_view icon, std::string_view title, std::string_view message,
             const ImVec4* border_col = nullptr);

// Pill chip (filter / language / preset).
bool chip_button(std::string_view label, bool active);

// ── Structure ────────────────────────────────────────────────────────────────
void page_header(std::string_view title, std::string_view intro = {});
void separator();
void help_marker(const char* desc);
void tooltip(const char* desc);
void body_text(std::string_view text, float width, const ImVec4& color);
bool collapsible(std::string_view label, bool* open);

// ── Log console ──────────────────────────────────────────────────────────────
void log_console(App& app, float height);

} // namespace widgets
} // namespace glt::ui
