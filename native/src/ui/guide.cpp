#include "glt/ui/guide.hpp"

#include "glt/core/settings.hpp"
#include "glt/ui/app.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace glt::ui::guide {
namespace {

struct Anchor {
    ImVec2 min{};
    ImVec2 max{};
    bool valid = false;
};

std::unordered_map<std::string, Anchor> g_anchors;
State g_state;

struct Step {
    Page page;
    const char* anchor;
    const char* title;
    const char* body;
};

 constexpr Step kSteps[] = {
    {Page::Dashboard, "overview_hero", "Start here: protection status",
     "This card tells you whether your keymap is already fixed. When it says so, "
     "nothing needs to be done and the tuner will not run the fix again. If "
     "GameLoop ever changes your layout back, this card flips to a one-click fix."},
    {Page::Dashboard, "restore_point", "Your safety net",
     "A copy of your original settings was saved when the tuner first opened. "
     "Press \"Restore original settings\" any time to go back. The confirmation "
     "lists exactly what is restored and what is not covered."},
    {Page::Keymaps, "keymaps_hero", "Keymap protection",
     "When protection is active, this page says so and does not ask you to redo "
     "anything. If a GameLoop update unlocks or reverts a layer, the one-click "
     "fix appears here again."},
    {Page::Performance, "clarity", "Performance and clarity",
     "Clarity shows GameLoop's real value: Auto, 4K, 2K, 1080p, 900p or 720p. "
     "Choose a different value and Apply appears immediately; clicking the live "
     "value clears the pending change. VM CPU and RAM sliders work the same way."},
    {Page::Settings, "locations", "GameLoop location",
     "If GameLoop is installed on another drive or folder, set it here. "
     "Auto-detection covers most installs, and an explicit path never silently "
     "falls back to a different copy."},
    {Page::Backups, "backups_tabs", "Backups and restore",
     "Quick backups snapshot Configs.db and smk.conf. Full bundles (.gltbak) "
     "also capture registry settings. Your first-run restore point stays here."},
};
constexpr int kStepCount = static_cast<int>(sizeof(kSteps) / sizeof(kSteps[0]));

ImVec2 clamp2(ImVec2 v, ImVec2 lo, ImVec2 hi) {
    return ImVec2(std::clamp(v.x, lo.x, hi.x), std::clamp(v.y, lo.y, hi.y));
}

// Word-wrap using the exact font metrics so the guide card sizes itself.
std::vector<std::string> wrap_text(ImFont* font, float font_size, const std::string& text,
                                   float max_w) {
    std::vector<std::string> lines;
    std::string cur;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i] == '\n') {
            lines.push_back(cur);
            cur.clear();
            ++i;
        }
        if (i >= text.size()) break;
        const std::size_t start = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\n') ++i;
        std::string word = text.substr(start, i - start);
        if (i < text.size() && text[i] == ' ') ++i;
        const std::string candidate = cur.empty() ? word : (cur + " " + word);
        if (!cur.empty() && font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, candidate.c_str()).x > max_w) {
            lines.push_back(cur);
            cur = word;
        } else {
            cur = candidate;
        }
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

struct Btn {
    ImVec2 p0;
    ImVec2 p1;
    const char* label;
    bool primary = false;
};

bool draw_btn(ImDrawList* dl, ImFont* font, const Btn& b) {
    const bool hovered = ImGui::IsMouseHoveringRect(b.p0, b.p1, true);
    const ImU32 bg = b.primary
                         ? (hovered ? IM_COL32(255, 107, 69, 255) : theme::u32(theme::vec(theme::kAccent)))
                         : (hovered ? theme::u32(theme::vec(theme::kBgHover))
                                    : theme::u32(theme::vec(theme::kInput)));
    const ImU32 border = theme::u32(ImVec4(theme::kBorder.r, theme::kBorder.g,
                                           theme::kBorder.b, hovered ? 0.9f : 0.55f));
    dl->AddRectFilled(b.p0, b.p1, bg, 8.0f);
    dl->AddRect(b.p0, b.p1, border, 8.0f, 0, 1.0f);
    const ImVec2 ts = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, b.label);
    dl->AddText(font, font->FontSize,
                ImVec2(b.p0.x + (b.p1.x - b.p0.x - ts.x) * 0.5f,
                       b.p0.y + (b.p1.y - b.p0.y - ts.y) * 0.5f - 1.0f),
                b.primary ? IM_COL32(255, 255, 255, 255)
                          : theme::u32(theme::vec(theme::kTextPrimary)),
                b.label);
    return hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

} // namespace

