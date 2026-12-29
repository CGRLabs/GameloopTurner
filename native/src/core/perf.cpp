#include "glt/core/perf.hpp"

#include "glt/core/keymaps.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>

namespace glt::perf {
namespace {

using json = nlohmann::json;

std::string cfg_key(std::string_view pkg, std::string_view suffix) {
    return "androws." + std::string(pkg) + "." + std::string(suffix);
}

// Parse, or fall back to an empty object. A corrupt config document must not
// abort an Apply — but it is re-serialised from the fallback, so the operator
// sees "keys dropped" in the resulting JSON rather than a silent no-op.
json parse_or_empty(std::string_view text) {
    if (text.empty()) return json::object();
    try {
        auto j = json::parse(text);
        return j.is_object() ? j : json::object();
    } catch (...) {
        return json::object();
    }
}

std::string describe_before(const json& j, std::string_view key) {
    const auto it = j.find(std::string(key));
    if (it == j.end()) return "unset";
    return it->is_string() ? it->get<std::string>() : it->dump();
}

} // namespace

VmAllocation recommend_vm(int physical_cores, int logical_cores, int host_mem_gb) {
    VmAllocation out;

    int phys = physical_cores;
    // Unknown physical count: split the thread count in half (the SMT shape of
    // every consumer CPU this ships to), never below one.
    if (phys <= 0) phys = logical_cores > 1 ? logical_cores / 2 : 1;
    if (phys < 1) phys = 1;

    // More vCPU than physical cores only oversubscribes the ones Windows is
    // already using, and the measured guest peak was 3.56 of 4.
    out.max_cores = phys;
    out.cores = std::min(4, phys);

    // Leave at least 6 GB to Windows, and never give the VM more than 8 GB:
    // the guest never used more than ~3 GB.
    out.max_mem_gb = std::min(8, std::max(3, host_mem_gb - 6));
    if (host_mem_gb >= 12) {
        out.mem_gb = 6;
    } else if (host_mem_gb >= 8) {
        out.mem_gb = 4;
    } else {
        out.mem_gb = 3;
    }
    out.mem_gb = std::clamp(out.mem_gb, 3, out.max_mem_gb);

    out.reason = "Measured: CODM peaks at 3.56 of 4 vCPU and used 2.7 GB of guest "
                 "RAM. Recommend " +
                 std::to_string(out.cores) + " cores / " + std::to_string(out.mem_gb) +
                 " GB; more only takes headroom from Windows.";
    return out;
}

std::string mem_headroom_error(int requested_gb, int current_gb, int commit_total_gb,
                                int commit_limit_gb) {
    // No change requested: always writable. This is the contract that lets a
    // user re-apply an untouched slider without an error, and it also makes the
    // guard a no-op when GameLoop is closed and the guest is not charged.
    if (requested_gb <= current_gb) return {};

    // Unknown measurements degrade to "allow" rather than "refuse": a guard
    // that fires on a failed query would block the feature for no reason.
    if (commit_total_gb <= 0 || commit_limit_gb <= 0) return {};

    // One GB of commit headroom is kept for Windows itself. Without it the
    // machine sits exactly on the edge and any background app tips it over.
    constexpr int kReserveGb = 1;
    const int after = commit_total_gb + (requested_gb - current_gb);
    if (after <= commit_limit_gb - kReserveGb) return {};

    return "raising the guest to " + std::to_string(requested_gb) +
           " GB would commit " + std::to_string(after) + " GB against a " +
           std::to_string(commit_limit_gb) +
           " GB limit (headroom is " + std::to_string(commit_limit_gb - commit_total_gb) +
           " GB). Windows would page. Close background apps first, or keep " +
           std::to_string(current_gb) + " GB - the guest only ever used 2.7 GB.";
}

std::string explain(std::string_view key) {
    for (const auto& [k, v] : explain_table()) {
        if (k == key) return v;
    }
    return {};
}

const std::vector<std::pair<std::string, std::string>>& explain_table() {
    // Carried over from perf.py::EXPLAINS. The clarity note in particular
    // records a measured result (tier 1 laggier than tier 3) that looks like a
    // bug until you know the engine shifts work to the CPU at low tiers.
    static const std::vector<std::pair<std::string, std::string>> kTable = {
        {std::string(kLowLatency),
         "Smaller frame queue: input sampled closer to frame present. Best "
         "feel-per-cost. Keep ON."},
        {std::string(kFrameGen),
         "Fake interpolated frames inflate the FPS number but add input lag + "
         "artifacts. Real 120 beats fake 240. Keep OFF."},
        {std::string(kClarity),
         "Render-resolution tier: 0 Auto, 1 4K, 2 2K, 3 1080p, 4 900p, 5 720p. "
         "Higher tiers look sharper and cost more GPU; lower tiers render fewer "
         "pixels. Tested on this engine: 4K (1) was slower than 1080p (3); 2K (2) "
         "gave the best balance."},
        {std::string(kFrameRate),
         "Real frame cap. 120 is the competitive pick; 240 allowed but rarely "
         "real."},
        {std::string("softvideo"),
         "CPU decode of flat VIDEO clips (lobby/killcam) only - not 3D "
         "rendering. Leave ON."},
        {std::string("cores"),
         "VM CPU slice. Measured: CODM peaks at 3.56 of 4 vCPU - 4 is the sweet "
         "spot, and never more than the physical core count. Needs GameLoop restart."},
        {std::string("mem_gb"),
         "VM RAM slice. Measured: the guest used 2.7 GB of 6 - more RAM only "
         "takes headroom from Windows. Needs GameLoop restart."},
    };
    return kTable;
}

std::string local_user_config_raw(const db::Connection& con, std::string_view pkg) {
    std::vector<db::Value> p;
    // The key name is owned by keymaps so there is exactly one place where
    // "androws.<pkg>.local_user_config" is spelled.
    p.emplace_back(keymaps::local_user_config_key(pkg));

    const auto v = con.query_one("SELECT value FROM configs WHERE key=?", p);
    if (!v || v->is_null()) return "{}";
    return v->as_text();
}

std::string host_config_raw(const db::Connection& con, std::string_view pkg) {
    std::vector<db::Value> p;
    p.emplace_back(cfg_key(pkg, "host_config"));

    const auto v = con.query_one("SELECT value FROM configs WHERE key=?", p);
    if (!v || v->is_null()) return "{}";
    return v->as_text();
}

int current_clarity(const db::Connection& con, std::string_view pkg) {
    const json j = parse_or_empty(local_user_config_raw(con, pkg));
    const auto it = j.find(std::string(kClarity));
    if (it == j.end()) return -1;
    if (it->is_number_integer()) return it->get<int>();
    if (it->is_number()) return static_cast<int>(it->get<double>());
    return -1;
}

db::Op set_clarity_op(std::string_view pkg, std::string_view current_json, int level) {
    json j = parse_or_empty(current_json);
    const std::string before = describe_before(j, kClarity);
    j[std::string(kClarity)] = level;

    db::Op op;
    op.sql = "UPDATE configs SET value=? WHERE key=?";
    op.params = {j.dump(-1, ' ', false), keymaps::local_user_config_key(pkg)};
    op.describe = "clarity " + before + " -> " + std::to_string(level);
    return op;
}

db::Op set_flag_op(std::string_view pkg, std::string_view current_json, std::string_view flag,
                   bool value) {
    json j = parse_or_empty(current_json);
    const std::string before = describe_before(j, flag);
    j[std::string(flag)] = value;

    db::Op op;
    op.sql = "UPDATE configs SET value=? WHERE key=?";
    op.params = {j.dump(-1, ' ', false), keymaps::local_user_config_key(pkg)};
    op.describe = std::string(flag) + " " + before + " -> " + (value ? "true" : "false");
    return op;
}

std::vector<std::string> clarity_verify(const db::Connection& con, std::string_view pkg,
                                        int level) {
    const int now = current_clarity(con, pkg);
    const bool ok = now == level;

    return {"verify clarity: wrote " + std::to_string(level) + ", re-read " +
            std::to_string(now) + " -> " + (ok ? "OK" : "MISMATCH")};
}

} // namespace glt::perf