#include "glt/ui/widgets.hpp"

#include "glt/core/i18n.hpp"
#include "glt/ui/app.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace glt::ui::widgets {
namespace {

constexpr float kLabelW = 138.0f;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

float body_width() { return std::max(120.0f, ImGui::GetContentRegionAvail().x); }

ImU32 with_alpha(ImU32 c, float mul) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    v.w *= mul;
    return ImGui::ColorConvertFloat4ToU32(v);
}

ImU32 mix(ImU32 a, ImU32 b, float t) {
    const ImVec4 va = ImGui::ColorConvertU32ToFloat4(a);
    const ImVec4 vb = ImGui::ColorConvertU32ToFloat4(b);
    t = std::clamp(t, 0.0f, 1.0f);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(va.x + (vb.x - va.x) * t, va.y + (vb.y - va.y) * t,
                                                 va.z + (vb.z - va.z) * t, va.w + (vb.w - va.w) * t));
}

ImU32 shade(ImU32 c, float factor) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    v.x = std::clamp(v.x * factor, 0.0f, 1.0f);
    v.y = std::clamp(v.y * factor, 0.0f, 1.0f);
    v.z = std::clamp(v.z * factor, 0.0f, 1.0f);
    return ImGui::ColorConvertFloat4ToU32(v);
}

// Unique sequential child ID per frame (prevents ImGui merging sibling cards).
std::string next_child_id(const char* prefix) {
    static int s_last_frame = -1;
    static int s_counter = 0;
    const int frame = ImGui::GetFrameCount();
    if (frame != s_last_frame) {
        s_last_frame = frame;
        s_counter = 0;
    }
    return std::string("##") + prefix + "_" + std::to_string(s_counter++);
}

} // namespace

// ── Key/value rows ───────────────────────────────────────────────────────────

void kv_row(std::string_view label, std::string_view value, const ImVec4* value_color) {
    ImGui::PushFont(fonts::current().small_text);
    const std::string l(label), v(value);
    const float lsz = ImGui::CalcTextSize(l.c_str()).x;

    if (value_color) ImGui::PushStyleColor(ImGuiCol_Text, *value_color);

    if (!l.empty() && lsz > kLabelW - 14.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
        ImGui::TextUnformatted(l.c_str());
        ImGui::PopStyleColor();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::TextUnformatted(v.c_str());
        ImGui::PopTextWrapPos();
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
        ImGui::TextUnformatted(l.c_str());
        ImGui::PopStyleColor();

        ImGui::SameLine(kLabelW);
        const float wrap_x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        ImGui::PushTextWrapPos(wrap_x);
        ImGui::TextUnformatted(v.c_str());
        ImGui::PopTextWrapPos();
    }

    if (value_color) ImGui::PopStyleColor();
    ImGui::PopFont();
}

void kv_row_continued(std::string_view value, const ImVec4* value_color) {
    ImGui::PushFont(fonts::current().small_text);
    if (value_color) ImGui::PushStyleColor(ImGuiCol_Text, *value_color);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
    ImGui::TextUnformatted(std::string(value).c_str());
    ImGui::PopTextWrapPos();
    if (value_color) ImGui::PopStyleColor();
    ImGui::PopFont();
}

void gauge(std::string_view label, float value, float maximum, std::string_view unit,
           float warn_below) {
    const float ratio = (maximum > 0.0f) ? std::clamp(value / maximum, 0.0f, 1.0f) : 0.0f;
    const float full_w = std::max(80.0f, ImGui::GetContentRegionAvail().x);

    ImGui::PushFont(fonts::current().small_text);

    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
    ImGui::TextUnformatted(std::string(label).c_str());
    ImGui::PopStyleColor();

    char buf[96];
    std::snprintf(buf, sizeof(buf), "%.1f / %.1f %s", static_cast<double>(value),
                  static_cast<double>(maximum), std::string(unit).c_str());
    const float w = ImGui::CalcTextSize(buf).x;
    ImGui::SameLine(std::max(0.0f, full_w - w));
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(buf);
    ImGui::PopStyleColor();

    ImVec4 bar = col(theme::kAccent);
    if (warn_below > 0.0f && value < warn_below) {
        bar = (value < warn_below * 0.5f) ? col(theme::kError) : col(theme::kWarn);
    }

    const float bar_h = 8.0f;
    const float bar_w = full_w;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(bar_w, bar_h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + bar_w, pos.y + bar_h), theme::u32(col(theme::kInput)), 4.0f);
    dl->AddRect(pos, ImVec2(pos.x + bar_w, pos.y + bar_h), theme::u32(col(theme::kBorder)), 4.0f, 0, 1.0f);
    if (ratio > 0.0f) {
        const float fill_w = std::max(bar_h, bar_w * ratio);
        dl->AddRectFilled(pos, ImVec2(pos.x + fill_w, pos.y + bar_h), theme::u32(bar), 4.0f);
        dl->AddRectFilled(ImVec2(pos.x + 2.0f, pos.y + 1.0f), ImVec2(std::max(pos.x + 2.0f, pos.x + fill_w - 2.0f), pos.y + bar_h * 0.5f),
                          with_alpha(IM_COL32(255, 255, 255, 255), 0.16f), 2.0f);
    }

    ImGui::PopFont();
}

