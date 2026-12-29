// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_vm_priority.cpp — live process priority content.
// Rendered both standalone (legacy entry) and inside Performance's tabs.
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/pages.hpp"

#include "glt/core/procs.hpp"
#include "glt/core/i18n.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

} // namespace

void draw_vm_priority_content(App& app) {
    theme::begin_card(tr("Live Process Priorities"), nullptr, true);
    widgets::help_marker(tr("Applies to RUNNING GameLoop processes only and resets when they "
                            "exit. VM engine (GameLoopEmulator / GLABoxHeadless / GameLoopVm) -> "
                            "High, helper services -> Above Normal, downloader -> Below Normal."));
    widgets::body_text(
        tr("Start GameLoop first, then queue this option. It never closes the emulator and "
           "does not require GameLoop to be shut down."),
        ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
    ImGui::Dummy(ImVec2(0, 8));

    for (const auto& def : fixes::for_page(fixes::Page::VmPriority)) {
        bool on = app.is_queued(def.key);
        std::string desc = std::string(tr(def.why.data()));
        if (!def.risk.empty()) {
            desc += "\n\nRisk: ";
            desc += tr(def.risk.data());
        }
        std::string badge = app.is_queued(def.key) ? tr("QUEUED") : std::string(tr("NO RESTART"));
        if (widgets::setting_row(std::to_string(static_cast<int>(def.key)).c_str(),
                                 "\uE713", tr(def.label.data()), desc, &on, badge)) {
            app.toggle_pending(def.key, on);
        }
    }

    if (app.pending_count() > 0) {
        ImGui::Dummy(ImVec2(0, 8));
        if (widgets::primary_button(tr("Apply Queued Priorities"), "\uE73E", 240.0f, !app.busy(), 38.0f)) {
            app.apply_all();
        }
    }
    theme::end_card();

    ImGui::Dummy(ImVec2(0, 12));

    theme::begin_card(tr("Running GameLoop Processes"));
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 120.0f);
    ImGui::BeginDisabled(app.busy());
    if (ImGui::SmallButton(tr("Refresh now"))) {
        app.refresh_dashboard();
    }
    ImGui::EndDisabled();

    const auto& procs = app.dashboard().procs;
    if (procs.empty()) {
        widgets::body_text(tr("No GameLoop processes are running. Launch GameLoop to see its VM "
                              "and renderer processes here."),
                           ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
    } else {
        if (ImGui::BeginTable("##proc_table", 3,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn(tr("Process"), ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGui::TableSetupColumn(tr("Memory"), ImGuiTableColumnFlags_WidthFixed, 110.0f);
            ImGui::TableHeadersRow();

            for (const auto& p : procs) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(str::to_utf8(p.name).c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%u", p.pid);
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%llu MB", static_cast<unsigned long long>(p.mem_kb / 1024));
            }
            ImGui::EndTable();
        }
    }
    theme::end_card();
}

void draw_vm_priority(App& app) {
    theme::begin_page("##vmp_scroll");
    draw_vm_priority_content(app);
    ImGui::Dummy(ImVec2(0, 12));
    theme::end_page();
}

} // namespace glt::ui
