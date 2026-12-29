#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace glt::core::netinfo {

struct Connection {
    std::string local_ip;
    int local_port = 0;
    std::string remote_ip;
    int remote_port = 0;
    std::string proto;   // "TCP" / "UDP"
    std::string state;   // "ESTABLISHED" / "LISTEN" / ...
    std::string role;    // human-readable role
    int ping_ms = -1;    // -1 = not measured / unreachable
    bool reachable = false;
};

// Runs adb against the GameLoop emulator and parses /proc/net/tcp + udp.
// Uses the first online device serial from `adb devices` (falling back to a
// 127.0.0.1:5555 connect attempt). Sets *error when ADB/device is unavailable.
std::vector<Connection> capture(std::string* error = nullptr);

// Heuristic role label from IP + port.
std::string role_for(const std::string& ip, int port);

// Native ICMP echo (IcmpSendEcho) — no ping.exe subprocess, no locale-dependent
// output parsing. Returns round-trip ms, or -1 on failure/timeout.
int ping_ms(const std::string& ip);

// Runs "ipconfig /flushdns" with a bounded process timeout. Best-effort.
std::string flush_dns();

// Opens Windows Resource Monitor.
void open_resource_monitor();

// True if the current default internet route uses a Wi-Fi adapter. Uses native
// IP Helper APIs (no PowerShell spawn) and caches briefly.
bool is_wifi();

// Read the guest DNS resolvers from androws.conf. Returns {"", ""} on failure.
std::pair<std::string, std::string> read_guest_dns();

// Replace the guest DNS resolvers in androws.conf (backs up first, validates JSON,
// atomic write + re-read verify). Returns log lines. Throws on failure.
std::vector<std::string> set_guest_dns(const std::string& dns1, const std::string& dns2);

namespace detail {
// Pure helpers (unit-tested without touching the filesystem).
[[nodiscard]] bool valid_ipv4(std::string_view s);
[[nodiscard]] std::string build_dns_json(std::string_view original,
                                         std::string_view dns1, std::string_view dns2);
[[nodiscard]] std::vector<Connection> parse_procnet(std::string_view text,
                                                    const std::string& proto);
} // namespace detail

} // namespace glt::core::netinfo