// ── Legacy checkboxes ────────────────────────────────────────────────────────

void fix_checkbox(bool* value, std::string_view label, std::string_view why) {
    ImGui::PushStyleColor(ImGuiCol_CheckMark, col(theme::kAccent));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, col(theme::kInput));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, col(theme::kBgHover));
    ImGui::Checkbox("##fix", value);
    ImGui::PopStyleColor(3);

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(std::string(label).c_str());
    ImGui::PopStyleColor();

    const float indent = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x;
    ImGui::Dummy(ImVec2(indent, 0));
    ImGui::SameLine(indent);
    body_text(why, body_width() - indent, col(theme::kTextDim));
}

void fix_hero_checkbox(bool* value, std::string_view label, std::string_view why) {
    ImGui::PushFont(fonts::current().small_text);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kAccent));
    const std::string hero_badge = std::string("\xE2\x98\x85  ") + i18n::tr("RECOMMENDED");
    ImGui::TextUnformatted(hero_badge.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
    fix_checkbox(value, label, why);
}

// ── Pills, badges, dots ──────────────────────────────────────────────────────

void status_dot(const ImVec4& color, float diameter) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(diameter + 2.0f, ImGui::GetTextLineHeight()));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 mid(pos.x + 1.0f + diameter * 0.5f,
                     pos.y + ImGui::GetTextLineHeight() * 0.5f);
    dl->AddCircleFilled(mid, diameter * 0.5f, theme::u32(color));
}

void status_pill(std::string_view text, const ImVec4& fg, const ImVec4& bg) {
    // Pure drawlist rendering: advances layout with Dummy and paints text at
    // fixed pixel offsets, so pills never fight the ImGui cursor/SameLine.
    ImFont* f = fonts::current().small_text;
    if (!f) f = ImGui::GetFont();
    const float fs = f->FontSize;
    const ImVec2 text_sz = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
    const ImVec2 padding(11.0f, 5.0f);
    const ImVec2 size(text_sz.x + padding.x * 2.0f, text_sz.y + padding.y * 2.0f);

    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), theme::u32(bg), size.y * 0.5f);
    dl->AddRect(pos, ImVec2(pos.x + size.x, pos.y + size.y),
                with_alpha(theme::u32(fg), 0.35f), size.y * 0.5f, 0, 1.0f);
    dl->AddText(f, fs, ImVec2(pos.x + padding.x, pos.y + padding.y), theme::u32(fg),
                text.data(), text.data() + text.size());
}

void badge(std::string_view text, theme::Rgb fg, theme::Rgb bg, bool dot) {
    ImFont* f = fonts::current().small_text;
    if (!f) f = ImGui::GetFont();
    const float fs = f->FontSize;
    const ImVec2 text_sz = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
    const ImVec2 padding(11.0f, 5.0f);
    const float dot_w = dot ? 12.0f : 0.0f;
    const ImVec2 size(text_sz.x + dot_w + padding.x * 2.0f, text_sz.y + padding.y * 2.0f);

    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), theme::u32(bg), size.y * 0.5f);
    dl->AddRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), with_alpha(theme::u32(fg), 0.35f),
                size.y * 0.5f, 0, 1.0f);
    if (dot) {
        dl->AddCircleFilled(ImVec2(pos.x + padding.x + 3.0f, pos.y + size.y * 0.5f), 3.2f,
                            theme::u32(fg));
    }
    dl->AddText(f, fs, ImVec2(pos.x + padding.x + dot_w, pos.y + padding.y), theme::u32(fg),
                text.data(), text.data() + text.size());
}

