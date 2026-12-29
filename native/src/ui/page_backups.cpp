// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_backups.cpp — Quick backups + full bundle (.gltbak) tabs (v3).
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/pages.hpp"

#include "glt/core/db.hpp"
#include "glt/core/i18n.hpp"
#include "glt/core/paths.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/guide.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

void backup_row(App& app, const backups::BackupEntry& b, std::size_t index) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float h = 48.0f;
    const float btn_w = 96.0f;

    ImGui::PushID(static_cast<int>(index));
    ImGui::InvisibleButton("##row", ImVec2(avail.x, h));
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered) {
        dl->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + h), theme::u32(col(theme::kBgHover)), 8.0f);
    }
    // Subtle row divider at the bottom
    dl->AddLine(ImVec2(pos.x + 8.0f, pos.y + h - 0.5f), ImVec2(pos.x + avail.x - 8.0f, pos.y + h - 0.5f),
                theme::u32(col(theme::kBorder)), 1.0f);

    const bool is_db = b.kind == "db";
    const char* tag = is_db ? "DATABASE" : "SMK.CONF";
    ImFont* tag_f = fonts::current().small_text;
    const ImVec2 tag_sz = tag_f->CalcTextSizeA(tag_f->FontSize, FLT_MAX, 0.0f, tag);
    const float tag_w = tag_sz.x + 18.0f;
    const float tag_h = tag_sz.y + 8.0f;
    const ImVec2 tag_pos(pos.x + 10.0f, pos.y + (h - tag_h) * 0.5f);
    const theme::Rgb tag_rgb = is_db ? theme::kInfo : theme::kAccent;
    dl->AddRectFilled(tag_pos, ImVec2(tag_pos.x + tag_w, tag_pos.y + tag_h),
                      theme::u32(ImVec4(tag_rgb.r, tag_rgb.g, tag_rgb.b, 0.15f)), 6.0f);
    dl->AddText(tag_f, tag_f->FontSize, ImVec2(tag_pos.x + 9.0f, tag_pos.y + 4.0f - 1.0f),
                theme::u32(col(tag_rgb)), tag);

    // Filename
    ImFont* mono = fonts::current().mono_small;
    const float name_x = tag_pos.x + tag_w + 12.0f;
    dl->AddText(mono, mono->FontSize, ImVec2(name_x, pos.y + (h - mono->FontSize) * 0.5f - 1.0f),
                theme::u32(col(theme::kTextPrimary)), str::to_utf8(b.filename).c_str());

    // Size, right-aligned before the Restore button
    char size[40];
    std::snprintf(size, sizeof(size), "%llu KB", static_cast<unsigned long long>(b.bytes / 1024));
    ImFont* sf = fonts::current().small_text;
    const ImVec2 ssz = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, size);
    dl->AddText(sf, sf->FontSize,
                ImVec2(pos.x + avail.x - btn_w - 16.0f - ssz.x, pos.y + (h - sf->FontSize) * 0.5f - 1.0f),
                theme::u32(col(theme::kTextDim)), size);

    // Restore button (real interactive widget placed at the row's right edge)
    ImGui::SetCursorScreenPos(ImVec2(pos.x + avail.x - btn_w - 4.0f, pos.y + (h - 30.0f) * 0.5f));
    ImGui::PushID(static_cast<int>(index) + 100000);
    if (widgets::secondary_button(tr("Restore"), {}, btn_w - 4.0f, !app.busy(), 30.0f)) {
        app.restore_backup(index);
    }
    ImGui::PopID();

    ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h));
}

} // namespace

