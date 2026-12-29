// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_performance.cpp — Performance & VM resources (v3 style).
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/pages.hpp"

#include "glt/core/perf.hpp"
#include "glt/core/i18n.hpp"
#include "glt/core/registry.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/guide.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <string>

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

int g_cores = 0;
int g_mem = 0;
bool g_initialised = false;

void icon_tile(const char* glyph) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + 30.0f, p.y + 30.0f),
                      theme::u32(ImVec4(theme::kAccent.r, theme::kAccent.g, theme::kAccent.b, 0.16f)), 8.0f);
    dl->AddRect(p, ImVec2(p.x + 30.0f, p.y + 30.0f),
                theme::u32(ImVec4(theme::kAccent.r, theme::kAccent.g, theme::kAccent.b, 0.35f)), 8.0f, 0, 1.0f);
    ImFont* f = fonts::current().heading;
    const ImVec2 ts = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.0f, glyph);
    dl->AddText(f, f->FontSize,
                ImVec2(p.x + (30.0f - ts.x) * 0.5f, p.y + (30.0f - f->FontSize) * 0.5f - 1.0f),
                theme::u32(col(theme::kAccent)), glyph);
    ImGui::Dummy(ImVec2(30.0f, 30.0f));
}

void card_begin(const char* id) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 13.0f));
    ImGui::BeginChild(id, ImVec2(ImGui::GetContentRegionAvail().x, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
}

void card_end() {
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

bool slider_card(const char* id, const char* icon, const char* title, const char* badge_text,
                 theme::Rgb badge_fg, const std::string& desc, int* value, int min_v, int max_v,
                 const char* unit) {
    ImGui::PushID(id);
    card_begin(id);

    icon_tile(icon);
    ImGui::SameLine(0, 12.0f);
    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (badge_text && *badge_text) {
        ImGui::SameLine(0, 10.0f);
        widgets::badge(badge_text, badge_fg, badge_fg.r == theme::kWarn.r ? theme::kWarnBg : theme::kAccentDim);
    }

    ImGui::Dummy(ImVec2(0, 2));
    widgets::body_text(desc, ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
    ImGui::Dummy(ImVec2(0, 10));

    const float content_w = ImGui::GetContentRegionAvail().x;
    const float badge_w = 78.0f;
    const float slider_w = std::max(120.0f, content_w - badge_w - 12.0f);
    const bool changed = widgets::slider_int("##slider", value, min_v, max_v, slider_w);
    ImGui::SameLine(0, 12.0f);
    char val_buf[32];
    std::snprintf(val_buf, sizeof(val_buf), "%d %s", *value, unit);
    widgets::badge(val_buf, theme::kAccent, theme::kAccentDim);

    card_end();
    ImGui::PopID();
    return changed;
}

void card_allocation(App& app) {
    const auto& alloc = app.dashboard().alloc;
    const int max_c = app.max_cores();
    const int max_m = app.max_mem_gb();

    if (!app.alloc_pending()) {
        if (alloc.cpu_cores && *alloc.cpu_cores > 0) g_cores = static_cast<int>(*alloc.cpu_cores);
        else if (!g_initialised) g_cores = std::clamp(app.recommended_cores(), 2, max_c);
        if (alloc.memory_gb && *alloc.memory_gb > 0) g_mem = static_cast<int>(*alloc.memory_gb);
        else if (!g_initialised) g_mem = std::clamp(app.recommended_mem_gb(), 3, max_m);
        g_initialised = true;
    }
    g_cores = std::clamp(g_cores, 2, max_c);
    g_mem = std::clamp(g_mem, 3, max_m);

    const int old_cores = g_cores;
    const int old_mem = g_mem;

    const std::string ram_val = alloc.memory_gb ? (std::to_string(*alloc.memory_gb) + " GB")
                                                : std::string(tr("unset"));
    char ram_desc[360];
    std::snprintf(ram_desc, sizeof(ram_desc),
                  tr("VM RAM in GameLoop's registry. Measured: the guest used 2.7 GB of 6, so more "
                     "only takes headroom from Windows. Recommended: %d GB. Currently assigned: %s."),
                  app.recommended_mem_gb(), ram_val.c_str());
    const bool ram_high = g_mem > app.recommended_mem_gb();
    slider_card("vm_ram_card", "\uE7F8", tr("VM Memory (RAM) Allocation"),
                ram_high ? tr("ABOVE RECOMMENDED") : tr("RECOMMENDED"),
                ram_high ? theme::kWarn : theme::kAccent, ram_desc, &g_mem, 3, max_m, "GB");

    ImGui::Dummy(ImVec2(0, 8));

    const std::string cores_val = alloc.cpu_cores ? (std::to_string(*alloc.cpu_cores) + " Cores")
                                                  : std::string(tr("unset"));
    char cores_desc[360];
    std::snprintf(cores_desc, sizeof(cores_desc),
                  tr("Virtual CPU cores for the Android subsystem. Measured: CODM peaks at 3.56 of "
                     "4 vCPU, so extra cores go unused. Recommended: %d. Currently: %s."),
                  app.recommended_cores(), cores_val.c_str());
    const bool cores_high = g_cores > app.recommended_cores();
    slider_card("vm_cores_card", "\uE945", tr("Virtual CPU Cores"),
                cores_high ? tr("ABOVE RECOMMENDED") : tr("RECOMMENDED"),
                cores_high ? theme::kWarn : theme::kAccent, cores_desc, &g_cores, 2, max_c,
                tr("Cores"));

    if (g_cores != old_cores || g_mem != old_mem) {
        app.set_alloc_pending(g_cores, g_mem, true);
    }
}

// GameLoop's clarity enum (taken from its own UI bundle, ClarityType):
//   0 = Auto (default), 1 = 4K, 2 = 2K, 3 = 1080p, 4 = 900p, 5 = 720p.
// The old control only knew 1..3 ("Low / Clearer / High"), so a live value of
// 4 or 5 was rejected and the card showed the default 2 instead. The control
// now shows the real value and offers every option GameLoop accepts.
struct ClarityOption {
    int value;
    const char* label;
};
constexpr ClarityOption kClarityOptions[] = {
    {0, "Auto"}, {1, "4K"}, {2, "2K"}, {3, "1080p"}, {4, "900p"}, {5, "720p"},
};
constexpr int kClarityCount = static_cast<int>(sizeof(kClarityOptions) / sizeof(kClarityOptions[0]));

const char* clarity_label(int value) {
    for (const auto& o : kClarityOptions) {
        if (o.value == value) return o.label;
    }
    return nullptr;
}

// -1 when the key is absent or unreadable (GameLoop then behaves as Auto).
int parse_clarity(const std::string& luc) {
    if (luc.empty()) return -1;
    try {
        const auto j = nlohmann::json::parse(luc);
        if (!j.contains("clarity")) return -1;
        const auto& c = j["clarity"];
        if (c.is_number_integer()) return c.get<int>();
        if (c.is_number()) return static_cast<int>(c.get<double>());
        if (c.is_string()) {
            try {
                return std::stoi(c.get<std::string>());
            } catch (...) {
                return -1;
            }
        }
    } catch (...) {}
    return -1;
}

void card_clarity(App& app) {
    const int detected = parse_clarity(app.dashboard().local_user_config);

    // A queued level that now equals the live value is not a change.
    if (app.clarity_pending() && detected >= 0 && app.clarity_level() == detected) {
        app.set_clarity_pending(detected, false);
    }

    const bool pending = app.clarity_pending();
    int selected = pending ? app.clarity_level() : (detected >= 0 ? detected : 0);
    if (selected < 0 || selected >= kClarityCount) selected = 0;

    card_begin("##clarity_card");
    icon_tile("\uE8B9");
    ImGui::SameLine(0, 12.0f);
    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Render Clarity"));
    ImGui::PopStyleColor();
    ImGui::PopFont();

    // Badge shows the live value, or the queued change when there is one.
    ImGui::SameLine(0, 10.0f);
    {
        char badge_buf[48];
        if (pending) {
            const char* new_lbl = clarity_label(app.clarity_level());
            std::snprintf(badge_buf, sizeof(badge_buf), tr("PENDING: %s"), new_lbl ? new_lbl : "?");
            widgets::badge(badge_buf, theme::kWarn, theme::kWarnBg);
        } else {
            const char* live_lbl = detected >= 0 ? clarity_label(detected) : nullptr;
            if (live_lbl) std::snprintf(badge_buf, sizeof(badge_buf), tr("CURRENT: %s"), live_lbl);
            else std::snprintf(badge_buf, sizeof(badge_buf), "%s", tr("CURRENT: not set"));
            widgets::badge(badge_buf, theme::kAccent, theme::kAccentDim);
        }
    }

    ImGui::Dummy(ImVec2(0, 2));
    char cur_buf[160];
    if (detected >= 0) {
        const char* lbl = clarity_label(detected);
        if (lbl) {
            std::snprintf(cur_buf, sizeof(cur_buf), tr("Currently in GameLoop: %s (%d)."), lbl, detected);
        } else {
            std::snprintf(cur_buf, sizeof(cur_buf), tr("Currently in GameLoop: value %d."), detected);
        }
    } else {
        std::snprintf(cur_buf, sizeof(cur_buf), "%s", tr("Currently in GameLoop: not set."));
    }
    widgets::body_text(std::string(cur_buf) + " " +
                           tr("Clarity picks the render resolution: Auto, 4K, 2K, 1080p, 900p or 720p. "
                              "Higher resolutions look sharper and use more GPU; lower ones render fewer pixels."),
                       ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
    ImGui::Dummy(ImVec2(0, 10));

    const char* labels[kClarityCount];
    for (int i = 0; i < kClarityCount; ++i) labels[i] = kClarityOptions[i].label;
    int sel = selected;
    if (widgets::segmented_tabs("##clarity_seg", labels, kClarityCount, &sel) >= 0) {
        const int chosen = kClarityOptions[sel].value;
        if (detected >= 0 && chosen == detected) {
            app.set_clarity_pending(chosen, false); // back to the live value: nothing to apply
        } else {
            app.set_clarity_pending(chosen, true);
        }
    }
    card_end();
    guide::set_anchor("clarity", ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void card_renderer(const reg::PerfAllocation& alloc) {
    card_begin("##renderer_card");
    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("DirectX / Engine Renderer (Read-Only)"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    widgets::help_marker(tr("Auto (0) is the official vendor path: GameLoop switches "
                            "between DirectX+ and OpenGL+ per game map. The tuner "
                            "preserves this to prevent shader compiler crashes."));
    const auto val = [](const reg::RegValue& v) -> std::string {
        return v ? std::to_string(*v) : std::string("unset");
    };
    widgets::kv_row("RenderMode",
                    val(alloc.render_mode) + " - " +
                        str::to_utf8(reg::render_mode_label(alloc.render_mode)));
    widgets::kv_row("RenderUserType",
                    val(alloc.render_user_type) + " - " +
                        str::to_utf8(reg::render_user_label(alloc.render_user_type)));
    widgets::body_text(
        tr("The tuner intentionally keeps the vendor Auto (0) path to avoid shader-compiler crashes."),
        ImGui::GetContentRegionAvail().x, col(theme::kTextDim));
    card_end();
}

void section_title(const char* title, const char* help) {
    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (help && *help) widgets::help_marker(help);
}

} // namespace

void draw_performance(App& app) {
    theme::begin_page("##perf_scroll");

    // ── Header with contextual actions ─────────────────────────────────────
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const int pending_n = app.pending_count();
    const bool show_actions = avail_w >= 760.0f;

    ImGui::BeginGroup();
    ImGui::PushFont(fonts::current().title);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Performance"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    widgets::body_text(tr("VM resources, render clarity and input latency."),
                       show_actions ? avail_w - 200.0f : avail_w, col(theme::kTextMuted));
    ImGui::EndGroup();

    if (show_actions) {
        const float actions_w = (pending_n > 0 ? 180.0f + 10.0f + 156.0f : 180.0f);
        ImGui::SameLine(avail_w - actions_w);
        ImGui::BeginGroup();
        if (widgets::danger_button(tr("Close GameLoop"), "\uE711", 180.0f, !app.busy(), 36.0f)) {
            app.close_gameloop();
        }
        if (pending_n > 0) {
            ImGui::SameLine(0, 10.0f);
            char apply_label[48];
            std::snprintf(apply_label, sizeof(apply_label), tr("Apply (%d)"), pending_n);
            if (widgets::primary_button(apply_label, "\uE73E", 156.0f, !app.busy(), 36.0f)) {
                app.apply_all();
            }
        }
        ImGui::EndGroup();
    }

    ImGui::Dummy(ImVec2(0, 10));

    const auto& host = app.host();
    const auto& alloc = app.dashboard().alloc;
    const std::string cur_m_str = alloc.memory_gb ? (std::to_string(*alloc.memory_gb) + " GB RAM")
                                                  : std::string(tr("unset"));
    const std::string cur_c_str = alloc.cpu_cores ? (std::to_string(*alloc.cpu_cores) + " Cores")
                                                  : std::string(tr("unset"));
    char info_msg[256];
    std::snprintf(info_msg, sizeof(info_msg),
                  tr("Host: %d logical cores, %d GB RAM. GameLoop currently allocated: %s, %s."),
                  host.cores, host.mem_gb, cur_m_str.c_str(), cur_c_str.c_str());
    widgets::infobar("\uE946", tr("Hardware snapshot"), info_msg);

    ImGui::Dummy(ImVec2(0, 12));

    static int tab = 0;
    const char* tabs[] = {tr("VM, Graphics & Latency"), tr("Process Priority & Live VM")};
    (void)widgets::segmented_tabs("perf_tabs", tabs, 2, &tab);
    ImGui::Dummy(ImVec2(0, 10));

    if (tab == 0) {
        section_title(tr("Virtual Machine Resources"),
                      tr("How much of your PC's CPU and RAM GameLoop's VM gets. Needs a GameLoop restart."));
        ImGui::Dummy(ImVec2(0, 6));
        card_allocation(app);
        ImGui::Dummy(ImVec2(0, 8));
        card_clarity(app);

        ImGui::Dummy(ImVec2(0, 12));
        section_title(tr("Engine & Input Latency Flags"),
                      tr("Low-latency: smaller frame queue = best feel-per-cost (keep ON). "
                         "Frame-gen: fake frames that add input lag (keep OFF)."));
        ImGui::Dummy(ImVec2(0, 6));

        for (const auto& def : fixes::for_page(fixes::Page::Performance)) {
            bool on = app.is_queued(def.key);
            std::string badge_text;
            std::string icon = "\uE945";
            if (def.key == fixes::Key::Latency) {
                badge_text = tr("LOW-LATENCY QUEUE");
                icon = "\uE823";
            } else if (def.key == fixes::Key::NoFrameGen) {
                badge_text = tr("RAW FPS");
                icon = "\uE714";
            }
            std::string desc = std::string(tr(def.why.data()));
            if (!def.risk.empty()) {
                desc += "\n";
                desc += tr("Risk: ");
                desc += tr(def.risk.data());
            }
            if (widgets::setting_row(std::to_string(static_cast<int>(def.key)).c_str(),
                                     icon.c_str(), tr(def.label.data()), desc, &on, badge_text)) {
                app.toggle_pending(def.key, on);
            }
            ImGui::Dummy(ImVec2(0, 6));
        }

        ImGui::Dummy(ImVec2(0, 6));
        card_renderer(alloc);

        ImGui::Dummy(ImVec2(0, 10));
        static bool show_advanced_perf = false;
        if (widgets::collapsible(tr("Advanced: why these values & raw data"), &show_advanced_perf)) {
            ImGui::Dummy(ImVec2(0, 8));
            theme::begin_card(tr("Why These Values"));
            for (const auto& [key, text] : perf::explain_table()) {
                if (key != perf::kLowLatency && key != perf::kFrameGen && key != perf::kFrameRate) continue;
                widgets::kv_row(key, text);
            }
            theme::end_card();

            ImGui::Dummy(ImVec2(0, 8));
            theme::begin_card(tr("Raw performance data"));
            const auto regalloc = alloc;
            char buf[128];
            std::snprintf(buf, sizeof(buf), "PerformanceMode=%s",
                          regalloc.performance_mode ? std::to_string(*regalloc.performance_mode).c_str() : "unset");
            widgets::kv_row("reg", buf);
            std::snprintf(buf, sizeof(buf), "PerformanceMemoryGb=%s",
                          regalloc.memory_gb ? std::to_string(*regalloc.memory_gb).c_str() : "unset");
            widgets::kv_row("reg", buf);
            std::snprintf(buf, sizeof(buf), "PerformanceCpuCoreNum=%s",
                          regalloc.cpu_cores ? std::to_string(*regalloc.cpu_cores).c_str() : "unset");
            widgets::kv_row("reg", buf);
            std::snprintf(buf, sizeof(buf), "RenderMode=%s",
                          regalloc.render_mode ? std::to_string(*regalloc.render_mode).c_str() : "unset");
            widgets::kv_row("reg", buf);
            std::snprintf(buf, sizeof(buf), "RenderUserType=%s",
                          regalloc.render_user_type ? std::to_string(*regalloc.render_user_type).c_str() : "unset");
            widgets::kv_row("reg", buf);
            if (!app.dashboard().local_user_config.empty()) {
                widgets::kv_row("local_user_config", app.dashboard().local_user_config);
            }
            if (!app.dashboard().host_config.empty()) {
                widgets::kv_row("host_config", app.dashboard().host_config);
            }
            theme::end_card();
        }
    } else {
        draw_vm_priority_content(app);
    }

    ImGui::Dummy(ImVec2(0, 16));
    theme::end_page();
}

} // namespace glt::ui
