// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/sidebar.cpp — Windows 11 Navigation Sidebar
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/sidebar.hpp"

#include "glt/core/i18n.hpp"
#include "glt/core/report.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

struct NavItem {
    Page page;
    const char* label;
    const char* glyph;
};

// Segoe MDL2 Assets glyphs (Private Use Area, already merged into the atlas).
//
// The previous entries were astral-plane emoji (U+1F300 block). They rendered
// as '?' because kGlyphRanges stops at 0x2BFF — the astral blocks were never
// rasterised, so ImGui substituted its fallback glyph. MDL2 is a monochrome
// icon font that ships with Windows, lives in 0xE000-0xF8FF (covered), and is
// what the Windows 11 look actually calls for.
constexpr NavItem kNav[] = {
    {Page::Dashboard,   "Dashboard",            "\uE80F"}, // ViewAll
    {Page::Keymaps,     "Keymap Fix",           "\uE8EC"}, // Keyboard
    {Page::Performance, "Performance",          "\uE945"}, // LightningBolt
    {Page::VmPriority,  "VM & Priority",        "\uE713"}, // Settings
    {Page::Network,     "Network & Servers",    "\uE12B"}, // World
    {Page::Backups,     "Backups",              "\uE74E"}, // Save
    {Page::Logs,        "Diagnostics & Logs",   "\uE9D5"}, // Document
    {Page::About,       "About",                "\uE946"}, // Info
};

bool nav_row(App& app, const NavItem& item, bool active, bool badge) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float h = 38.0f;

    ImGui::PushID(static_cast<int>(item.page));
    ImGui::InvisibleButton("##nav", ImVec2(avail.x, h));
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) {
        // Windows 11 Left accent indicator bar + card fill
        dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + h),
                          theme::u32(col(theme::kBgActive)), theme::kCardRadius);
        dl->AddRectFilled(ImVec2(pos.x + 1.0f, pos.y + 7.0f),
                          ImVec2(pos.x + 3.5f, pos.y + h - 7.0f),
                          theme::u32(col(theme::kAccent)), 2.0f);
    } else if (hovered) {
        dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + h),
                          theme::u32(col(theme::kBgHover)), theme::kCardRadius);
    }

    ImGui::SetCursorScreenPos(
        ImVec2(pos.x + 14.0f, pos.y + (h - ImGui::GetTextLineHeight()) * 0.5f));

    ImGui::PushFont(active ? fonts::current().nav_active : fonts::current().nav);
    ImGui::PushStyleColor(ImGuiCol_Text,
                          active ? col(theme::kTextPrimary) : col(theme::kTextMuted));
    ImGui::TextUnformatted(item.glyph);
    ImGui::SameLine(0, 10.0f);
    ImGui::TextUnformatted(tr(item.label));
    ImGui::PopStyleColor();
    ImGui::PopFont();

    // Amber update dot: an unobtrusive "the About page has something for you"
    // marker that survives language switching and long translated labels.
    if (badge) {
        dl->AddCircleFilled(ImVec2(pos.x + avail.x - 12.0f, pos.y + h * 0.5f), 4.0f,
                            theme::u32(col(theme::kAccent)));
    }

    ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h));
    return clicked;
}

} // namespace

void draw_sidebar(App& app) {
    const float w = theme::kSidebarW;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, col(theme::kBgSidebar));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    ImGui::BeginChild("##sidebar", ImVec2(w, 0), ImGuiChildFlags_Borders);

    // ── App Brand Header ───────────────────────────────────────────────────
    ImGui::PushFont(fonts::current().app_title);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted("GameLoop Tuner");
    ImGui::PopStyleColor();
    ImGui::PopFont();

    ImGui::PushFont(fonts::current().small_text);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextDim));
    ImGui::Text("v%s  \xE2\x80\xA2  Windows 10/11", report::kVersion);
    ImGui::PopStyleColor();
    ImGui::PopFont();

    ImGui::Dummy(ImVec2(0, 8));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 6));

    // ── Navigation ─────────────────────────────────────────────────────────
    for (const auto& item : kNav) {
        const bool badge = item.page == Page::About && app.update().available &&
                           !app.update().busy;
        if (nav_row(app, item, app.page() == item.page, badge)) {
            app.show_page(item.page);
        }
    }

    // ── Spacer: pushes the action stack to the bottom ──────────────────────
    const float remaining_y = ImGui::GetContentRegionAvail().y;
    if (remaining_y > 120.0f) {
        ImGui::Dummy(ImVec2(0, remaining_y - 120.0f));
    }

    // ── Quick Launch Button ────────────────────────────────────────────────
    {
        const bool can_launch = !app.busy();
        ImGui::BeginDisabled(!can_launch);
        ImGui::PushStyleColor(ImGuiCol_Button, col(theme::kBgHover));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col(theme::kBgActive));
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, theme::kCardRadius);
        const std::string launch_label =
            std::string("\xE2\x96\xB6  ") + tr("Launch GameLoop");
        if (ImGui::Button(launch_label.c_str(), ImVec2(ImGui::GetContentRegionAvail().x, 28.0f))) {
            app.launch_gameloop();
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
    }

    ImGui::Dummy(ImVec2(0, 4));

    // ── Drift Badge ────────────────────────────────────────────────────────
    {
        const DriftState state = app.drift_state();
        const ImVec4 fg = state == DriftState::Stable  ? col(theme::kOk)
                          : state == DriftState::Drifted ? col(theme::kWarn)
                                                        : col(theme::kNeutral);
        const ImVec4 bg = state == DriftState::Stable  ? col(theme::kOkBg)
                          : state == DriftState::Drifted ? col(theme::kWarnBg)
                                                        : col(theme::kBgHover);

        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float h = 26.0f;
        ImGui::Dummy(ImVec2(avail.x, h));

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + h), theme::u32(bg), theme::kCardRadius);

        ImGui::SetCursorScreenPos(ImVec2(pos.x + 8.0f, pos.y + (h - ImGui::GetTextLineHeight()) * 0.5f));
        widgets::status_dot(fg, 6.0f);
        ImGui::SameLine();
        ImGui::PushFont(fonts::current().small_text);
        ImGui::PushStyleColor(ImGuiCol_Text, fg);
        const std::string drift_label = drift_text(state);
        ImGui::TextUnformatted(drift_label.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    ImGui::Dummy(ImVec2(0, 4));

    // ── Apply / Cancel Buttons (only when changes are pending) ─────────────
    {
        const int n = app.pending_count();
        if (n > 0) {
            char queued_buf[48];
            std::snprintf(queued_buf, sizeof(queued_buf), tr("Apply (%d queued)"), n);
            const std::string label = std::string("\xE2\x9C\x93  ") + queued_buf;

            const bool enabled = !app.busy();
            if (widgets::action_button(label.c_str(), enabled, col(theme::kAccent))) {
                app.apply_all();
            }

            ImGui::Dummy(ImVec2(0, 4));

            ImGui::PushStyleColor(ImGuiCol_Button, col(theme::kBgHover));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col(theme::kBgActive));
            ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, theme::kCardRadius);
            if (ImGui::Button(tr("Cancel changes"), ImVec2(ImGui::GetContentRegionAvail().x, 26.0f))) {
                app.clear_pending();
                app.log("Pending changes cleared.", log::Level::Info);
            }
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(3);
        } else {
            ImGui::PushFont(fonts::current().small_text);
            ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextDim));
            ImGui::TextUnformatted(tr("No pending changes."));
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

} // namespace glt::ui