void begin_frame() { g_anchors.clear(); }

void set_anchor(const char* id, ImVec2 min, ImVec2 max) {
    if (!id) return;
    Anchor& a = g_anchors[id];
    a.min = min;
    a.max = max;
    a.valid = true;
}

void begin() {
    g_state.active = true;
    g_state.step = 0;
}

void finish() {
    g_state.active = false;
    auto s = settings::get();
    if (!s.guide_done) {
        s.guide_done = true;
        settings::save(s);
    }
}

void maybe_start(App& app, bool intro_active) {
    if (g_state.active || intro_active || !app.startup_finished()) return;
    if (settings::get().guide_done) return;
    begin();
}

void draw(App& app, State& state) {
    if (!state.active || app.has_pending_prompt()) return;
    if (state.step < 0 || state.step >= kStepCount) {
        finish();
        return;
    }

    const Step& step = kSteps[state.step];
    if (app.page() != step.page) {
        app.show_page(step.page); // anchor will be fresh on the next frame
        return;
    }

    const ImVec2 origin = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    const ImVec2 end(origin.x + size.x, origin.y + size.y);

    // Highlight the registered widget, or fall back to its sidebar nav row.
    ImVec2 spot_min, spot_max;
    auto it = g_anchors.find(step.anchor);
    if (it != g_anchors.end() && it->second.valid) {
        spot_min = it->second.min;
        spot_max = it->second.max;
    } else {
        const std::string nav = std::string("nav_") + std::to_string(static_cast<int>(step.page));
        auto nit = g_anchors.find(nav);
        if (nit != g_anchors.end() && nit->second.valid) {
            spot_min = nit->second.min;
            spot_max = nit->second.max;
        } else {
            spot_min = ImVec2(origin.x + size.x * 0.3f, origin.y + size.y * 0.25f);
            spot_max = ImVec2(origin.x + size.x * 0.7f, origin.y + size.y * 0.55f);
        }
    }

    constexpr float pad = 9.0f;
    spot_min = clamp2(ImVec2(spot_min.x - pad, spot_min.y - pad), origin, end);
    spot_max = clamp2(ImVec2(spot_max.x + pad, spot_max.y + pad), origin, end);
    if (spot_max.x - spot_min.x < 40.0f || spot_max.y - spot_min.y < 24.0f) {
        spot_min = ImVec2(origin.x + size.x * 0.3f, origin.y + size.y * 0.25f);
        spot_max = ImVec2(origin.x + size.x * 0.7f, origin.y + size.y * 0.55f);
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 dim = IM_COL32(4, 7, 14, 205);
    // Four rectangles leave a clear "hole" over the highlighted area.
    dl->AddRectFilled(ImVec2(origin.x, origin.y), ImVec2(end.x, spot_min.y), dim);
    dl->AddRectFilled(ImVec2(origin.x, spot_max.y), ImVec2(end.x, end.y), dim);
    dl->AddRectFilled(ImVec2(origin.x, spot_min.y), ImVec2(spot_min.x, spot_max.y), dim);
    dl->AddRectFilled(ImVec2(spot_max.x, spot_min.y), ImVec2(end.x, spot_max.y), dim);

    const ImU32 accent = theme::u32(theme::vec(theme::kAccent));
    dl->AddRect(spot_min, spot_max, IM_COL32(234, 84, 42, 70), 12.0f, 0, 6.0f);
    dl->AddRect(spot_min, spot_max, accent, 12.0f, 0, 2.0f);

    // ── Guide card ─────────────────────────────────────────────────────────
    ImFont* title_f = fonts::current().heading;
    ImFont* body_f = fonts::current().small_text;
    ImFont* btn_f = fonts::current().small_text;
    if (!title_f) title_f = ImGui::GetFont();
    if (!body_f) body_f = ImGui::GetFont();
    if (!btn_f) btn_f = body_f;

    const float card_w = std::min(440.0f, size.x - 40.0f);
    const float pad_x = 18.0f;
    const float pad_y = 16.0f;
    const float text_w = card_w - pad_x * 2.0f;
    const auto lines = wrap_text(body_f, body_f->FontSize, step.body, text_w);
    const float line_h = body_f->FontSize + 5.0f;
    const float btn_h = 34.0f;
    const float card_h = pad_y + title_f->FontSize + 10.0f +
                         static_cast<float>(lines.size()) * line_h + 18.0f + btn_h + pad_y;

    ImVec2 card_pos(spot_min.x, spot_max.y + 16.0f);
    if (card_pos.y + card_h > end.y - 12.0f) {
        card_pos.y = spot_min.y - 16.0f - card_h; // place above if no room below
    }
    card_pos.y = std::clamp(card_pos.y, origin.y + 12.0f, end.y - card_h - 12.0f);
    card_pos.x = std::clamp(card_pos.x, origin.x + 16.0f, end.x - card_w - 16.0f);
    const ImVec2 card_end(card_pos.x + card_w, card_pos.y + card_h);

    dl->AddRectFilled(card_pos, card_end, IM_COL32(17, 26, 46, 255), 12.0f);
    dl->AddRect(card_pos, card_end, accent, 12.0f, 0, 1.4f);

    ImVec2 tp(card_pos.x + pad_x, card_pos.y + pad_y);
    dl->AddText(title_f, title_f->FontSize, tp, IM_COL32(255, 255, 255, 255), step.title);
    tp.y += title_f->FontSize + 10.0f;
    for (const auto& line : lines) {
        dl->AddText(body_f, body_f->FontSize, tp,
                    theme::u32(theme::vec(theme::kTextMuted)), line.c_str());
        tp.y += line_h;
    }

    // Step counter
    char counter[32];
    std::snprintf(counter, sizeof(counter), "%d / %d", state.step + 1, kStepCount);
    const ImU32 dim_txt = theme::u32(theme::vec(theme::kTextDim));
    dl->AddText(btn_f, btn_f->FontSize,
                ImVec2(card_pos.x + pad_x, card_end.y - pad_y - btn_h * 0.5f - btn_f->FontSize * 0.5f),
                dim_txt, counter);

    // Buttons: Skip, optional Back, Next / Finish
    std::vector<Btn> btns;
    btns.push_back({ImVec2(0, 0), ImVec2(0, 0), "Skip", false});
    if (state.step > 0) btns.push_back({ImVec2(0, 0), ImVec2(0, 0), "Back", false});
    btns.push_back({ImVec2(0, 0), ImVec2(0, 0),
                    state.step + 1 == kStepCount ? "Finish" : "Next", true});

    const float gap = 8.0f;
    float total_w = 0.0f;
    for (const auto& b : btns) {
        total_w += std::max(64.0f, btn_f->CalcTextSizeA(btn_f->FontSize, FLT_MAX, 0.0f, b.label).x + 26.0f);
    }
    total_w += gap * static_cast<float>(btns.size() - 1);
    float bx = card_end.x - pad_x - total_w;
    const float by = card_end.y - pad_y - btn_h;
    for (auto& b : btns) {
        const float w = std::max(64.0f, btn_f->CalcTextSizeA(btn_f->FontSize, FLT_MAX, 0.0f, b.label).x + 26.0f);
        b.p0 = ImVec2(bx, by);
        b.p1 = ImVec2(bx + w, by + btn_h);
        draw_btn(dl, btn_f, b);
        bx += w + gap;
    }
    int hit = -1;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        for (int i = 0; i < static_cast<int>(btns.size()); ++i) {
            if (ImGui::IsMouseHoveringRect(btns[i].p0, btns[i].p1, true)) {
                hit = i;
                break;
            }
        }
    }

    const int skip_idx = 0;
    const int back_idx = (btns.size() == 3) ? 1 : -1;
    const int next_idx = static_cast<int>(btns.size()) - 1;

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || hit == skip_idx) {
        finish();
    } else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
               ImGui::IsKeyPressed(ImGuiKey_Space, false) || hit == next_idx) {
        if (state.step + 1 >= kStepCount) finish();
        else ++state.step;
    } else if (hit == back_idx) {
        --state.step;
    }
}

} // namespace glt::ui::guide
