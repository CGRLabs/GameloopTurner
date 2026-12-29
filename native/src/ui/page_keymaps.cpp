// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_keymaps.cpp — Keymaps page with smart "already fixed" detection.
//
// When protection is fully active (flat active layout + read-only smk.conf +
// trigger templates removed + local template pack quarantined) the page clearly
// says so and does NOT ask the user to run the fix again. If anything reverts,
// it flips back to the one-click fix automatically.
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/pages.hpp"

#include "glt/core/i18n.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/guide.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <cstdio>
#include <string>

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

bool g_advanced_open = false;

struct KeymapSummary {
    std::string mode = "?";
    std::string name = "?";
    int rules = -1;
    bool found = false;
};

KeymapSummary summarize(const App::Dashboard& d) {
    KeymapSummary ks;
    ks.mode = d.lastmodeid.value_or("?");
    for (const auto& s : d.solutions) {
        if (s.mode != ks.mode) continue;
        const bool is_active = d.active_solution && s.sol == *d.active_solution;
        if (is_active || !ks.found) {
            ks.name = s.name;
            ks.rules = s.rule_count;
            ks.found = true;
        }
        if (is_active) break;
    }
    return ks;
}

void check_row(const char* text, const char* detail, bool ok) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float line_h = ImGui::GetTextLineHeight();
    const theme::Rgb c = ok ? theme::kOk : theme::kWarn;
    // Small status circle
    const ImVec2 mid(p.x + 9.0f, p.y + line_h * 0.5f + 1.0f);
    dl->AddCircleFilled(mid, 9.0f, theme::u32(ImVec4(c.r, c.g, c.b, 0.16f)), 20);
    dl->AddCircle(mid, 9.0f, theme::u32(ImVec4(c.r, c.g, c.b, 0.65f)), 20, 1.2f);
    ImFont* sym = fonts::current().small_text;
    const char* mark = ok ? "\xE2\x9C\x93" : "!"; // ✓ / !
    const ImVec2 msz = sym->CalcTextSizeA(sym->FontSize, FLT_MAX, 0.0f, mark);
    dl->AddText(sym, sym->FontSize,
                ImVec2(mid.x - msz.x * 0.5f, mid.y - sym->FontSize * 0.5f - 1.0f),
                theme::u32(col(c)), mark);

    ImGui::Dummy(ImVec2(26.0f, line_h + 2.0f));
    ImGui::SameLine(0, 8.0f);
    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (detail && *detail) {
        ImGui::SameLine(0, 8.0f);
        ImGui::PushFont(fonts::current().small_text);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextDim));
        ImGui::TextUnformatted(detail);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
}

void keymap_state_card(App& app, const KeymapSummary& ks) {
    const auto& d = app.dashboard();

    theme::begin_card(tr("Live Keymap State"));
    widgets::help_marker(tr("Read live from Configs.db: the active mode and layout, how "
                            "many switch rules it carries, and how many jump-trigger Tex "
                            "templates the engine can use to change the layout."));

    widgets::kv_row(tr("Current mode"), ks.mode);
    widgets::kv_row(tr("Current layout"), ks.name);
    const ImVec4 rule_col = ks.rules == 0 ? col(theme::kOk) : col(theme::kWarn);
    widgets::kv_row(tr("Smart rules"),
                    ks.found ? (std::to_string(ks.rules) +
                                (ks.rules == 0 ? std::string("  (") + tr("flat — keys stay fixed") + ")"
                                               : std::string("  (") + tr("can switch by scene") + ")"))
                             : std::string("-"),
                    ks.found ? &rule_col : nullptr);

    int layouts = 0;
    for (const auto& s : d.solutions) if (s.mode == ks.mode) ++layouts;
    widgets::kv_row(tr("Saved layouts"), std::to_string(layouts));
    widgets::kv_row(tr("Scene triggers"),
                    std::to_string(d.jump_tex_ids.size()) + " " + tr("screen template(s)"));

    const ImVec4 lock_col = d.smk_readonly ? col(theme::kOk) : col(theme::kWarn);
    widgets::kv_row(tr("Template file lock"),
                    d.smk_readonly ? tr("locked read-only") : tr("writable — can be restored by GameLoop"),
                    &lock_col);
    const ImVec4 trig_col = d.smk_triggers_clean ? col(theme::kOk) : col(theme::kWarn);
    widgets::kv_row(tr("Trigger templates"),
                    d.smk_triggers_clean ? tr("removed from smk.conf") : tr("still present"), &trig_col);
    const ImVec4 ano_col = col(theme::kTextMuted);
    widgets::kv_row(tr("ano_tmp cache"),
                    d.ano_tmp_clean ? tr("quarantined") : tr("recreated by GameLoop (harmless while locked)"),
                    &ano_col);

    theme::end_card();
}

