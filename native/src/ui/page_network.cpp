// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_network.cpp — Network & guest DNS (v3 style, clean layout).
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/pages.hpp"

#include "glt/core/netinfo.hpp"
#include "glt/core/i18n.hpp"
#include "glt/core/paths.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"
#include "glt/ui/fonts.hpp"

#include <cstdio>
#include <string>

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

const char* role_short(const std::string& role) {
    if (role == "Game server") return "GAME SERVER";
    if (role == "Matchmaking / API") return "MATCHMAKING";
    if (role.rfind("Tencent", 0) == 0) return "TENCENT";
    if (role == "Google services") return "GOOGLE";
    if (role.rfind("Telemetry", 0) == 0) return "TELEMETRY";
    if (role.rfind("DHCP", 0) == 0) return "GATEWAY";
    if (role == "Local") return "LOCAL";
    return "OTHER";
}

} // namespace

void draw_network(App& app) {
    theme::begin_page("##net_scroll");

    widgets::page_header(
        tr("Network & Servers"),
        tr("Inspect the emulator's live server connections, measure reachability, and manage guest DNS."));

    const bool busy = app.busy() || app.network().busy;

    // ── Action row (wraps naturally on narrow windows) ─────────────────────
    if (widgets::primary_button(tr("Refresh Connections"), "\uE72C", 190.0f, !busy, 38.0f)) {
        app.refresh_network();
    }
    ImGui::SameLine(0, 10.0f);
    if (widgets::secondary_button(tr("Flush Windows DNS"), "\uE895", 180.0f, !busy, 38.0f)) {
        app.flush_dns_async();
    }
    ImGui::SameLine(0, 10.0f);
    if (widgets::danger_button(tr("Close GameLoop"), "\uE711", 175.0f, !busy, 38.0f)) {
        app.close_gameloop();
    }
    ImGui::SameLine(0, 10.0f);
    if (widgets::secondary_button(tr("Resource Monitor"), "\uE9D9", 170.0f, true, 38.0f)) {
        glt::core::netinfo::open_resource_monitor();
    }

    ImGui::Dummy(ImVec2(0, 10));

    if (app.network().busy) {
        widgets::infobar("\uE895", tr("Working in the background"),
                         tr("Capturing guest sockets via ADB or running DNS commands. The interface stays responsive."));
        ImGui::Dummy(ImVec2(0, 8));
    }

    if (glt::core::netinfo::is_wifi()) {
        widgets::infobar("\xE2\x9A\xA0", tr("Wi-Fi active route"),
                         tr("Your default internet route uses Wi-Fi. Wired Ethernet reduces jitter "
                            "(ping spikes), which matters more than average ping."));
        ImGui::Dummy(ImVec2(0, 10));
    }

    // ── Game server highlight ──────────────────────────────────────────────
    const auto& net = app.network();
    const glt::core::netinfo::Connection* game = nullptr;
    for (const auto& c : net.conns) {
        if (c.role == "Game server") { game = &c; break; }
    }

    theme::begin_card(tr("Game Server & Latency"));
    if (game) {
        widgets::kv_row(tr("Server IP"), game->remote_ip);
        char port_buf[48];
        std::snprintf(port_buf, sizeof(port_buf), "%d  (%s)", game->remote_port, game->proto.c_str());
        widgets::kv_row(tr("Endpoint"), port_buf);
        if (game->ping_ms >= 0) {
            char pb[32];
            std::snprintf(pb, sizeof(pb), "%d ms", game->ping_ms);
            const ImVec4 pc = game->ping_ms < 90 ? col(theme::kOk)
                             : (game->ping_ms < 180 ? col(theme::kWarn) : col(theme::kError));
            widgets::kv_row(tr("Measured ping"), pb, &pc);
        } else {
            widgets::kv_row(tr("Measured ping"), tr("No ICMP reply (some servers block ping)"));
        }
        ImGui::Dummy(ImVec2(0, 2));
        widgets::body_text(
            tr("High ping to a distant server region is mostly physical distance and ISP routing; "
               "no local setting can change that."),
            ImGui::GetContentRegionAvail().x, col(theme::kTextDim));
    } else {
        widgets::body_text(
            tr("No game server connection detected yet. Enter a CODM match so the guest opens its "
               "game socket, then click 'Refresh Connections'. ADB must be running."),
            ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
    }
    theme::end_card();

    ImGui::Dummy(ImVec2(0, 12));

    // ── Connections table ──────────────────────────────────────────────────
    theme::begin_card(tr("Guest Connections (via ADB)"));
    if (!net.error.empty()) {
        widgets::body_text(net.error, ImGui::GetContentRegionAvail().x, col(theme::kWarn));
    } else if (net.conns.empty()) {
        widgets::body_text(tr("No connections listed. Start CODM and click Refresh Connections."),
                           ImGui::GetContentRegionAvail().x, col(theme::kTextDim));
    } else {
        if (ImGui::BeginTable("##net_table", 6,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn(tr("Remote IP"), ImGuiTableColumnFlags_WidthFixed, 130.0f);
            ImGui::TableSetupColumn(tr("Port"), ImGuiTableColumnFlags_WidthFixed, 62.0f);
            ImGui::TableSetupColumn(tr("Proto"), ImGuiTableColumnFlags_WidthFixed, 56.0f);
            ImGui::TableSetupColumn(tr("State"), ImGuiTableColumnFlags_WidthFixed, 104.0f);
            ImGui::TableSetupColumn(tr("Role"), ImGuiTableColumnFlags_WidthFixed, 126.0f);
            ImGui::TableSetupColumn(tr("Ping"), ImGuiTableColumnFlags_WidthFixed, 70.0f);
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(net.conns.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const auto& c = net.conns[static_cast<std::size_t>(row)];
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(c.remote_ip.c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%d", c.remote_port);
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(c.proto.c_str());
                    ImGui::TableSetColumnIndex(3);
                    ImGui::TextUnformatted(c.state.c_str());
                    ImGui::TableSetColumnIndex(4);
                    ImGui::TextUnformatted(role_short(c.role));
                    ImGui::TableSetColumnIndex(5);
                    if (c.ping_ms >= 0) {
                        ImGui::TextColored(c.ping_ms < 90 ? col(theme::kOk)
                                           : (c.ping_ms < 180 ? col(theme::kWarn) : col(theme::kError)),
                                           "%d ms", c.ping_ms);
                    } else {
                        ImGui::TextUnformatted("-");
                    }
                }
            }
            ImGui::EndTable();
        }
    }
    theme::end_card();

    ImGui::Dummy(ImVec2(0, 12));

    // ── Guest DNS override ─────────────────────────────────────────────────
    theme::begin_card(tr("Guest DNS (androws.conf)"));
    widgets::help_marker(
        "Changes the DNS resolver the Android guest uses inside GameLoopData. Backs up first, "
        "validates JSON, and verifies after writing. DNS speeds up domain name lookups; it does "
        "NOT lower in-match ping to game servers.");

    static char dns1[64] = "1.1.1.1";
    static char dns2[64] = "8.8.8.8";
    static std::string last_sync1, last_sync2;
    static bool ever_synced = false;

    const auto& cur = app.guest_dns();
    if (ever_synced) {
        // Refresh boxes only when the user has not typed over the synced value.
        if (std::string(dns1) == last_sync1 && !cur.first.empty() && cur.first != last_sync1) {
            std::snprintf(dns1, sizeof(dns1), "%s", cur.first.c_str());
            last_sync1 = cur.first;
        }
        if (std::string(dns2) == last_sync2 && !cur.second.empty() && cur.second != last_sync2) {
            std::snprintf(dns2, sizeof(dns2), "%s", cur.second.c_str());
            last_sync2 = cur.second;
        }
    } else if (!cur.first.empty()) {
        std::snprintf(dns1, sizeof(dns1), "%s", cur.first.c_str());
        std::snprintf(dns2, sizeof(dns2), "%s", cur.second.c_str());
        last_sync1 = cur.first;
        last_sync2 = cur.second;
        ever_synced = true;
    }

    ImGui::Dummy(ImVec2(0, 2));
    widgets::body_text(
        tr("DNS only affects name lookups (account login, store, patch downloads). It does not "
           "change in-match packet routing or ping."),
        ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
    ImGui::Dummy(ImVec2(0, 8));

    // Current values row + reload button on the right
    {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float btn_w = 112.0f;
        ImGui::BeginGroup();
        widgets::kv_row(tr("Current on disk"),
                        cur.first.empty() ? std::string(tr("not read yet / androws.conf missing"))
                                          : (cur.first + "   /   " + cur.second));
        ImGui::EndGroup();
        ImGui::SameLine(avail - btn_w);
        if (widgets::ghost_button(tr("Reload"), "\uE72C", btn_w, !busy, 30.0f)) {
            app.refresh_guest_dns();
        }
    }

    ImGui::Dummy(ImVec2(0, 6));

    // Two-column labelled inputs (never overlap: each is its own group)
    {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float gap = 16.0f;
        const float col_w = std::max(140.0f, (avail - gap) * 0.5f);

        ImGui::BeginGroup();
        ImGui::PushFont(fonts::current().small_text);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
        ImGui::TextUnformatted(tr("Primary DNS"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::SetNextItemWidth(col_w);
        ImGui::InputTextWithHint("##dns1_input", "1.1.1.1", dns1, sizeof(dns1));
        ImGui::EndGroup();

        ImGui::SameLine(0, gap);
        ImGui::BeginGroup();
        ImGui::PushFont(fonts::current().small_text);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
        ImGui::TextUnformatted(tr("Secondary DNS"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::SetNextItemWidth(col_w);
        ImGui::InputTextWithHint("##dns2_input", "8.8.8.8", dns2, sizeof(dns2));
        ImGui::EndGroup();
    }

    const bool v1 = glt::core::netinfo::detail::valid_ipv4(dns1);
    const bool v2 = glt::core::netinfo::detail::valid_ipv4(dns2);
    const bool valid = v1 && v2;

    ImGui::Dummy(ImVec2(0, 4));
    if (valid) {
        widgets::badge(tr("Valid IPv4 addresses"), theme::kOk, theme::kOkBg, true);
    } else {
        widgets::badge(tr("Enter valid IPv4 addresses (e.g. 1.1.1.1 and 8.8.8.8)"), theme::kError,
                       theme::kErrorBg, true);
    }

    ImGui::Dummy(ImVec2(0, 10));

    // Presets
    ImGui::PushFont(fonts::current().small_text);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextMuted));
    ImGui::TextUnformatted(tr("Quick presets"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 2));

    auto preset_chip = [&](const char* label, const char* a, const char* b) {
        if (widgets::chip_button(label, false)) {
            std::snprintf(dns1, sizeof(dns1), "%s", a);
            std::snprintf(dns2, sizeof(dns2), "%s", b);
        }
        const float w = ImGui::CalcTextSize(label).x + 40.0f;
        if (w + 8.0f < ImGui::GetContentRegionAvail().x) ImGui::SameLine(0, 8.0f);
    };
    preset_chip("Cloudflare  1.1.1.1 / 1.0.0.1", "1.1.1.1", "1.0.0.1");
    preset_chip("Google  8.8.8.8 / 8.8.4.4", "8.8.8.8", "8.8.4.4");
    preset_chip("GameLoop default  114 / 119", "114.114.114.114", "119.29.29.29");
    ImGui::NewLine();

    ImGui::Dummy(ImVec2(0, 8));
    ImGui::BeginDisabled(busy || !valid);
    if (widgets::primary_button(tr("Apply Guest DNS"), "\uE73E", 200.0f, true, 38.0f)) {
        std::string a(dns1), b(dns2);
        app.ask(tr("Update guest DNS to the chosen resolvers?\n\nA timestamped backup of "
                   "androws.conf is written first. GameLoop must be restarted afterwards."),
                [&app, a, b](bool yes) {
                    if (yes) app.apply_guest_dns(a, b);
                });
    }
    ImGui::EndDisabled();

    const std::wstring conf = paths::androws_conf();
    ImGui::Dummy(ImVec2(0, 4));
    widgets::body_text(conf.empty() ? tr("androws.conf not found for the selected install root.")
                                    : ("File: " + str::to_utf8(conf)),
                       ImGui::GetContentRegionAvail().x, col(theme::kTextDim));
    theme::end_card();

    ImGui::Dummy(ImVec2(0, 16));
    theme::end_page();
}

} // namespace glt::ui