void level_icon(log::Level level) {
    const char* glyph = "\xE2\x97\x8F"; // ●
    switch (level) {
        case log::Level::Success:  glyph = "\xE2\x9C\x93"; break; // ✓
        case log::Level::Error:    glyph = "\xE2\x9C\x97"; break; // ✗
        case log::Level::Warning:  glyph = "\xE2\x9A\xA0"; break; // ⚠
        case log::Level::Drift:    glyph = "\xE2\x87\x84"; break; // ⇄
        case log::Level::Progress: glyph = "\xE2\x97\x8C"; break; // ◌
        case log::Level::Info:
        default:                   glyph = "\xE2\x97\x8F"; break;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, theme::level_color(level));
    ImGui::TextUnformatted(glyph);
    ImGui::PopStyleColor();
}

// ── Structure ────────────────────────────────────────────────────────────────

void page_header(std::string_view title, std::string_view intro) {
    ImGui::PushFont(fonts::current().title);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(std::string(title).c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();

    if (!intro.empty()) {
        body_text(intro, body_width(), col(theme::kTextMuted));
    }
}

void body_text(std::string_view text, float width, const ImVec4& color) {
    ImGui::PushFont(fonts::current().small_text);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(std::max(ImGui::GetCursorPosX() + 10.0f,
                                    ImGui::GetCursorPosX() + width));
    ImGui::TextUnformatted(std::string(text).c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void separator() {
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 6));
}

void help_marker(const char* desc) {
    ImGui::SameLine();
    ImGui::PushFont(fonts::current().small_text);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextDim));
    ImGui::TextUnformatted("(?)");
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
        ImGui::TextUnformatted(desc);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void tooltip(const char* desc) {
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
        ImGui::TextUnformatted(desc);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

bool collapsible(std::string_view label, bool* open) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();

    const std::string id = "##collapse_" + std::string(label);
    ImGui::PushID(id.c_str());
    const float row_h = 36.0f;
    ImGui::InvisibleButton("##btn", ImVec2(avail.x, row_h));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 fill = hovered ? col(theme::kBgActive) : col(theme::kBgHover);
    dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + row_h), theme::u32(fill), 8.0f);
    dl->AddRect(pos, ImVec2(pos.x + avail.x, pos.y + row_h),
                theme::u32(col(theme::kBorder)), 8.0f, 0, 1.0f);

    const char* arrow = *open ? "\xE2\x96\xBE " : "\xE2\x96\xB8 "; // ▾ / ▸
    const std::string text = std::string(arrow) + std::string(label);

    ImGui::SetCursorScreenPos(
        ImVec2(pos.x + 12.0f, pos.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f));
    ImGui::PushFont(fonts::current().small_text);
    ImGui::PushStyleColor(ImGuiCol_Text, col(hovered ? theme::kTextPrimary : theme::kTextMuted));
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();

    ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + row_h));
    ImGui::PopID();

    if (clicked) *open = !*open;
    return *open;
}

// ── Modern buttons ───────────────────────────────────────────────────────────