void protected_hero(App& app, const KeymapSummary& ks) {
    // Custom green-bordered card for the "already fixed" state.
    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImVec4(theme::kBgCard.r + 0.012f, theme::kBgCard.g + 0.030f,
                                 theme::kBgCard.b + 0.018f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(theme::kOk.r, theme::kOk.g, theme::kOk.b, 0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.6f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 16.0f));
    ImGui::BeginChild("##km_protected_hero", ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    ImGui::PushFont(fonts::current().title);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Keymap already fixed"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SameLine(0, 14.0f);
    widgets::badge(tr("PROTECTED"), theme::kOk, theme::kOkBg, true);

    ImGui::Dummy(ImVec2(0, 4));
    widgets::body_text(
        tr("Auto-switch protection is active — you do not need to run the fix again. "
           "Your layout is locked and GameLoop cannot swap keys mid-match."),
        ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));

    ImGui::Dummy(ImVec2(0, 8));

    char layout_detail[160];
    std::snprintf(layout_detail, sizeof(layout_detail), "%s  \xE2\x80\xA2  0 %s",
                  ks.name.c_str(), tr("smart rules"));
    check_row(tr("Active layout is flat & pinned"), layout_detail, true);
    check_row(tr("No scene trigger templates in smk.conf"), "", app.dashboard().smk_triggers_clean);
    check_row(tr("smk.conf locked read-only (durable kill-switch)"), "", app.dashboard().smk_readonly);

    ImGui::Dummy(ImVec2(0, 6));
    widgets::body_text(
        tr("Nothing to do. GameLoop may recreate its cache files in ano_tmp — that is harmless while "
           "smk.conf stays read-only. If an update ever unlocks it, this page automatically flips "
           "back to \"Protection needed\"."),
        ImGui::GetContentRegionAvail().x, col(theme::kTextDim));

    ImGui::Dummy(ImVec2(0, 10));
    if (widgets::secondary_button(tr("Refresh status"), "\uE72C", 170.0f, !app.busy(), 34.0f)) {
        app.refresh_dashboard();
    }
    ImGui::SameLine(0, 10.0f);
    if (widgets::ghost_button(tr("Open backups"), "\uE74E", 150.0f, !app.busy(), 34.0f)) {
        app.show_page(Page::Backups);
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    guide::set_anchor("keymaps_hero", ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void fix_hero(App& app) {
    theme::begin_card(nullptr, nullptr, true);
    ImGui::PushFont(fonts::current().heading);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kAccent));
    ImGui::TextUnformatted("\xE2\x98\x85  ");
    ImGui::SameLine(0, 0.0f);
    ImGui::TextUnformatted(tr("Auto-Switch Protection Needed"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SameLine(0, 12.0f);
    widgets::badge(tr("ACTION NEEDED"), theme::kWarn, theme::kWarnBg, true);

    ImGui::Dummy(ImVec2(0, 6));
    widgets::body_text(
        tr("Pins your current layout flat (0 rules), removes the scene-detection trigger templates "
           "from both Configs.db and smk.conf, locks smk.conf read-only, and quarantines the local "
           "template pack. Every write is backed up first and verified afterwards."),
        ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));

    ImGui::Dummy(ImVec2(0, 12));
    const char* cta = app.dry_run() ? tr("Preview Fix (Dry-run)") : tr("Fix Keymaps Now");
    if (widgets::primary_button(cta, "\uE8EC", 230.0f, !app.busy(), 40.0f)) {
        app.quick_apply_fix(fixes::Key::AutoSwitch);
    }

    ImGui::Dummy(ImVec2(0, 6));
    widgets::body_text(
        app.dry_run()
            ? std::string(tr("Dry-run preview is ON: this only logs what would happen."))
            : std::string(tr("If GameLoop is running, the tuner asks before closing it. "
                             "Relaunch GameLoop afterwards so the fix takes effect.")),
        ImGui::GetContentRegionAvail().x, col(theme::kTextDim));
    theme::end_card();
    guide::set_anchor("keymaps_hero", ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

} // namespace

void draw_keymaps(App& app) {
    theme::begin_page("##km_scroll");

    const auto& d = app.dashboard();
    const KeymapSummary ks = summarize(d);
    const bool protected_state = d.keymap_protected;

    widgets::page_header(
        tr("Keymap Protection"),
        protected_state
            ? tr("Everything is already set up. No action is needed unless something changes.")
            : tr("Stop GameLoop from changing your key layout by itself. One click fixes and locks it."));

    if (protected_state) {
        protected_hero(app, ks);
    } else {
        fix_hero(app);
    }

    ImGui::Dummy(ImVec2(0, 10));
    keymap_state_card(app, ks);
    ImGui::Dummy(ImVec2(0, 10));

    if (app.pending_count() > 0) {
        theme::begin_card(tr("Queued Changes"));
        widgets::body_text(tr("You have queued options waiting for Apply All."),
                           ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
        ImGui::Dummy(ImVec2(0, 8));
        if (widgets::primary_button(tr("Apply All Queued"), "\uE73E", 220.0f, !app.busy(), 38.0f)) {
            app.apply_all();
        }
        ImGui::SameLine(0, 10.0f);
        if (widgets::ghost_button(tr("Cancel queued"), {}, 150.0f, !app.busy(), 38.0f)) {
            app.clear_pending();
        }
        theme::end_card();
        ImGui::Dummy(ImVec2(0, 12));
    }

    // ── Advanced / troubleshooting ─────────────────────────────────────────
    if (widgets::collapsible(tr("Advanced & Troubleshooting"), &g_advanced_open)) {
        ImGui::Dummy(ImVec2(0, 10));
        widgets::body_text(
            tr("Normally you never need these. Use 'Re-apply protection anyway' only if you "
               "restored an older backup, edited smk.conf manually, or suspect the detection is "
               "out of date (for example right after a GameLoop update)."),
            ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
        ImGui::Dummy(ImVec2(0, 8));

        if (widgets::secondary_button(tr("Re-apply protection anyway"), "\uE72C", 270.0f,
                                      !app.busy(), 36.0f)) {
            app.ask(tr("Re-run the auto-switch protection chain even though it already looks "
                       "fixed?\n\nGameLoop may be closed if it is running. This is normally not needed."),
                    [&app](bool yes) {
                        if (yes) app.reapply_protection();
                    });
        }

        // Individual non-hero fixes (if this build ever adds them).
        const auto defs = fixes::for_page(fixes::Page::Keymaps);
        bool any_extra = false;
        for (const auto& def : defs) if (!def.star) any_extra = true;
        if (any_extra) {
            ImGui::Dummy(ImVec2(0, 10));
            for (const auto& def : defs) {
                if (def.star) continue;
                bool on = app.is_queued(def.key);
                std::string desc = std::string(tr(def.why.data()));
                if (!def.risk.empty()) {
                    desc += "\n\n";
                    desc += tr("Risk: ");
                    desc += tr(def.risk.data());
                }
                std::string badge = app.is_applied(def.key) ? tr("ACTIVE ON PC") : std::string();
                if (on && !badge.empty()) badge = tr("QUEUED");
                if (widgets::setting_row(std::to_string(static_cast<int>(def.key)).c_str(),
                                         "\uE713", tr(def.label.data()), desc, &on, badge)) {
                    app.toggle_pending(def.key, on);
                }
                ImGui::Dummy(ImVec2(0, 6));
            }
        }
    }

    ImGui::Dummy(ImVec2(0, 16));
    theme::end_page();
}

} // namespace glt::ui
