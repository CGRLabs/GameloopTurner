// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_dashboard.cpp — Windows 11 Native Dashboard Overview
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/page_dashboard.hpp"

#include "glt/core/keymaps.hpp"
#include "glt/core/i18n.hpp"
#include "glt/core/netinfo.hpp"
#include "glt/core/paths.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/guide.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <nlohmann/json.hpp>

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

namespace glt::ui {
namespace {

using glt::i18n::tr;

using json = nlohmann::json;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

// One place that resolves "which solution is active and is it flat", shared by
// the summary strip and the keymap card so the two can never disagree.
struct KeymapSummary {
    std::string mode = "?";
    std::string name = "?";
    std::string rules = "?";
    bool flat = false;
};

KeymapSummary keymap_summary(const App::Dashboard& d) {
    KeymapSummary ks;
    ks.mode = d.lastmodeid.value_or("?");

    for (const auto& s : d.solutions) {
        if (s.mode != ks.mode) continue;
        // The pinned layout of the active mode, on every generation (145 on
        // classic builds, 13 on current ones) — not merely the first layout
        // the engine lists, which need not be the one in force.
        if (d.active_solution && s.sol == *d.active_solution) {
            ks.name = s.name;
            ks.rules = std::to_string(s.rule_count);
            ks.flat = (s.rule_count == 0);
            return ks;
        }
        if (ks.name == "?") {
            ks.name = s.name;
            ks.rules = std::to_string(s.rule_count);
            ks.flat = (s.rule_count == 0);
        }
    }
    return ks;
}

void card_gameloop(App& app, const App::Dashboard& d) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));

    ImGui::BeginChild("##card_gl_status", ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    const bool running = !d.procs.empty();

    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("GameLoop Engine Status"));
    ImGui::PopStyleColor();
    ImGui::PopFont();


    ImGui::SameLine(0, 10.0f);
    if (running) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), tr("RUNNING (%d PIDs)"), static_cast<int>(d.procs.size()));
        widgets::status_pill(buf, col(theme::kOk), col(theme::kOkBg));
    } else {
        widgets::status_pill(tr("NOT RUNNING"), col(theme::kTextMuted), col(theme::kInput));
    }

    ImGui::Dummy(ImVec2(0, 4));

    if (d.procs.empty()) {
        widgets::body_text(tr("No active GameLoop processes detected. Launch the emulator to begin tuning."),
                           avail_w - 32.0f, col(theme::kTextDim));
    } else {
        for (std::size_t i = 0; i < d.procs.size() && i < 4; ++i) {
            const auto& p = d.procs[i];
            char buf[128];
            std::snprintf(buf, sizeof(buf), tr("PID %u  \xE2\x80\xA2  %llu MB RAM"),
                          p.pid, static_cast<unsigned long long>(p.mem_kb / 1024));
            widgets::kv_row(str::to_utf8(p.name), buf);
        }
        if (d.procs.size() > 4) {
            char more_buf[64];
            std::snprintf(more_buf, sizeof(more_buf), tr("+%d background subprocesses"),
                          static_cast<int>(d.procs.size() - 4));
            widgets::kv_row_continued(more_buf);
        }
    }

    ImGui::Dummy(ImVec2(0, 6));

    // Action buttons inside card
    if (running) {
        if (widgets::danger_button(tr("Close GameLoop"), "\uE711", 170.0f, !app.busy(), 32.0f)) {
            app.close_gameloop();
        }
    } else {
        if (widgets::secondary_button(tr("Launch GameLoop"), "\uE768", 170.0f, !app.busy(), 32.0f)) {
            app.launch_gameloop();
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void card_allocation(const App::Dashboard& d, const App& app) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));

    ImGui::BeginChild("##card_vm_alloc", ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Virtual Machine Resources"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    widgets::help_marker(tr("How much of your PC's CPU and RAM GameLoop's VM gets. "
                         "Measured: CODM peaks at 3.56 of 4 vCPU and used 2.7 GB of "
                         "guest RAM - more only takes headroom from Windows. Needs "
                         "GameLoop restart."));

    ImGui::SameLine(0, 10.0f);
    widgets::status_pill(tr("REGISTRY SYNCED"), col(theme::kAccent), col(theme::kAccentDim));

    ImGui::Dummy(ImVec2(0, 6));

    const float cores_val = static_cast<float>(d.alloc.cpu_cores.value_or(0));
    // The VM's slice is measured in physical cores, not SMT threads.
    const float cores_max = static_cast<float>(
        app.host().physical_cores > 0 ? app.host().physical_cores : app.host().cores);
    widgets::gauge(tr("CPU Cores"), cores_val, cores_max, tr("Cores"));

    ImGui::Dummy(ImVec2(0, 4));

    const float mem_val = static_cast<float>(d.alloc.memory_gb.value_or(0));
    const float mem_max = static_cast<float>(app.host().mem_gb);
    widgets::gauge(tr("RAM (GB)"), mem_val, mem_max, "GB");

    ImGui::Dummy(ImVec2(0, 4));

    widgets::kv_row(tr("Recommended"),
                    std::to_string(app.recommended_cores()) + " cores / " +
                        std::to_string(app.recommended_mem_gb()) + " GB");

    ImGui::Dummy(ImVec2(0, 6));

    const auto val = [](const reg::RegValue& v) -> std::string {
        return v ? std::to_string(*v) : std::string(tr("unset"));
    };

    widgets::kv_row(tr("Render Backend"),
                    val(d.alloc.render_mode) + " - " +
                        str::to_utf8(reg::render_mode_label(d.alloc.render_mode)));
    widgets::kv_row(tr("Renderer Override"),
                    val(d.alloc.render_user_type) + " - " +
                        str::to_utf8(reg::render_user_label(d.alloc.render_user_type)));

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void card_codm_settings(const App::Dashboard& d) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));

    ImGui::BeginChild("##card_codm", ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("CODM Live Settings"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    widgets::help_marker(tr("Live values read from Configs.db. Clarity = render resolution "
                         "(Auto, 4K, 2K, 1080p, 900p, 720p). Low-latency = smaller frame "
                         "queue. Frame-gen = fake frames (keep OFF)."));

    ImGui::Dummy(ImVec2(0, 6));

    static int s_clarity = -1;
    static bool s_low_latency = false;
    static bool s_frame_gen = false;
    static int s_frame_rate = -1;
    static bool s_has_clarity = false, s_has_ll = false, s_has_fg = false, s_has_fr = false;
    static std::string s_last;
    static std::chrono::steady_clock::time_point s_last_t{};
    if (s_last != d.local_user_config ||
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - s_last_t).count() >= 2) {
        s_last = d.local_user_config;
        s_last_t = std::chrono::steady_clock::now();
        s_clarity = -1; s_low_latency = false; s_frame_gen = false; s_frame_rate = -1;
        s_has_clarity = s_has_ll = s_has_fg = s_has_fr = false;
        if (!d.local_user_config.empty()) {
            try {
                const auto j = json::parse(d.local_user_config);
                if (j.contains("clarity") && j["clarity"].is_number()) {
                    s_clarity = j["clarity"].get<int>(); s_has_clarity = true;
                }
                if (j.contains("low_latency_mode") && j["low_latency_mode"].is_boolean()) {
                    s_low_latency = j["low_latency_mode"].get<bool>(); s_has_ll = true;
                }
                if (j.contains("default_frame_gen_on") && j["default_frame_gen_on"].is_boolean()) {
                    s_frame_gen = j["default_frame_gen_on"].get<bool>(); s_has_fg = true;
                }
                if (j.contains("frame_rate") && j["frame_rate"].is_number()) {
                    s_frame_rate = j["frame_rate"].get<int>(); s_has_fr = true;
                }
            } catch (...) {}
        }
    }
    int clarity = s_clarity;
    bool low_latency = s_low_latency;
    bool frame_gen = s_frame_gen;
    int frame_rate = s_frame_rate;
    bool has_clarity = s_has_clarity, has_ll = s_has_ll, has_fg = s_has_fg, has_fr = s_has_fr;

    char buf[64];
    if (has_clarity) {
        // GameLoop clarity values: 0 Auto, 1 4K, 2 2K, 3 1080p, 4 900p, 5 720p.
        const char* nm = nullptr;
        switch (clarity) {
            case 0: nm = "Auto"; break;
            case 1: nm = "4K"; break;
            case 2: nm = "2K"; break;
            case 3: nm = "1080p"; break;
            case 4: nm = "900p"; break;
            case 5: nm = "720p"; break;
            default: break;
        }
        if (nm) std::snprintf(buf, sizeof(buf), "%s (%d)", nm, clarity);
        else std::snprintf(buf, sizeof(buf), "%d", clarity);
        widgets::kv_row(tr("Clarity"), buf);
    } else {
        widgets::kv_row(tr("Clarity"), tr("unset"));
    }
    if (has_ll) {
        ImVec4 llc = low_latency ? col(theme::kOk) : col(theme::kWarn);
        widgets::kv_row(tr("Low-latency"), low_latency ? tr("ON") : tr("OFF"), &llc);
    } else {
        widgets::kv_row(tr("Low-latency"), tr("unset"));
    }
    if (has_fg) {
        ImVec4 fgc = frame_gen ? col(theme::kWarn) : col(theme::kOk);
        widgets::kv_row(tr("Frame-gen"), frame_gen ? tr("ON") : tr("OFF"), &fgc);
    } else {
        widgets::kv_row(tr("Frame-gen"), tr("unset"));
    }
    if (has_fr) {
        std::snprintf(buf, sizeof(buf), tr("%d fps"), frame_rate);
        widgets::kv_row(tr("Frame rate"), buf);
    } else {
        widgets::kv_row(tr("Frame rate"), tr("unset"));
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void card_keymap(const App::Dashboard& d) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));

    ImGui::BeginChild("##card_km_status", ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    const KeymapSummary ks = keymap_summary(d);

    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Active Keymap & Anti-Shake"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    widgets::help_marker(tr("Shows which keymap is active and whether it is flat "
                         "(0 rules = immune to auto-switch). If Switch Rules > 0, "
                         "the layout can auto-switch mid-match."));

    ImGui::SameLine(0, 10.0f);
    if (d.keymap_protected) {
        widgets::badge(tr("PROTECTED & LOCKED"), theme::kOk, theme::kOkBg, true);
    } else if (ks.flat) {
        widgets::badge(tr("PARTIALLY PROTECTED"), theme::kWarn, theme::kWarnBg, true);
    } else {
        widgets::badge(tr("KEYS CAN CHANGE"), theme::kWarn, theme::kWarnBg, true);
    }

    ImGui::Dummy(ImVec2(0, 6));

    widgets::kv_row(tr("Current mode"),
                    ks.mode.c_str());
    widgets::kv_row(tr("Current layout"), ks.name);

    const ImVec4 rule_col = ks.flat ? col(theme::kOk) : col(theme::kWarn);
    const std::string rules_label =
        ks.rules + (ks.flat
                        ? std::string(" (") + tr("keys stay fixed") + ")"
                        : std::string(" ") + tr("rules (keys can change by scene)"));
    widgets::kv_row(tr("Smart rules"), rules_label, &rule_col);

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void card_preflight(const App::Dashboard& d) {
    if (!d.preflight.has_value()) return;
    const auto& pf = *d.preflight;

    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));

    ImGui::BeginChild("##card_preflight", ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Install Health"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    widgets::help_marker(tr("Verifies that this GameLoop install still matches the "
                         "schema the fixes were built against. Apply All refuses to "
                         "run when this fails, instead of silently doing nothing."));

    ImGui::SameLine(0, 10.0f);
    if (pf.overall == glt::preflight::Status::Ok) {
        widgets::status_pill(tr("HEALTHY"), col(theme::kOk), col(theme::kOkBg));
    } else if (pf.overall == glt::preflight::Status::Warn) {
        widgets::status_pill(tr("WARNINGS"), col(theme::kWarn), col(theme::kWarnBg));
    } else {
        widgets::status_pill(tr("INCOMPATIBLE"), col(theme::kError), col(theme::kErrorBg));
    }

    ImGui::Dummy(ImVec2(0, 6));

    if (pf.overall == glt::preflight::Status::Ok) {
        widgets::body_text(tr("All preflight checks passed - the install matches the schema the fixes expect."),
                           avail_w - 32.0f, col(theme::kTextDim));
    } else {
        // Detail lines are technical and stay English: they are the same lines
        // the diagnostic report carries, so a user can paste either one.
        int shown = 0;
        for (const auto& c : pf.checks) {
            if (c.status == glt::preflight::Status::Ok) continue;
            widgets::body_text(c.name + (c.detail.empty() ? "" : ": " + c.detail),
                               avail_w - 32.0f,
                               c.status == glt::preflight::Status::Fail
                                   ? col(theme::kError)
                                   : col(theme::kWarn));
            if (++shown >= 6) break;
        }
        if (shown < static_cast<int>(pf.checks.size())) {
            widgets::kv_row_continued(tr("See the diagnostic report for the full list."));
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void card_service(const App::Dashboard& d) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));

    ImGui::BeginChild("##card_service", ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("GameLoop Service"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    widgets::help_marker(tr("The background service that starts GameLoop on boot. "
                            "Set it to Manual in services.msc if you don't want that."));

    ImGui::SameLine(0, 10.0f);
    if (!d.service.found) {
        widgets::status_pill(tr("NOT FOUND"), col(theme::kTextMuted), col(theme::kInput));
    } else if (d.service.is_running()) {
        widgets::status_pill(str::to_utf8(d.service.state_text()), col(theme::kOk),
                             col(theme::kOkBg));
    } else {
        widgets::status_pill(str::to_utf8(d.service.state_text()), col(theme::kWarn),
                             col(theme::kWarnBg));
    }

    ImGui::Dummy(ImVec2(0, 4));
    widgets::kv_row(tr("Start type"), str::to_utf8(d.service.start_type_text()));
    widgets::kv_row(tr("State code"), std::to_string(d.service.current_state));

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void card_drive(const App::Dashboard& d) {
    const auto& g = d.drive;
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));

    ImGui::BeginChild("##card_drive", ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Drive Health"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    widgets::help_marker(tr("GameLoop needs at least 10 GB free for updates and VHD "
                            "growth. Below that, updates fail silently."));

    ImGui::SameLine(0, 10.0f);
    if (g.free_gb < 0.0) {
        widgets::status_pill(tr("UNKNOWN"), col(theme::kTextMuted), col(theme::kInput));
    } else if (g.ok) {
        widgets::status_pill(tr("OK"), col(theme::kOk), col(theme::kOkBg));
    } else {
        widgets::status_pill(tr("LOW SPACE"), col(theme::kError), col(theme::kErrorBg));
    }

    ImGui::Dummy(ImVec2(0, 4));
    widgets::kv_row(tr("Drive"), g.drive.empty() ? "?" : str::to_utf8(g.drive));
    if (g.free_gb >= 0.0) {
        char free_buf[48];
        std::snprintf(free_buf, sizeof(free_buf), "%.1f GB", g.free_gb);
        char min_buf[48];
        std::snprintf(min_buf, sizeof(min_buf), "%.0f GB", g.min_gb);
        const ImVec4 free_col = col(theme::kError);
        widgets::kv_row(tr("Free"), free_buf, g.ok ? nullptr : &free_col);
        widgets::kv_row(tr("Engine minimum"), min_buf);
    } else {
        widgets::kv_row(tr("Free"), tr("could not read"));
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void hero_overview(App& app) {
    const auto& d = app.dashboard();
    const KeymapSummary ks = keymap_summary(d);
    const bool protected_state = d.keymap_protected;
    const bool running = !d.procs.empty();

    const theme::Rgb edge = protected_state ? theme::kOk : theme::kAccent;
    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                          ImVec4(theme::kBgCard.r + (protected_state ? 0.010f : 0.008f),
                                 theme::kBgCard.g + (protected_state ? 0.026f : 0.010f),
                                 theme::kBgCard.b + (protected_state ? 0.016f : 0.032f), 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(edge.r, edge.g, edge.b, 0.50f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.4f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 16.0f));

    ImGui::BeginChild("##hero_overview", ImVec2(ImGui::GetContentRegionAvail().x, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    if (protected_state) {
        widgets::badge(tr("ALL PROTECTED"), theme::kOk, theme::kOkBg, true);
    } else if (d.db_path.empty()) {
        widgets::badge(tr("SETUP NEEDED"), theme::kWarn, theme::kWarnBg, true);
    } else {
        widgets::badge(tr("ACTION RECOMMENDED"), theme::kWarn, theme::kWarnBg, true);
    }
    ImGui::SameLine(0, 10.0f);
    ImGui::PushFont(fonts::current().title);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    const char* headline = protected_state ? tr("Your keymap is already fixed")
                                           : tr("Protect your keymap in one click");
    ImGui::TextUnformatted(headline);
    ImGui::PopStyleColor();
    ImGui::PopFont();

    std::string sub;
    if (protected_state) {
        sub = std::string(tr("Flat layout (0 smart rules), triggers removed, smk.conf locked read-only. Nothing to redo — you're good to play."));
    } else if (d.db_path.empty()) {
        sub = std::string(tr("GameLoop data was not found. If GameLoop is installed on another drive or folder, set its location in Settings."));
    } else if (ks.flat && !d.smk_readonly) {
        sub = std::string(tr("Layout is flat, but smk.conf is still writable — GameLoop can restore its scene triggers. Finish the lock now."));
    } else {
        sub = std::string(tr("Flattens smart rules, removes scene triggers and locks the template file so GameLoop stops swapping your keys."));
    }
    widgets::body_text(sub, ImGui::GetContentRegionAvail().x - 4.0f, col(theme::kTextMuted));
    ImGui::Dummy(ImVec2(0, 10));

    // One compact action row — only offers the fix when it is actually needed.
    if (protected_state) {
        if (widgets::secondary_button(tr("Protection details"), "\uE8EC", 200.0f, !app.busy(), 36.0f)) {
            app.show_page(Page::Keymaps);
        }
        ImGui::SameLine(0, 8.0f);
        if (widgets::secondary_button(tr("Settings"), "\uE713", 130.0f, !app.busy(), 36.0f)) {
            app.show_page(Page::Settings);
        }
    } else if (d.db_path.empty()) {
        if (widgets::primary_button(tr("Choose GameLoop location"), "\uE713", 240.0f, !app.busy(), 36.0f)) {
            app.show_page(Page::Settings);
        }
        ImGui::SameLine(0, 8.0f);
        if (widgets::secondary_button(tr("Refresh"), "\uE72C", 120.0f, !app.busy(), 36.0f)) {
            app.refresh_dashboard();
            app.refresh_host();
        }
    } else {
        const char* primary = app.dry_run() ? tr("Preview Keymap Fix") : tr("Fix Keymaps Now");
        if (widgets::primary_button(primary, "\uE8EC", 210.0f, !app.busy(), 36.0f)) {
            app.quick_apply_fix(fixes::Key::AutoSwitch);
        }
        ImGui::SameLine(0, 8.0f);
        if (widgets::secondary_button(tr("Settings"), "\uE713", 130.0f, !app.busy(), 36.0f)) {
            app.show_page(Page::Settings);
        }
    }
    ImGui::SameLine(0, 8.0f);
    if (running) {
        if (widgets::danger_button(tr("Close GameLoop"), "\uE711", 165.0f, !app.busy(), 36.0f)) {
            app.close_gameloop();
        }
    } else {
        if (widgets::ghost_button(tr("Launch GameLoop"), "\uE768", 165.0f, !app.busy(), 36.0f)) {
            app.launch_gameloop();
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    guide::set_anchor("overview_hero", ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

// One clear, always-visible way back to the original settings. The button opens
// a detailed confirmation that spells out what is and is not restored.
void card_restore_point(App& app) {
    theme::begin_card(nullptr);
    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Restore point"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SameLine(0, 10.0f);
    if (app.baseline_ready()) {
        widgets::badge(tr("SAVED ON FIRST RUN"), theme::kOk, theme::kOkBg, true);
    } else {
        widgets::badge(tr("PENDING"), theme::kWarn, theme::kWarnBg, true);
    }

    ImGui::Dummy(ImVec2(0, 4));
    widgets::body_text(
        app.baseline_ready()
            ? tr("A copy of your original GameLoop settings was saved when the tuner first "
                 "opened. If anything ever feels wrong, put them back in one click. The "
                 "confirmation shows exactly what is restored and what is not covered.")
            : tr("The restore point is saved automatically as soon as GameLoop's settings "
                 "are found. You can also create one on the Backups page."),
        ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
    ImGui::Dummy(ImVec2(0, 10));

    if (widgets::secondary_button(tr("Restore original settings"), "\uE72C", 250.0f,
                                  !app.busy() && app.baseline_ready(), 36.0f)) {
        app.restore_baseline();
    }
    ImGui::SameLine(0, 10.0f);
    if (widgets::ghost_button(tr("Backups"), "\uE74E", 120.0f, true, 36.0f)) {
        app.show_page(Page::Backups);
    }
    if (!app.baseline_created().empty()) {
        ImGui::SameLine(0, 12.0f);
        ImGui::PushFont(fonts::current().small_text);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextDim));
        const std::string when = app.baseline_created().substr(0, 16) + " UTC";
        ImGui::TextUnformatted(when.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    theme::end_card();
    guide::set_anchor("restore_point", ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void card_locations(App& app) {
    const auto& d = app.dashboard();
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));

    ImGui::BeginChild("##card_locations", ImVec2(avail_w, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    ImGui::PushFont(fonts::current().body);
    ImGui::TextUnformatted(tr("GameLoop Location"));
    ImGui::PopFont();
    ImGui::SameLine(0, 10.0f);
    const bool custom = !app.app_settings().install_root.empty() ||
                        !app.app_settings().configs_db.empty();
    widgets::badge(custom ? tr("CUSTOM PATH") : tr("AUTO-DETECTED"),
                   custom ? theme::kAccent : theme::kTextMuted,
                   custom ? theme::kAccentDim : theme::kBorder);

    ImGui::Dummy(ImVec2(0, 6));
    widgets::kv_row(tr("Install folder"), d.install_root.empty() ? tr("Not found") : str::to_utf8(d.install_root));
    widgets::kv_row(tr("Configs.db"), d.db_path.empty() ? tr("Not found") : str::to_utf8(d.db_path));
    widgets::kv_row(tr("Build folder"),
                    d.build_dir.empty() ? tr("Not found") : str::to_utf8(d.build_dir));
    ImGui::Dummy(ImVec2(0, 6));

    if (widgets::secondary_button(tr("Change location"), "\uE713", 190.0f, !app.busy(), 32.0f)) {
        app.show_page(Page::Settings);
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

// Compact status strip above the cards: the five facts a user checks first.
void summary_pill(const char* text, theme::Rgb fg, theme::Rgb bg) {
    widgets::status_pill(text, col(fg), col(bg));
    ImGui::SameLine(0, 6.0f);
}

void draw_summary_strip(App& app) {
    const auto& d = app.dashboard();
    const KeymapSummary ks = keymap_summary(d);

    ImGui::PushFont(fonts::current().small_text);

    if (!d.procs.empty()) summary_pill(tr("Engine running"), theme::kOk, theme::kOkBg);
    else summary_pill(tr("Engine stopped"), theme::kTextMuted, theme::kInput);

    if (ks.flat) summary_pill(tr("Keymap flat"), theme::kOk, theme::kOkBg);
    else summary_pill(tr("Keymap smart"), theme::kWarn, theme::kWarnBg);

    if (d.preflight.has_value()) {
        const auto st = d.preflight->overall;
        if (st == glt::preflight::Status::Ok) {
            summary_pill(tr("Install healthy"), theme::kOk, theme::kOkBg);
        } else if (st == glt::preflight::Status::Warn) {
            summary_pill(tr("Install warnings"), theme::kWarn, theme::kWarnBg);
        } else {
            summary_pill(tr("Install incompatible"), theme::kError, theme::kErrorBg);
        }
    }

    if (d.drive.free_gb < 0.0) summary_pill(tr("Drive unknown"), theme::kTextMuted, theme::kInput);
    else if (d.drive.ok) summary_pill(tr("Drive OK"), theme::kOk, theme::kOkBg);
    else summary_pill(tr("Drive low"), theme::kError, theme::kErrorBg);

    if (d.service.is_running()) summary_pill(tr("Service running"), theme::kOk, theme::kOkBg);
    else summary_pill(tr("Service stopped"), theme::kTextMuted, theme::kInput);

    ImGui::NewLine();
    ImGui::PopFont();
}

} // namespace

void draw_dashboard(App& app) {
    theme::begin_page("##dash_scroll");

    // ── 1. Page Header with Action Buttons ─────────────────────────────────
    const float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::BeginGroup();
    ImGui::PushFont(fonts::current().heading);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(tr("Overview"));
    ImGui::PopStyleColor();
    ImGui::PopFont();

    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
    ImGui::TextUnformatted(tr("GameLoop status, keymap protection and system health."));
    ImGui::PopStyleColor();
    ImGui::EndGroup();

    // Top Right action buttons
    const float btn_w = 132.0f;
    const float actions_w = btn_w * 2.0f + 10.0f;
    if (avail_w > 640.0f) {
        ImGui::SameLine(avail_w - actions_w);
        ImGui::BeginGroup();
        if (widgets::secondary_button(tr("Re-diagnose"), "\uE72C", btn_w, !app.busy(), 34.0f)) {
            app.refresh_dashboard();
            app.refresh_host();
        }
        ImGui::SameLine(0, 10.0f);
        if (widgets::secondary_button(tr("Copy Log"), "\uE8C8", btn_w, !app.busy(), 34.0f)) {
            std::string blob;
            for (const auto& e : app.log_snapshot()) {
                blob += e.timestamp + "  " + e.text + "\n";
            }
            const std::wstring wide = str::to_wide(blob);
            if (!wide.empty() && ::OpenClipboard(::GetForegroundWindow()) && ::EmptyClipboard()) {
                const HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, (wide.size() + 1) * sizeof(wchar_t));
                if (mem) {
                    auto* dst = static_cast<wchar_t*>(::GlobalLock(mem));
                    if (dst) {
                        std::memcpy(dst, wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
                        ::GlobalUnlock(mem);
                        ::SetClipboardData(CF_UNICODETEXT, mem);
                    } else {
                        ::GlobalFree(mem);
                    }
                }
                ::CloseClipboard();
                app.log("Activity log copied to clipboard.", log::Level::Success);
                app.toast(tr("Log copied to clipboard."), log::Level::Success);
            }
        }
        ImGui::EndGroup();
    }

    ImGui::Dummy(ImVec2(0, 10));

    // ── 2. InfoBar Banner ──────────────────────────────────────────────────
    const auto& host = app.host();
    const auto& alloc = app.dashboard().alloc;
    const std::string cur_m_str = alloc.memory_gb ? (std::to_string(*alloc.memory_gb) + " GB RAM") : "unset";
    const std::string cur_c_str = alloc.cpu_cores ? (std::to_string(*alloc.cpu_cores) + " Cores") : "unset";

    char info_msg[256];
    std::snprintf(info_msg, sizeof(info_msg),
                  tr("Host has %d cores and %d GB RAM. Active VM allocation: %s, %s."),
                  host.cores, host.mem_gb, cur_m_str.c_str(), cur_c_str.c_str());

    widgets::infobar("\uE946", tr("Hardware:"), info_msg);
    ImGui::Dummy(ImVec2(0, 8));

    hero_overview(app);
    ImGui::Dummy(ImVec2(0, 8));
    card_restore_point(app);
    ImGui::Dummy(ImVec2(0, 8));

    if (app.dry_run()) {
        widgets::infobar("\uE7EF", tr("Dry-run preview is ON"),
                         tr("Apply actions only simulate changes in the log. Nothing is written or closed. Turn it off in Settings -> Safety & Automation."),
                         [] { static const ImVec4 c = theme::vec(theme::kWarn); return &c; }());
        ImGui::Dummy(ImVec2(0, 8));
    }

    // ── Wi-Fi stability banner ─────────────────────────────────────────────
    if (glt::core::netinfo::is_wifi()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, col(theme::kWarnBg));
        ImGui::PushStyleColor(ImGuiCol_Border, col(theme::kWarn));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, theme::kCardRadius);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 8.0f));
        ImGui::BeginChild("##wifi_banner_dash", ImVec2(avail_w, 0),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::PushFont(fonts::current().body);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kWarn));
        const std::string wifi_label =
            std::string("\xE2\x9A\xA0 ") + tr("You are on Wi-Fi. Wired Ethernet gives more "
                                   "stable latency and lower jitter. See Network & Servers.");
        ImGui::TextUnformatted(wifi_label.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
        ImGui::Dummy(ImVec2(0, 8));
    }

    ImGui::Dummy(ImVec2(0, 4));

    // ── 3. Summary strip + status cards ───────────────────────────────────
    draw_summary_strip(app);
    ImGui::Dummy(ImVec2(0, 6));

    // Two columns when the window is wide enough; a single stack otherwise.
    const bool wide = ImGui::GetContentRegionAvail().x >= 760.0f;

    if (!wide) {
        card_gameloop(app, app.dashboard());
        ImGui::Dummy(ImVec2(0, 8));
        card_allocation(app.dashboard(), app);
        ImGui::Dummy(ImVec2(0, 8));
        card_keymap(app.dashboard());
        ImGui::Dummy(ImVec2(0, 8));
        card_codm_settings(app.dashboard());
        ImGui::Dummy(ImVec2(0, 8));
        card_drive(app.dashboard());
        ImGui::Dummy(ImVec2(0, 8));
        card_service(app.dashboard());
        ImGui::Dummy(ImVec2(0, 8));
        card_preflight(app.dashboard());
        ImGui::Dummy(ImVec2(0, 8));
        card_locations(app);
        ImGui::Dummy(ImVec2(0, 8));
    } else {
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8, 8));
        if (ImGui::BeginTable("##dash_grid", 2, ImGuiTableFlags_SizingStretchSame)) {
            auto row = [&](auto&& left, auto&& right) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                left();
                ImGui::TableNextColumn();
                right();
            };
            row([&] { card_gameloop(app, app.dashboard()); },
                [&] { card_allocation(app.dashboard(), app); });
            row([&] { card_keymap(app.dashboard()); },
                [&] { card_codm_settings(app.dashboard()); });
            row([&] { card_drive(app.dashboard()); },
                [&] { card_service(app.dashboard()); });
            row([&] { card_preflight(app.dashboard()); }, [&] { card_locations(app); });
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
    }

    theme::end_page();
}

} // namespace glt::ui