// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/sidebar.cpp — Aurora navigation sidebar (v3 style).
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/sidebar.hpp"

#include "glt/core/i18n.hpp"
#include "glt/core/report.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/guide.hpp"
#include "glt/ui/icon.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

struct NavItem {
    Page page;
    const char* label;
    const char* glyph; // Segoe MDL2 Assets
};

constexpr NavItem kNav[] = {
    {Page::Dashboard,   "Overview",        "\uE80F"}, // ViewAll
    {Page::Keymaps,     "Keymaps",         "\uE8EC"}, // Keyboard
    {Page::Performance, "Performance",     "\uE945"}, // LightningBolt
    {Page::Network,     "Network",         "\uE12B"}, // World
    {Page::Backups,     "Backups",         "\uE74E"}, // Save
    {Page::Settings,    "Settings",        "\uE713"}, // Settings gear
    {Page::Logs,        "Activity & Logs", "\uE9D5"}, // Document
};

// Fallback only: used when the embedded icon resource could not be decoded
// into a texture. Normally the real icon (IDI_ICON1) is drawn instead.
void draw_brand_fallback(const ImVec2& top_left) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = top_left;
    const float s = 38.0f;
    dl->AddRectFilled(p, ImVec2(p.x + s, p.y + s), theme::u32(col(theme::kAccent)), 11.0f);
    dl->AddRectFilled(ImVec2(p.x + 1.0f, p.y + 1.0f), ImVec2(p.x + s - 1.0f, p.y + s * 0.52f),
                      IM_COL32(255, 255, 255, 40), 10.0f, ImDrawFlags_RoundCornersTop);
    dl->AddRect(p, ImVec2(p.x + s, p.y + s), IM_COL32(255, 255, 255, 60), 11.0f, 0, 1.0f);

    const ImVec2 c(p.x + s * 0.5f, p.y + s * 0.5f);
    const ImU32 white = theme::u32(col(theme::kOnAccent));
    const float R = 10.5f;
    const ImVec2 diamond[4] = {
        ImVec2(c.x, c.y - R), ImVec2(c.x + R, c.y),
        ImVec2(c.x, c.y + R), ImVec2(c.x - R, c.y),
    };
    dl->AddPolyline(diamond, 4, white, ImDrawFlags_Closed, 2.2f);
    // Inner solid diamond
    const float r2 = 4.6f;
    const ImVec2 inner[4] = {
        ImVec2(c.x, c.y - r2), ImVec2(c.x + r2, c.y),
        ImVec2(c.x, c.y + r2), ImVec2(c.x - r2, c.y),
    };
    dl->AddConvexPolyFilled(inner, 4, white);
    // Four corner triangles hugging the bounding square
    const float b = R;
    const float k = 5.2f;
    dl->AddTriangleFilled(ImVec2(c.x - b, c.y - b + k), ImVec2(c.x - b, c.y - b), ImVec2(c.x - b + k, c.y - b), white);
    dl->AddTriangleFilled(ImVec2(c.x + b - k, c.y - b), ImVec2(c.x + b, c.y - b), ImVec2(c.x + b, c.y - b + k), white);
    dl->AddTriangleFilled(ImVec2(c.x - b, c.y + b - k), ImVec2(c.x - b, c.y + b), ImVec2(c.x - b + k, c.y + b), white);
    dl->AddTriangleFilled(ImVec2(c.x + b - k, c.y + b), ImVec2(c.x + b, c.y + b), ImVec2(c.x + b, c.y + b - k), white);
}