bool button(std::string_view label, ButtonKind kind, bool enabled, float width, float height,
            std::string_view icon) {
    const std::string lbl(label);
    const float avail = ImGui::GetContentRegionAvail().x;
    const float w = width > 0.0f ? width : std::max(60.0f, avail);
    const float h = height;

    ImGui::PushID(static_cast<int>(kind));
    ImGui::PushID(lbl.c_str());
    const ImGuiID wid = ImGui::GetID("##btn");
    ImGui::PopID();
    ImGui::PopID();

    ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 sz(w, h);

    // Hit area is always submitted (even disabled) so layout stays stable.
    ImGui::PushID(static_cast<int>(kind));
    ImGui::PushID(lbl.c_str());
    ImGui::InvisibleButton("##btn", sz);
    ImGui::PopID();
    ImGui::PopID();

    const bool hovered = enabled && ImGui::IsItemHovered();
    const bool held = enabled && ImGui::IsItemActive();
    const bool clicked = enabled && ImGui::IsItemClicked(ImGuiMouseButton_Left) && hovered;

    // Smooth hover animation stored per widget ID.
    float* hv = ImGui::GetStateStorage()->GetFloatRef(wid, 0.0f);
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);
    const float target = hovered ? 1.0f : 0.0f;
    *hv += (target - *hv) * std::clamp(dt * 14.0f, 0.0f, 1.0f);
    const float ht = std::clamp(*hv, 0.0f, 1.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float radius = std::min(10.0f, h * 0.34f);
    const float lum = 0.299f * theme::kAccent.r + 0.587f * theme::kAccent.g + 0.114f * theme::kAccent.b;

    // Resolve colours per kind / state.
    ImU32 fill = 0, border = 0, text_col = 0;
    if (!enabled) {
        fill = theme::u32(col(theme::kInput));
        border = theme::u32(col(theme::kBorder));
        text_col = theme::u32(col(theme::kTextDim));
    } else if (kind == ButtonKind::Primary) {
        const ImU32 base = theme::u32(col(theme::kAccent));
        const ImU32 hover_c = theme::u32(col(theme::kAccentHover));
        fill = mix(base, hover_c, ht);
        if (held) fill = shade(fill, 0.86f);
        border = with_alpha(IM_COL32(255, 255, 255, 255), 0.22f + 0.12f * ht);
        text_col = theme::u32(col(theme::kOnAccent));
    } else if (kind == ButtonKind::Danger) {
        const ImU32 base = theme::u32(col(theme::kErrorBg));
        const ImU32 hov = theme::u32(ImVec4(theme::kError.r, theme::kError.g, theme::kError.b, 0.26f));
        fill = mix(base, hov, ht);
        if (held) fill = shade(fill, 0.86f);
        border = with_alpha(theme::u32(col(theme::kError)), 0.38f + 0.45f * ht);
        text_col = theme::u32(col(theme::kError));
    } else if (kind == ButtonKind::Ghost) {
        fill = with_alpha(theme::u32(col(theme::kBgHover)), ht);
        border = with_alpha(theme::u32(col(theme::kBorder)), ht);
        text_col = mix(theme::u32(col(theme::kTextMuted)), theme::u32(col(theme::kTextPrimary)), ht);
    } else {
        const ImU32 base = theme::u32(col(theme::kBgHover));
        const ImU32 hov = theme::u32(col(theme::kBgActive));
        fill = mix(base, hov, ht);
        if (held) fill = shade(fill, 0.88f);
        border = mix(theme::u32(col(theme::kBorder)), theme::u32(col(theme::kAccent)), ht * 0.9f);
        text_col = theme::u32(col(theme::kTextPrimary));
    }

    // Soft outer glow on hover for primary buttons.
    if (enabled && kind == ButtonKind::Primary && ht > 0.01f) {
        dl->AddRectFilled(ImVec2(p.x - 2.0f, p.y - 2.0f), ImVec2(p.x + w + 2.0f, p.y + h + 2.0f),
                          with_alpha(theme::u32(col(theme::kAccent)), 0.22f * ht), radius + 2.0f);
    }

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), fill, radius);

    // Subtle top gloss band for a gradient feel (primary gets stronger gloss).
    if (enabled && kind == ButtonKind::Primary) {
        const float top_h = h * 0.48f;
        dl->AddRectFilled(ImVec2(p.x + 1.0f, p.y + 1.0f), ImVec2(p.x + w - 1.0f, p.y + top_h),
                          with_alpha(IM_COL32(255, 255, 255, 255), 0.13f), radius - 1.0f,
                          ImDrawFlags_RoundCornersTop);
    } else if (enabled && kind == ButtonKind::Secondary) {
        dl->AddRectFilled(ImVec2(p.x + 1.0f, p.y + 1.0f), ImVec2(p.x + w - 1.0f, p.y + h * 0.45f),
                          with_alpha(IM_COL32(255, 255, 255, 255), 0.035f), radius - 1.0f,
                          ImDrawFlags_RoundCornersTop);
    }

    if (border) dl->AddRect(p, ImVec2(p.x + w, p.y + h), border, radius, 0, 1.0f);

    // Icon + centered label via drawlist (exact metrics, never shifts layout).
    ImFont* f = h < 32.0f ? fonts::current().small_text : fonts::current().heading;
    if (!f) f = ImGui::GetFont();
    const float fs = f->FontSize;
    const ImVec2 lbl_sz = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, lbl.c_str());
    const bool has_icon = !icon.empty();
    ImVec2 icon_sz(0, 0);
    if (has_icon) icon_sz = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, icon.data(), icon.data() + icon.size());
    const float gap = has_icon ? 9.0f : 0.0f;
    const float total_w = icon_sz.x + gap + lbl_sz.x;
    const float start_x = p.x + (w - total_w) * 0.5f;
    const float text_y = p.y + (h - fs) * 0.5f - 1.0f;

    if (has_icon) {
        dl->AddText(f, fs, ImVec2(start_x, text_y), text_col, icon.data(), icon.data() + icon.size());
    }
    dl->AddText(f, fs, ImVec2(start_x + icon_sz.x + gap, text_y), text_col, lbl.c_str());

    return clicked;
}

