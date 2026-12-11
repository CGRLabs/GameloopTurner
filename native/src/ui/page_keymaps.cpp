// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_keymaps.cpp — the Keymaps page.
//
// Ported from pages.py::FixPage for tabname='Keymaps': the starred fullchain
// fix renders as an amber-ringed hero card, and everything else collapses into
// an "Advanced options" expander, which is the exact split the Python build
// used. The reason for that split is worth keeping: fullchain is the only fix a
// user should need, and eight checkboxes side by side actively discourage
// finding it.
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/pages.hpp"

#include "glt/core/i18n.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

// Expander state. There is exactly one App per process, so a function-local is
// the right lifetime — and it is far clearer than round-tripping the value
// through ImGui's internal storage.
bool g_advanced_open = false;

void fix_row(App& app, const fixes::Def& def, bool hero) {
    bool on = app.is_pending(def.key);
    const std::string badge =
        hero ? (std::string("\xE2\x98\x85 ") + tr("RECOMMENDED")) : std::string();
    const char* icon = hero ? "\uE8EC" : "\uE713";

    std::string desc = std::string(tr(def.why.data()));
    if (!def.risk.empty()) {
        desc += "\n\n";
        desc += tr("Risk: ");
        desc += tr(def.risk.data());
    }

    if (widgets::setting_row(std::to_string(static_cast<int>(def.key)).c_str(),
                             icon, tr(def.label.data()), desc, &on,
                             badge.empty() ? nullptr : badge.c_str())) {
        app.toggle_pending(def.key, on);
    }
}

// What the engine currently has active, read live from the dashboard snapshot.
void keymap_state_card(App& app) {
    const auto& d = app.dashboard();
    const std::string lm = d.lastmodeid.value_or("?");

    theme::begin_card(tr("Live Keymap State"));
    widgets::help_marker(tr("Read live from Configs.db: the active mode and layout, how "
                            "many switch rules it carries, and how many jump-trigger Tex "
                            "templates the engine can use to change the layout."));

    widgets::kv_row(tr("Current mode"), lm);

    std::string name = "-", rules = "-";
    for (const auto& s : d.solutions) {
        if (s.mode != lm) continue;
        const bool is_active = d.active_solution && s.sol == *d.active_solution;
        if (is_active || name == "-") {
            name = s.name;
            rules = std::to_string(s.rule_count);
        }
        if (is_active) break;
    }
    widgets::kv_row(tr("Current layout"), name);
    widgets::kv_row(tr("Smart rules"), rules);

    int layouts = 0;
    for (const auto& s : d.solutions) {
        if (s.mode == lm) ++layouts;
    }
    widgets::kv_row(tr("Saved layouts"), std::to_string(layouts));

    widgets::kv_row(tr("Scene triggers"),
                    std::to_string(d.jump_tex_ids.size()) + " " + tr("screen template(s)"));
    widgets::kv_row(tr("Template lock"), d.smk_readonly ? tr("locked") : tr("writable"));

    theme::end_card();
    ImGui::Dummy(ImVec2(0, 10));
}

} // namespace

void draw_keymaps(App& app) {
    theme::push_transparent();
    ImGui::BeginChild("##km_page", ImVec2(0, 0), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::BeginChild("##km_scroll", ImVec2(0, 0), ImGuiChildFlags_None);
    theme::pop_transparent();

    widgets::page_header(
        tr("Keymap Fix"),
        tr("Stop GameLoop from changing your key layout by itself, and check the live keymap state."));

    const auto defs = fixes::for_page(fixes::Page::Keymaps);

    // Hero first.
    for (const auto& def : defs) {
        if (def.star) {
            fix_row(app, def, true);
            ImGui::Dummy(ImVec2(0, 4));
        }
    }

    keymap_state_card(app);

    // The rest, behind an expander - only when there is something in it.
    bool any_advanced = false;
    for (const auto& def : defs) {
        if (!def.star) any_advanced = true;
    }
    if (any_advanced && widgets::collapsible(tr("Advanced Keymap Options"), &g_advanced_open)) {
        for (const auto& def : defs) {
            if (def.star) continue;
            fix_row(app, def, false);
            ImGui::Dummy(ImVec2(0, 4));
        }
    }

    ImGui::Dummy(ImVec2(0, 12));
    ImGui::EndChild();
    ImGui::EndChild();
}

} // namespace glt::ui