bool nav_row(const NavItem& item, bool active, bool badge) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float h = 40.0f;

    ImGui::PushID(static_cast<int>(item.page));
    const ImGuiID row_id = ImGui::GetID("##nav");
    ImGui::InvisibleButton("##nav", ImVec2(avail.x, h));
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left) && ImGui::IsItemHovered();
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    // Smooth hover highlight
    float* hv = ImGui::GetStateStorage()->GetFloatRef(row_id, active ? 1.0f : 0.0f);
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);
    *hv += ((active || hovered ? 1.0f : 0.0f) - *hv) * std::clamp(dt * 16.0f, 0.0f, 1.0f);
    const float t = std::clamp(*hv, 0.0f, 1.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 accent_u32 = theme::u32(col(theme::kAccent));

    if (active) {
        dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + h),
                          theme::u32(ImVec4(theme::kAccent.r, theme::kAccent.g, theme::kAccent.b, 0.16f)),
                          9.0f);
        dl->AddRect(pos, ImVec2(pos.x + avail.x, pos.y + h),
                    theme::u32(ImVec4(theme::kAccent.r, theme::kAccent.g, theme::kAccent.b, 0.42f)),
                    9.0f, 0, 1.0f);
        dl->AddRectFilled(ImVec2(pos.x + 1.0f, pos.y + 9.0f), ImVec2(pos.x + 4.0f, pos.y + h - 9.0f),
                          accent_u32, 2.0f);
    } else if (t > 0.02f) {
        dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + h),
                          theme::u32(ImVec4(theme::kBgHover.r, theme::kBgHover.g, theme::kBgHover.b,
                                            0.85f * t)),
                          9.0f);
    }

    ImFont* icon_f = fonts::current().nav;
    ImFont* text_f = active ? fonts::current().nav_active : fonts::current().nav;
    if (!icon_f) icon_f = ImGui::GetFont();
    if (!text_f) text_f = ImGui::GetFont();

    const ImU32 icon_col = active ? accent_u32
                                  : theme::u32(col(hovered ? theme::kTextPrimary : theme::kTextMuted));
    const ImU32 text_col = active ? theme::u32(col(theme::kTextPrimary))
                                  : theme::u32(col(hovered ? theme::kTextPrimary : theme::kTextMuted));

    // Icon centred in a fixed 38px column, label left-aligned after it.
    const ImVec2 icon_sz = icon_f->CalcTextSizeA(icon_f->FontSize, FLT_MAX, 0.0f, item.glyph);
    dl->AddText(icon_f, icon_f->FontSize,
                ImVec2(pos.x + 12.0f + (22.0f - icon_sz.x) * 0.5f,
                       pos.y + (h - icon_f->FontSize) * 0.5f - 1.0f),
                icon_col, item.glyph);

    const char* label = tr(item.label);
    const float label_y = pos.y + (h - text_f->FontSize) * 0.5f - 1.0f;
    dl->AddText(text_f, text_f->FontSize, ImVec2(pos.x + 44.0f, label_y), text_col, label);

    if (badge) {
        dl->AddCircleFilled(ImVec2(pos.x + avail.x - 14.0f, pos.y + h * 0.5f), 4.0f, accent_u32, 16);
    }

    ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h + 2.0f));
    guide::set_anchor(("nav_" + std::to_string(static_cast<int>(item.page))).c_str(),
                      pos, ImVec2(pos.x + avail.x, pos.y + h));
    return clicked;
}

} // namespace