bool primary_button(std::string_view label, std::string_view icon, float width, bool enabled,
                    float height) {
    return button(label, ButtonKind::Primary, enabled, width, height, icon);
}

bool secondary_button(std::string_view label, std::string_view icon, float width, bool enabled,
                      float height) {
    return button(label, ButtonKind::Secondary, enabled, width, height, icon);
}

bool danger_button(std::string_view label, std::string_view icon, float width, bool enabled,
                   float height) {
    return button(label, ButtonKind::Danger, enabled, width, height, icon);
}

bool ghost_button(std::string_view label, std::string_view icon, float width, bool enabled,
                  float height) {
    return button(label, ButtonKind::Ghost, enabled, width, height, icon);
}

bool action_button(std::string_view label, bool enabled, const ImVec4& accent) {
    const float lum = 0.299f * accent.x + 0.587f * accent.y + 0.114f * accent.z;
    // Bright accents (e.g. theme::kAccent) render as primary gradient buttons;
    // dark surface colours render as secondary outlined buttons.
    if (lum > 0.25f) return button(label, ButtonKind::Primary, enabled, 0.0f, 38.0f);
    return button(label, ButtonKind::Secondary, enabled, 0.0f, 36.0f);
}

int action_row(std::string_view primary, std::string_view secondary, bool enabled) {
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = 10.0f;
    const float half = (avail.x - gap) * 0.5f;
    int result = -1;
    if (primary_button(primary, {}, half, enabled, 36.0f)) result = 0;
    ImGui::SameLine(0, gap);
    if (secondary_button(secondary, {}, half, enabled, 36.0f)) result = 1;
    return result;
}

// ── Segmented tabs ───────────────────────────────────────────────────────────

int segmented_tabs(std::string_view id, const char* const* labels, int count, int* selected) {
    if (count <= 0 || !selected) return -1;
    ImGui::PushID(id.data(), id.data() + id.size());

    ImFont* f = fonts::current().small_text ? fonts::current().small_text : ImGui::GetFont();
    const float fs = f->FontSize;
    const float pad_x = 18.0f;
    const float h = 36.0f;
    const float inset = 4.0f;
    const float gap = 4.0f;

    float widths[8]{};
    float total_w = inset * 2.0f;
    for (int i = 0; i < count && i < 8; ++i) {
        widths[i] = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, labels[i]).x + pad_x * 2.0f;
        total_w += widths[i] + (i > 0 ? gap : 0.0f);
    }

    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(total_w, h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(start, ImVec2(start.x + total_w, start.y + h),
                      theme::u32(col(theme::kInput)), 10.0f);
    dl->AddRect(start, ImVec2(start.x + total_w, start.y + h),
                theme::u32(col(theme::kBorder)), 10.0f, 0, 1.0f);

    int clicked = -1;
    float x = start.x + inset;
    for (int i = 0; i < count && i < 8; ++i) {
        const ImVec2 seg_pos(x, start.y + inset);
        const ImVec2 seg_sz(widths[i], h - inset * 2.0f);
        ImGui::SetCursorScreenPos(seg_pos);
        ImGui::PushID(i);
        ImGui::InvisibleButton("##seg", seg_sz);
        const bool hovered = ImGui::IsItemHovered();
        const bool clk = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        ImGui::PopID();

        const bool active = (*selected == i);
        if (clk) {
            // Report clicks on the already-selected segment too: callers such as
            // the clarity control use the click to (re)compute pending state.
            if (!active) *selected = i;
            clicked = i;
        }

        const float radius = 7.0f;
        if (active) {
            dl->AddRectFilled(seg_pos, ImVec2(seg_pos.x + seg_sz.x, seg_pos.y + seg_sz.y),
                              theme::u32(col(theme::kAccent)), radius);
            dl->AddRectFilled(ImVec2(seg_pos.x + 1.0f, seg_pos.y + 1.0f),
                              ImVec2(seg_pos.x + seg_sz.x - 1.0f, seg_pos.y + seg_sz.y * 0.5f),
                              with_alpha(IM_COL32(255, 255, 255, 255), 0.13f), radius - 1.0f,
                              ImDrawFlags_RoundCornersTop);
        } else if (hovered) {
            dl->AddRectFilled(seg_pos, ImVec2(seg_pos.x + seg_sz.x, seg_pos.y + seg_sz.y),
                              theme::u32(col(theme::kBgHover)), radius);
        }

        const ImU32 tc = active ? theme::u32(col(theme::kOnAccent))
                                : theme::u32(col(hovered ? theme::kTextPrimary : theme::kTextMuted));
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, labels[i]);
        dl->AddText(f, fs,
                    ImVec2(seg_pos.x + (seg_sz.x - ts.x) * 0.5f,
                           seg_pos.y + (seg_sz.y - fs) * 0.5f - 1.0f),
                    tc, labels[i]);

        x += widths[i] + gap;
    }

    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + h));
    ImGui::PopID();
    return clicked;
}

