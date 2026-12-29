// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_logs.cpp — Activity & Logs (v3 style).
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/pages.hpp"

#include "glt/core/i18n.hpp"
#include "glt/core/log.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <cstdio>

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

} // namespace

void draw_logs(App& app) {
    theme::begin_page("##log_page");

    widgets::page_header(tr("Activity & Logs"),
                         tr("Every operation from all pages, with secrets stripped. Export a report "
                            "for support if something looks wrong."));

    static bool show_raw_logs = false;

    // ── Toolbar ────────────────────────────────────────────────────────────
    if (widgets::secondary_button(tr("Export diagnostic report"), "\uE74E", 232.0f, !app.busy(), 36.0f)) {
        app.export_report();
    }
    ImGui::SameLine(0, 10.0f);
    if (widgets::ghost_button(tr("Clear log"), "\uE74D", 128.0f, !app.busy(), 36.0f)) {
        app.clear_log();
    }
    ImGui::SameLine(0, 10.0f);
    if (widgets::ghost_button(tr("File info"), "\uE946", 118.0f, true, 36.0f)) {
        show_raw_logs = !show_raw_logs;
    }

    // Right-aligned auto-scroll switch (laid out from measured width)
    {
        ImFont* f = fonts::current().small_text;
        const char* label = tr("Auto-scroll");
        const float label_w = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.0f, label).x;
        const float group_w = 46.0f + 8.0f + label_w;
        const float avail = ImGui::GetContentRegionAvail().x;
        if (avail > group_w + 24.0f) {
            ImGui::SameLine(ImGui::GetCursorPosX() + avail - group_w - 4.0f);
            bool follow = app.log_auto_scroll();
            if (widgets::toggle_switch("##log_autoscroll", &follow)) app.set_log_auto_scroll(follow);
            ImGui::SameLine(0, 8.0f);
            ImGui::PushFont(f);
            ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
            ImGui::TextUnformatted(label);
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
    }

    ImGui::Dummy(ImVec2(0, 10));

    if (show_raw_logs) {
        theme::begin_card(tr("Log file info"));
        widgets::kv_row(tr("Log file"), str::to_utf8(glt::log::file_path()));
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%zu", app.log_count());
        widgets::kv_row(tr("Entries in buffer"), buf);
        widgets::kv_row(tr("Buffer cap"), "2000");
        theme::end_card();
        ImGui::Dummy(ImVec2(0, 10));
    }

    // ── Console ────────────────────────────────────────────────────────────
    const float height = std::max(140.0f, ImGui::GetContentRegionAvail().y - 8.0f);
    widgets::log_console(app, height);

    theme::end_page();
}

} // namespace glt::ui