void draw_sidebar(App& app) {
    const float w = theme::kSidebarW;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, col(theme::kBgSidebar));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 16.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    ImGui::BeginChild("##sidebar", ImVec2(w, 0), ImGuiChildFlags_None);

    // ── Brand header: real app icon + name + version ───────────────────────
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float s = 38.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (const ImTextureID tex = icon::texture()) {
            dl->AddImage(tex, p, ImVec2(p.x + s, p.y + s));
        } else {
            draw_brand_fallback(p);
        }
        ImFont* title_f = fonts::current().heading;
        ImFont* sub_f = fonts::current().small_text;
        dl->AddText(title_f, title_f->FontSize, ImVec2(p.x + 48.0f, p.y + 1.0f),
                    theme::u32(col(theme::kTextPrimary)), "GameLoop Tuner");
        char sub[64];
        std::snprintf(sub, sizeof(sub), "v%s", report::kVersion);
        dl->AddText(sub_f, sub_f->FontSize, ImVec2(p.x + 48.0f, p.y + 23.0f),
                    theme::u32(col(theme::kTextDim)), sub);
        ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, 38.0f));
    }

    ImGui::Dummy(ImVec2(0, 10));

    // ── Section label ──────────────────────────────────────────────────────
    ImGui::PushFont(fonts::current().small_text);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextDim));
    ImGui::TextUnformatted("MENU");
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 2));

    // ── Navigation ─────────────────────────────────────────────────────────
    for (const auto& item : kNav) {
        const bool badge = item.page == Page::Settings && app.update().available &&
                           !app.update().busy;
        if (nav_row(item, app.page() == item.page, badge)) {
            app.show_page(item.page);
        }
    }

    // ── Bottom action stack (sized so nothing clips on short screens) ───────
    const int pending_n = app.pending_count();
    const float stack_h = pending_n > 0 ? 164.0f : 122.0f;
    const float remaining_y = ImGui::GetContentRegionAvail().y;
    if (remaining_y > stack_h) {
        ImGui::Dummy(ImVec2(0, remaining_y - stack_h));
    }

    // Quick Launch
    if (widgets::secondary_button(tr("Launch GameLoop"), "\uE768",
                                  ImGui::GetContentRegionAvail().x, !app.busy(), 36.0f)) {
        app.launch_gameloop();
    }

    ImGui::Dummy(ImVec2(0, 8));

    // Protection / monitor status chip (drawlist, exact metrics)
    {
        const DriftState state = app.drift_state();
        const theme::Rgb fg = state == DriftState::Stable  ? theme::kOk
                              : state == DriftState::Drifted ? theme::kWarn
                                                            : theme::kNeutral;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float h = 30.0f;
        ImGui::Dummy(ImVec2(avail.x, h));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + h),
                          theme::u32(ImVec4(fg.r, fg.g, fg.b, 0.11f)), 9.0f);
        dl->AddRect(pos, ImVec2(pos.x + avail.x, pos.y + h),
                    theme::u32(ImVec4(fg.r, fg.g, fg.b, 0.32f)), 9.0f, 0, 1.0f);
        dl->AddCircleFilled(ImVec2(pos.x + 16.0f, pos.y + h * 0.5f), 4.0f, theme::u32(col(fg)), 16);
        ImFont* f = fonts::current().small_text;
        dl->AddText(f, f->FontSize, ImVec2(pos.x + 28.0f, pos.y + (h - f->FontSize) * 0.5f - 1.0f),
                    theme::u32(col(fg)), drift_text(state).c_str());
    }

    ImGui::Dummy(ImVec2(0, 6));

    if (pending_n > 0) {
        char queued_buf[48];
        std::snprintf(queued_buf, sizeof(queued_buf), tr("Apply (%d queued)"), pending_n);
        if (widgets::primary_button(queued_buf, "\uE73E",
                                    ImGui::GetContentRegionAvail().x, !app.busy(), 38.0f)) {
            app.apply_all();
        }
        ImGui::Dummy(ImVec2(0, 4));
        if (widgets::ghost_button(tr("Cancel changes"), {}, ImGui::GetContentRegionAvail().x,
                                  !app.busy(), 30.0f)) {
            app.clear_pending();
        }
    } else {
        ImFont* f = fonts::current().small_text;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const bool dry = app.dry_run();
        const char* text = dry ? tr("Dry-run preview is ON") : tr("No pending changes");
        const ImU32 tc = dry ? theme::u32(col(theme::kWarn)) : theme::u32(col(theme::kTextDim));
        if (dry) {
            dl->AddCircleFilled(ImVec2(pos.x + 6.0f, pos.y + f->FontSize * 0.5f + 2.0f), 3.2f, tc, 12);
            dl->AddText(f, f->FontSize, ImVec2(pos.x + 16.0f, pos.y + 1.0f), tc, text);
        } else {
            dl->AddText(f, f->FontSize, ImVec2(pos.x + 2.0f, pos.y + 1.0f), tc, text);
        }
        ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, f->FontSize + 4.0f));
    }

    ImGui::EndChild();

    // Hairline divider between the flush sidebar and the page canvas.
    {
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const float win_h = ImGui::GetWindowHeight();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(win_pos.x + w - 0.5f, win_pos.y),
                                            ImVec2(win_pos.x + w - 0.5f, win_pos.y + win_h),
                                            theme::u32(col(theme::kBorder)), 1.0f);
    }

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

} // namespace glt::ui