// ── Modern slider ────────────────────────────────────────────────────────────

bool slider_int(std::string_view id, int* value, int min_v, int max_v, float width) {
    if (!value || max_v <= min_v) return false;
    const float w = width > 0.0f ? width : std::max(120.0f, ImGui::GetContentRegionAvail().x);
    const float h = 26.0f;
    const float thumb_r = 8.5f;
    const float pad = thumb_r + 1.0f;

    ImGui::PushID(id.data(), id.data() + id.size());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##track", ImVec2(w, h));
    const bool active = ImGui::IsItemActive();
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    const int before = *value;
    auto set_from_mouse = [&] {
        const float mx = ImGui::GetIO().MousePos.x;
        const float t = std::clamp((mx - (p.x + pad)) / std::max(1.0f, w - pad * 2.0f), 0.0f, 1.0f);
        *value = min_v + static_cast<int>(std::lround(t * static_cast<float>(max_v - min_v)));
    };
    if (active) {
        set_from_mouse();
    } else if (hovered || active) {
        const int step = ImGui::GetIO().KeyShift ? 5 : 1;
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true)) *value = std::max(min_v, *value - step);
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true)) *value = std::min(max_v, *value + step);
    }
    *value = std::clamp(*value, min_v, max_v);

    const float t = static_cast<float>(*value - min_v) / static_cast<float>(max_v - min_v);
    const float x0 = p.x + pad;
    const float x1 = p.x + w - pad;
    const float thumb_x = x0 + (x1 - x0) * t;
    const float cy = p.y + h * 0.5f;
    const float track_h = 8.0f;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Track
    dl->AddRectFilled(ImVec2(x0, cy - track_h * 0.5f), ImVec2(x1, cy + track_h * 0.5f),
                      theme::u32(col(theme::kInput)), track_h * 0.5f);
    dl->AddRect(ImVec2(x0, cy - track_h * 0.5f), ImVec2(x1, cy + track_h * 0.5f),
                theme::u32(col(theme::kBorder)), track_h * 0.5f, 0, 1.0f);
    // Filled portion
    if (thumb_x > x0 + 1.0f) {
        dl->AddRectFilled(ImVec2(x0, cy - track_h * 0.5f), ImVec2(thumb_x, cy + track_h * 0.5f),
                          theme::u32(col(theme::kAccent)), track_h * 0.5f);
        dl->AddRectFilled(ImVec2(x0 + 2.0f, cy - track_h * 0.5f + 1.0f),
                          ImVec2(std::max(x0 + 2.0f, thumb_x), cy),
                          with_alpha(IM_COL32(255, 255, 255, 255), 0.12f), 3.0f);
    }
    // Thumb glow + thumb
    const float r = (active ? thumb_r + 1.0f : (hovered ? thumb_r + 0.5f : thumb_r));
    if (hovered || active) {
        dl->AddCircleFilled(ImVec2(thumb_x, cy), r + 5.0f,
                            with_alpha(theme::u32(col(theme::kAccent)), 0.20f), 32);
    }
    dl->AddCircleFilled(ImVec2(thumb_x, cy), r, IM_COL32(248, 250, 255, 255), 32);
    dl->AddCircleFilled(ImVec2(thumb_x, cy), r * 0.52f, theme::u32(col(theme::kAccent)), 24);

    return *value != before;
}

