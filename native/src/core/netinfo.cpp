#include "glt/core/netinfo.hpp"

#include "glt/core/paths.hpp"
#include "glt/core/strings.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <iphlpapi.h>
#include <icmpapi.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <sstream>
#include <vector>

#include <nlohmann/json.hpp>

namespace glt::core::netinfo {
namespace {

using json = nlohmann::json;

struct CmdResult {
    std::string out;
    bool timed_out = false;
    unsigned long exit_code = 0;
    bool started = false;
};

// Bounded child-process execution with non-blocking pipe drain. Never blocks
// forever on ReadFile waiting for EOF from a hung child.
CmdResult run_command(const std::wstring& exe, const std::wstring& args,
                      DWORD timeout_ms = 8000) {
    CmdResult res;
    const std::wstring cmdline = L"\"" + exe + L"\" " + args;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE outRead = nullptr, outWrite = nullptr;
    if (!::CreatePipe(&outRead, &outWrite, &sa, 0)) return res;
    ::SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.hStdOutput = outWrite;
    si.hStdError = outWrite;
    si.dwFlags = STARTF_USESTDHANDLES;

    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmd(cmdline.begin(), cmdline.end());
    cmd.push_back(L'\0');

    const BOOL ok = ::CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                     CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    ::CloseHandle(outWrite);
    if (!ok) {
        ::CloseHandle(outRead);
        return res;
    }
    res.started = true;

    const ULONGLONG start = ::GetTickCount64();
    bool pipe_open = true;
    char chunk[4096];

    auto drain_once = [&]() {
        while (pipe_open) {
            DWORD avail = 0;
            if (!::PeekNamedPipe(outRead, nullptr, 0, nullptr, &avail, nullptr)) {
                pipe_open = false;
                break;
            }
            if (avail == 0) break;
            const DWORD want = avail > sizeof(chunk) ? static_cast<DWORD>(sizeof(chunk)) : avail;
            DWORD got = 0;
            if (!::ReadFile(outRead, chunk, want, &got, nullptr) || got == 0) {
                pipe_open = false;
                break;
            }
            res.out.append(chunk, got);
        }
    };

    for (;;) {
        drain_once();
        DWORD code = 0;
        if (::GetExitCodeProcess(pi.hProcess, &code)) {
            if (code != STILL_ACTIVE) {
                res.exit_code = code;
                const ULONGLONG drain_end = ::GetTickCount64() + 250;
                while (pipe_open && ::GetTickCount64() < drain_end) {
                    drain_once();
                    if (!pipe_open) break;
                    ::Sleep(10);
                }
                drain_once();
                break;
            }
        }
        if (::GetTickCount64() - start >= timeout_ms) {
            res.timed_out = true;
            ::TerminateProcess(pi.hProcess, 1);
            ::WaitForSingleObject(pi.hProcess, 500);
            drain_once();
            break;
        }
        ::Sleep(15);
    }

    ::CloseHandle(pi.hProcess);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(outRead);
    return res;
}

std::string decode_ip(const std::string& hex) {
    if (hex.size() != 8) return hex;
    std::string out;
    for (int i = 6; i >= 0; i -= 2) {
        if (!out.empty()) out += ".";
        unsigned v = 0;
        std::sscanf(hex.c_str() + i, "%2x", &v);
        out += std::to_string(v);
    }
    return out;
}

int decode_port(const std::string& hex) {
    unsigned v = 0;
    std::sscanf(hex.c_str(), "%x", &v);
    return static_cast<int>(v);
}

std::string decode_state(const std::string& st, const std::string& proto) {
    if (proto == "UDP") {
        if (st == "07") return "LISTEN";
        if (st == "01") return "CONNECTED";
        return st;
    }
    static const std::vector<std::pair<std::string, std::string>> kStates = {
        {"01", "ESTABLISHED"}, {"02", "SYN_SENT"}, {"03", "SYN_RECV"},
        {"04", "FIN_WAIT1"}, {"05", "FIN_WAIT2"}, {"06", "TIME_WAIT"},
        {"07", "CLOSE"}, {"08", "CLOSE_WAIT"}, {"09", "LAST_ACK"},
        {"0A", "LISTEN"}, {"0B", "CLOSING"},
    };
    for (const auto& [k, v] : kStates) if (k == st) return v;
    return st;
}

std::vector<std::string> split_ws(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream iss(s);
    std::string tok;
    while (iss >> tok) out.push_back(tok);
    return out;
}

// Picks an online ADB serial from `adb devices` output ("" when none is online).
std::string pick_adb_serial(const std::string& devices_out) {
    std::istringstream iss(devices_out);
    std::string line;
    while (std::getline(iss, line)) {
        auto toks = split_ws(line);
        if (toks.size() >= 2 && toks[1] == "device") return toks[0];
    }
    return {};
}

} // namespace

std::string role_for(const std::string& ip, int port) {
    if (ip.rfind("43.130.", 0) == 0 || ip.rfind("49.51.", 0) == 0 ||
        ip.rfind("43.152.", 0) == 0) {
        if (port >= 5000) return "Game server";
        if (port == 443) return "Matchmaking / API";
        return "Tencent Cloud";
    }
    if (ip.rfind("172.217.", 0) == 0 || ip.rfind("142.250.", 0) == 0 ||
        ip.rfind("142.251.", 0) == 0 || ip.rfind("172.253.", 0) == 0) {
        return "Google services";
    }
    if (ip == "172.17.224.1") return "DHCP gateway (host)";
    if (ip == "127.0.0.1" || ip == "0.0.0.0") return "Local";
    return "Unknown";
}

std::vector<Connection> detail::parse_procnet(std::string_view text, const std::string& proto) {
    std::vector<Connection> out;
    std::istringstream iss{std::string(text)};
    std::string line;
    while (std::getline(iss, line)) {
        auto toks = split_ws(line);
        if (toks.size() < 4) continue;
        if (toks[0] == "sl") continue; // header

        const auto& local = toks[1];
        const auto& rem = toks[2];
        const auto& st = toks[3];

        const auto lpos = local.find(':');
        const auto rpos = rem.find(':');
        if (lpos == std::string::npos || rpos == std::string::npos) continue;

        Connection c;
        c.proto = proto;
        c.local_ip = decode_ip(local.substr(0, lpos));
        c.local_port = decode_port(local.substr(lpos + 1));
        c.remote_ip = decode_ip(rem.substr(0, rpos));
        c.remote_port = decode_port(rem.substr(rpos + 1));
        c.state = decode_state(st, proto);
        c.role = role_for(c.remote_ip, c.remote_port);

        if (c.remote_ip == "0.0.0.0" && c.state == "LISTEN") continue;
        if (c.remote_ip == "127.0.0.1" && c.remote_ip == c.local_ip) continue;
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<Connection> capture(std::string* error) {
    std::vector<Connection> out;
    const std::wstring adb = paths::adb_exe();
    if (adb.empty()) {
        if (error) *error = "adb.exe not found in the selected GameLoop install's Application folder.";
        return out;
    }

    auto dev_out = run_command(adb, L"devices", 8000);
    std::string serial = pick_adb_serial(dev_out.out);

    if (serial.empty()) {
        (void)run_command(adb, L"connect 127.0.0.1:5555", 5000);
        dev_out = run_command(adb, L"devices", 5000);
        serial = pick_adb_serial(dev_out.out);
    }

    if (serial.empty()) {
        if (error) {
            *error = "No online ADB device found. Start GameLoop and CODM first, then click Refresh.";
        }
        return out;
    }

    const std::wstring target = L"-s " + std::wstring(serial.begin(), serial.end());
    auto tcp = run_command(adb, target + L" shell cat /proc/net/tcp", 10000);
    auto udp = run_command(adb, target + L" shell cat /proc/net/udp", 10000);

    if (tcp.timed_out && udp.timed_out) {
        if (error) *error = "ADB shell timed out reading guest sockets. The emulator may still be booting.";
        return out;
    }

    out = detail::parse_procnet(tcp.out, "TCP");
    auto udpConns = detail::parse_procnet(udp.out, "UDP");
    out.insert(out.end(), udpConns.begin(), udpConns.end());

    std::vector<Connection> uniq;
    for (const auto& c : out) {
        bool dup = false;
        for (const auto& u : uniq) {
            if (u.proto == c.proto && u.remote_ip == c.remote_ip &&
                u.remote_port == c.remote_port && u.local_port == c.local_port &&
                u.state == c.state) {
                dup = true;
                break;
            }
        }
        if (!dup) uniq.push_back(c);
    }
    return uniq;
}

int ping_ms(const std::string& ip) {
    if (ip.empty() || ip == "0.0.0.0" || ip == "127.0.0.1") return -1;

    in_addr addr{};
    if (InetPtonA(AF_INET, ip.c_str(), &addr) != 1) return -1;

    HANDLE icmp = ::IcmpCreateFile();
    if (icmp == INVALID_HANDLE_VALUE) return -1;

    unsigned char data[32]{};
    alignas(4) unsigned char reply[sizeof(ICMP_ECHO_REPLY) + 64]{};
    const DWORD ret = ::IcmpSendEcho(icmp, addr.S_un.S_addr, data, sizeof(data),
                                     nullptr, reply, sizeof(reply), 450);
    ::IcmpCloseHandle(icmp);
    if (ret == 0) return -1;

    const auto* rep = reinterpret_cast<const ICMP_ECHO_REPLY*>(reply);
    if (rep->Status != IP_SUCCESS) return -1;
    return static_cast<int>(rep->RoundTripTime);
}

std::string flush_dns() {
    wchar_t sysdir[MAX_PATH]{};
    std::wstring exe = L"ipconfig.exe";
    if (::GetSystemDirectoryW(sysdir, MAX_PATH) > 0) {
        exe = str::path_join(sysdir, L"ipconfig.exe");
    }
    auto r = run_command(exe, L"/flushdns", 6000);
    if (r.timed_out) return "ipconfig /flushdns timed out";
    return r.out;
}

void open_resource_monitor() {
    ::ShellExecuteW(nullptr, L"open", L"resmon.exe", nullptr, nullptr, SW_SHOWNORMAL);
}

bool is_wifi() {
    static std::mutex m;
    static bool cached = false;
    static bool result = false;
    static std::chrono::steady_clock::time_point last{};
    {
        std::scoped_lock lock(m);
        const auto now = std::chrono::steady_clock::now();
        if (cached && std::chrono::duration_cast<std::chrono::seconds>(now - last).count() < 15) {
            return result;
        }
    }

    bool wifi = false;
    // 1. Resolve the interface that actually carries traffic to the internet.
    SOCKADDR_INET dst{};
    dst.Ipv4.sin_family = AF_INET;
    ::InetPtonW(AF_INET, L"1.1.1.1", &dst.Ipv4.sin_addr);

    MIB_IPFORWARD_ROW2 best{};
    NET_IFINDEX if_index = 0;
    if (::GetBestRoute2(nullptr, 0, nullptr, &dst, 0, &best, nullptr) == NO_ERROR) {
        if_index = best.InterfaceIndex;
    }

    ULONG size = 0;
    ::GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, nullptr, &size);
    if (size > 0) {
        std::vector<unsigned char> buf(size);
        auto* addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
        if (::GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, addrs, &size) == NO_ERROR) {
            bool found_iface = false;
            if (if_index != 0) {
                for (auto* p = addrs; p; p = p->Next) {
                    if (p->IfIndex == if_index) {
                        wifi = (p->IfType == IF_TYPE_IEEE80211);
                        found_iface = true;
                        break;
                    }
                }
            }
            if (!found_iface) {
                int best_metric = 0x7fffffff;
                for (auto* p = addrs; p; p = p->Next) {
                    if (p->OperStatus != IfOperStatusUp || !p->FirstGatewayAddress) continue;
                    if (p->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
                    const int metric = p->Ipv4Metric > 0 ? static_cast<int>(p->Ipv4Metric) : 25;
                    if (metric < best_metric) {
                        best_metric = metric;
                        wifi = (p->IfType == IF_TYPE_IEEE80211);
                    }
                }
            }
        }
    }

    std::scoped_lock lock(m);
    cached = true;
    result = wifi;
    last = std::chrono::steady_clock::now();
    return result;
}

bool detail::valid_ipv4(std::string_view s) {
    if (s.empty() || s.size() > 15) return false;
    std::string copy(s);
    in_addr addr{};
    return ::InetPtonA(AF_INET, copy.c_str(), &addr) == 1;
}

std::string detail::build_dns_json(std::string_view original,
                                   std::string_view dns1, std::string_view dns2) {
    const std::string s1(dns1), s2(dns2);
    if (!valid_ipv4(s1) || !valid_ipv4(s2)) {
        throw std::invalid_argument("Both DNS entries must be valid IPv4 addresses (e.g. 1.1.1.1).");
    }

    std::string clean(original);
    if (clean.size() >= 3 && static_cast<unsigned char>(clean[0]) == 0xEF &&
        static_cast<unsigned char>(clean[1]) == 0xBB &&
        static_cast<unsigned char>(clean[2]) == 0xBF) {
        clean.erase(0, 3);
    }
    while (!clean.empty() && (clean.back() == '\0' || clean.back() == '\r' || clean.back() == '\n')) {
        clean.pop_back();
    }

    json j = json::parse(clean); // throws on malformed JSON (never write garbage)
    if (!j.is_object()) throw std::runtime_error("androws.conf root is not a JSON object");

    j["dns"] = json::array({s1, s2});
    const std::string out = j.dump(); // compact JSON, matching androws.conf style
    const auto verify = json::parse(out);
    if (!verify.contains("dns") || verify["dns"].size() != 2) {
        throw std::runtime_error("post-edit JSON verification failed");
    }
    return out;
}

std::pair<std::string, std::string> read_guest_dns() {
    const std::wstring path = paths::androws_conf();
    if (path.empty()) return {"", ""};

    std::string text;
    if (!str::read_file(path, text)) return {"", ""};
    try {
        while (!text.empty() && text.back() == '\0') text.pop_back();
        const auto j = json::parse(text);
        if (!j.is_object() || !j.contains("dns") || !j["dns"].is_array()) return {"", ""};
        std::vector<std::string> ips;
        for (const auto& item : j["dns"]) {
            if (item.is_string()) ips.push_back(item.get<std::string>());
        }
        if (ips.size() < 2) return {"", ""};
        return {ips[0], ips[1]};
    } catch (...) {
        return {"", ""};
    }
}

std::vector<std::string> set_guest_dns(const std::string& dns1, const std::string& dns2) {
    std::vector<std::string> notes;

    const std::wstring target = paths::androws_conf();
    if (target.empty()) {
        throw std::runtime_error("androws.conf was not found for this GameLoop installation. "
                                 "Check the install location in Settings.");
    }

    std::string text;
    if (!str::read_file(target, text)) {
        throw std::runtime_error("could not read androws.conf");
    }

    // Build + validate the new JSON before touching disk.
    const std::string updated = detail::build_dns_json(text, dns1, dns2);

    const std::wstring bak = target + L".bak-" + str::timestamp_compact_w();
    if (!str::copy_file(target, bak)) {
        throw std::runtime_error("backup of androws.conf failed; nothing was written");
    }
    notes.push_back("backup: " + str::to_utf8(bak));

    // Atomic replace via same-directory temp file so a crash mid-write can never
    // leave a half-written androws.conf behind.
    const std::wstring tmp = target + L".glt-tmp";
    if (!str::write_file(tmp, updated)) {
        str::remove_file(tmp);
        throw std::runtime_error("could not write temporary config file");
    }
    if (!::MoveFileExW(tmp.c_str(), target.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        str::remove_file(tmp);
        throw std::runtime_error("could not replace androws.conf (file locked?)");
    }

    // Re-read and verify what actually landed on disk; roll back on mismatch.
    std::string on_disk;
    if (!str::read_file(target, on_disk)) {
        (void)str::copy_file(bak, target);
        throw std::runtime_error("could not re-read androws.conf after write (rolled back)");
    }
    try {
        const auto j = json::parse(on_disk);
        if (!j.contains("dns") || j["dns"].size() < 2 ||
            j["dns"][0].get<std::string>() != dns1 || j["dns"][1].get<std::string>() != dns2) {
            (void)str::copy_file(bak, target);
            throw std::runtime_error("DNS values on disk did not match (rolled back)");
        }
    } catch (const std::exception&) {
        (void)str::copy_file(bak, target);
        throw std::runtime_error("androws.conf JSON verification failed (rolled back)");
    }

    notes.push_back("guest DNS set to " + dns1 + " / " + dns2);
    notes.push_back("Restart GameLoop for the guest network stack to pick up the new DNS. "
                    "(DNS affects name lookups, not in-match packet routing/ping.)");
    return notes;
}

} // namespace glt::core::netinfo