void draw_backups(App& app) {
    theme::begin_page("##bak_scroll");

    widgets::page_header(tr("Backups"),
                         tr("Timestamped Configs.db and smk.conf snapshots plus full .gltbak bundles. "
                            "Restore any snapshot to undo changes."));

    static int tab = 0;
    const char* tabs[] = {tr("Quick Backups"), tr("Full Bundle (.gltbak)")};
    (void)widgets::segmented_tabs("backup_tabs", tabs, 2, &tab);
    guide::set_anchor("backups_tabs", ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    ImGui::Dummy(ImVec2(0, 14));

    if (tab == 0) {
        // ── Actions ────────────────────────────────────────────────────────
        if (widgets::primary_button(tr("Backup Now"), "\uE74E", 190.0f, !app.busy(), 38.0f)) {
            app.create_quick_backup();
        }
        ImGui::SameLine(0, 10.0f);
        if (widgets::secondary_button(tr("Refresh"), "\uE72C", 130.0f, !app.busy(), 38.0f)) {
            app.refresh_backups();
        }
        ImGui::SameLine(0, 10.0f);
        const std::wstring db_dir = paths::db_dir();
        if (widgets::ghost_button(tr("Open backup folder"), "\uE838", 190.0f, !db_dir.empty(), 38.0f)) {
            ::ShellExecuteW(nullptr, L"open", L"explorer.exe", db_dir.c_str(), nullptr, SW_SHOW);
        }

        ImGui::Dummy(ImVec2(0, 12));
        if (widgets::secondary_button(tr("Restore original settings"), "\uE72C", 250.0f,
                                      !app.busy() && app.baseline_ready(), 36.0f)) {
            app.restore_baseline();
        }
        ImGui::SameLine(0, 10.0f);
        widgets::body_text(
            tr("Returns keymap, performance and VM settings to the first-run restore point."),
            ImGui::GetContentRegionAvail().x, col(theme::kTextDim));
        ImGui::Dummy(ImVec2(0, 12));

        // ── List ───────────────────────────────────────────────────────────
        theme::begin_card(nullptr);
        const auto& list = app.backups();

        ImGui::PushFont(fonts::current().body);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
        ImGui::TextUnformatted(tr("Available snapshots"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::SameLine(0, 10.0f);
        char count_buf[32];
        std::snprintf(count_buf, sizeof(count_buf), "%d", static_cast<int>(list.size()));
        widgets::badge(count_buf, theme::kTextMuted, theme::kBorder);
        ImGui::Dummy(ImVec2(0, 6));

        if (list.empty()) {
            widgets::body_text(tr("No backups yet. Click 'Backup Now' to snapshot both Configs.db and "
                                  "smk.conf together — applying any fix also creates backups automatically."),
                               ImGui::GetContentRegionAvail().x, col(theme::kTextDim));
        } else {
            for (auto it = list.rbegin(); it != list.rend(); ++it) {
                // Reverse iterator -> underlying index (N-1 for rbegin()).
                const auto index = static_cast<std::size_t>(
                    std::distance(list.begin(), it.base())) - 1u;
                backup_row(app, *it, index);
            }
        }
        theme::end_card();

        ImGui::Dummy(ImVec2(0, 10));
        static bool show_raw_bak = false;
        if (widgets::collapsible(tr("Raw backup paths"), &show_raw_bak)) {
            ImGui::Dummy(ImVec2(0, 8));
            if (app.backups().empty()) {
                widgets::body_text(tr("No backups to list."), ImGui::GetContentRegionAvail().x,
                                   col(theme::kTextDim));
            } else {
                theme::begin_card(nullptr);
                ImGui::PushFont(fonts::current().mono_small);
                for (const auto& b : app.backups()) {
                    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextDim));
                    ImGui::TextWrapped("%s  %llu B  (%s)", str::to_utf8(b.path).c_str(),
                                       static_cast<unsigned long long>(b.bytes), b.kind.c_str());
                    ImGui::PopStyleColor();
                }
                ImGui::PopFont();
                theme::end_card();
            }
        }
    } else {
        draw_backup_bundle_content(app);
    }

    ImGui::Dummy(ImVec2(0, 16));
    theme::end_page();
}

} // namespace glt::ui