// ── Toggle switch (animated) ─────────────────────────────────────────────────

bool toggle_switch(std::string_view str_id, bool* v) {
    const std::string id_str(str_id);
    const float height = 24.0f;
    const float width = 46.0f;
    const float radius = height * 0.5f;

    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImGui::PushID(id_str.c_str());
    const ImGuiID wid = ImGui::GetID("##sw");
    ImGui::InvisibleButton("##sw", ImVec2(width, height));
    const bool clicked = ImGui::IsItemClicked();
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    if (clicked) *v = !(*v);

    // Animated knob position 0..1 stored per widget.
    float* anim = ImGui::GetStateStorage()->GetFloatRef(wid, *v ? 1.0f : 0.0f);
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);
    *anim += ((*v ? 1.0f : 0.0f) - *anim) * std::clamp(dt * 18.0f, 0.0f, 1.0f);
    const float t = std::clamp(*anim, 0.0f, 1.0f);

    const ImU32 track_off = hovered ? theme::u32(col(theme::kBgActive)) : theme::u32(col(theme::kInput));
    const ImU32 track_on = mix(theme::u32(col(theme::kAccent)), theme::u32(col(theme::kAccentHover)), hovered ? 0.6f : 0.0f);
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), mix(track_off, track_on, t), radius);
    dl->AddRect(p, ImVec2(p.x + width, p.y + height),
                with_alpha(mix(theme::u32(col(theme::kBorder)), theme::u32(col(theme::kAccentHover)), t), 0.9f),
                radius, 0, 1.0f);

    const float knob_r = radius - 3.0f;
    const float knob_x = p.x + radius + (width - radius * 2.0f) * t;
    const float knob_y = p.y + radius;
    dl->AddCircleFilled(ImVec2(knob_x, knob_y + 0.5f), knob_r + 0.8f, IM_COL32(0, 0, 0, 70), 24);
    dl->AddCircleFilled(ImVec2(knob_x, knob_y), knob_r, IM_COL32(248, 250, 255, 255), 24);

    return clicked;
}

bool setting_row(std::string_view str_id, std::string_view icon, std::string_view label,
                 std::string_view desc, bool* value, std::string_view badge_text) {
    std::string id_str(str_id);
    ImGui::PushID(id_str.c_str());

    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 13.0f));

    std::string child_name = std::string("##card_") + id_str;
    ImGui::BeginChild(child_name.c_str(), ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    const float content_w = ImGui::GetContentRegionAvail().x;
    const float toggle_w = 56.0f;
    const float icon_w = icon.empty() ? 0.0f : 36.0f;
    const float text_w = std::max(80.0f, content_w - toggle_w - icon_w - 20.0f);

    if (!icon.empty()) {
        // Icon sits in a small rounded accent-tinted tile.
        const ImVec2 ip = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(ip, ImVec2(ip.x + 28.0f, ip.y + 28.0f),
                          with_alpha(theme::u32(col(theme::kAccent)), 0.16f), 8.0f);
        ImFont* hf = fonts::current().heading;
        const ImVec2 isz = hf->CalcTextSizeA(hf->FontSize, FLT_MAX, 0.0f, icon.data(), icon.data() + icon.size());
        dl->AddText(hf, hf->FontSize,
                    ImVec2(ip.x + (28.0f - isz.x) * 0.5f, ip.y + (28.0f - hf->FontSize) * 0.5f - 1.0f),
                    theme::u32(col(theme::kAccent)), icon.data(), icon.data() + icon.size());
        ImGui::Dummy(ImVec2(28.0f, 28.0f));
        ImGui::SameLine(0, 12.0f);
    }

    ImGui::BeginGroup();
    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(label.data(), label.data() + label.size());
    ImGui::PopStyleColor();
    ImGui::PopFont();

    if (!badge_text.empty()) {
        ImGui::SameLine(0, 10.0f);
        badge(badge_text, theme::kAccent, theme::kAccentDim);
    }

    if (!desc.empty()) {
        body_text(desc, text_w, col(theme::kTextMuted));
    }
    ImGui::EndGroup();

    ImGui::SameLine(std::max(0.0f, content_w - toggle_w));
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
    const bool clicked = toggle_switch("##sw", value);

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    ImGui::PopID();

    return clicked;
}

// ── Info banner ──────────────────────────────────────────────────────────────

void infobar(std::string_view icon, std::string_view title, std::string_view message,
             const ImVec4* border_col) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const ImVec4 bar_col = border_col ? *border_col : col(theme::kInfo);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(bar_col.x, bar_col.y, bar_col.z, 0.075f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(bar_col.x, bar_col.y, bar_col.z, 0.30f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 11.0f));

    const std::string child_id = next_child_id("infobar");
    ImGui::BeginChild(child_id.c_str(), ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    const ImVec2 win_pos = ImGui::GetWindowPos();
    const ImVec2 win_sz = ImGui::GetWindowSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(win_pos, ImVec2(win_pos.x + 4.0f, win_pos.y + win_sz.y),
                      theme::u32(bar_col), theme::kCardRadius, ImDrawFlags_RoundCornersLeft);

    if (!icon.empty() || !title.empty()) {
        if (!icon.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, bar_col);
            ImGui::TextUnformatted(icon.data(), icon.data() + icon.size());
            ImGui::PopStyleColor();
            ImGui::SameLine(0, 8.0f);
        }
        if (!title.empty()) {
            ImGui::PushFont(fonts::current().heading);
            ImGui::PushStyleColor(ImGuiCol_Text, bar_col);
            ImGui::TextUnformatted(title.data(), title.data() + title.size());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
    }
    if (!message.empty()) {
        ImGui::PushFont(fonts::current().small_text);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 6.0f);
        ImGui::TextUnformatted(message.data(), message.data() + message.size());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

// ── Chip ─────────────────────────────────────────────────────────────────────

bool chip_button(std::string_view label, bool active) {
    const std::string lbl(label);
    ImFont* f = fonts::current().small_text ? fonts::current().small_text : ImGui::GetFont();
    const float fs = f->FontSize;
    const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, lbl.c_str());
    const ImVec2 sz(ts.x + 26.0f, fs + 14.0f);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(lbl.c_str());
    ImGui::InvisibleButton("##chip", sz);
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    ImGui::PopID();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 bg, border, tc;
    if (active) {
        bg = theme::u32(col(theme::kAccentDim));
        border = theme::u32(col(theme::kAccent));
        tc = theme::u32(col(theme::kAccent));
    } else {
        bg = theme::u32(col(hovered ? theme::kBgHover : theme::kInput));
        border = theme::u32(col(hovered ? theme::kAccent : theme::kBorder));
        tc = theme::u32(col(hovered ? theme::kTextPrimary : theme::kTextMuted));
    }
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), bg, sz.y * 0.5f);
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), border, sz.y * 0.5f, 0, 1.0f);
    dl->AddText(f, fs, ImVec2(p.x + 13.0f, p.y + (sz.y - fs) * 0.5f - 1.0f), tc, lbl.c_str());
    return clicked;
}

// ── Log console ──────────────────────────────────────────────────────────────

void log_console(App& app, float height) {
    const auto entries = app.log_snapshot();

    const ImGuiID id = ImGui::GetID("##logbody");
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kInput));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::BeginChild(id, ImVec2(0, height), ImGuiChildFlags_Borders);
    const bool was_at_bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 14.0f;

    ImGui::PushFont(fonts::current().mono_small);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 5.0f));

    const float wrap_x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    for (const auto& e : entries) {
        if (e.is_group_header) {
            ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kAccent));
            ImGui::TextUnformatted(("── " + e.text + " ──").c_str());
            ImGui::PopStyleColor();
            continue;
        }

        level_icon(e.level);
        ImGui::SameLine(0, 8.0f);

        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextDim));
        ImGui::TextUnformatted(e.timestamp.c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 8.0f);

        ImGui::PushStyleColor(ImGuiCol_Text, theme::level_color(e.level));
        ImGui::PushTextWrapPos(wrap_x);
        ImGui::TextUnformatted(e.text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    ImGui::PopStyleVar();
    ImGui::PopFont();

    if (app.log_auto_scroll() && was_at_bottom) {
        ImGui::SetScrollHereY(1.0f);
    }

    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

} // namespace glt::ui::widgets
