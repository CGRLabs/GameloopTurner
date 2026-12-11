#include "glt/core/fixes.hpp"

#include "glt/core/db.hpp"
#include "glt/core/keymaps.hpp"
#include "glt/core/log.hpp"
#include "glt/core/paths.hpp"
#include "glt/core/perf.hpp"
#include "glt/core/procs.hpp"
#include "glt/core/registry.hpp"
#include "glt/core/strings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <tuple>

namespace glt::fixes {
namespace {

using json = nlohmann::json;

// ── Reverse-engineered constants ─────────────────────────────────────────────

// The three GameLoop modes this tool understands.
//
// 145      Multiplayer      — the mode that works for all three game types
// 146      Battle Royale
// 531686   DMZ (搜打撤)
//
// Their flat solution ids are NOT hardcoded: pick_flat() discovers a 0-rule
// layout at runtime, which is what lets this work on a machine where Tencent
// renumbered anything.
constexpr std::string_view kModeMultiplayer = "145";
constexpr std::string_view kModeBr = "146";
constexpr std::string_view kModeDmz = "531686";

constexpr std::string_view kSolDmz = "1063553";
constexpr std::string_view kSolBr = "146";
constexpr std::string_view kNameDmz = "DMZ";
constexpr std::string_view kNameBr = "Battle Royale";

// Files the engine keeps in ano_tmp as its LOCAL template/integrity source:
//   ob_*.zip        the packed keymap configs it re-extracts smk.conf from
//   config2.dat.*   signature-check state
//   cache_crc.dat   integrity cache
//   cache_md5.dat   integrity cache
//
// The engine regenerates these at will — verified: the pack reappeared
// mid-session and caused no switch once smk.conf was locked. So the quarantine
// is best-effort deprivation of restore material; the DURABLE kill-switch is
// the read-only attribute on smk.conf, because the runtime restore cannot
// overwrite a read-only file.
constexpr std::wstring_view kQuarantinePatterns[] = {
    L"ob_*.zip", L"config2.dat.*", L"cache_crc.dat", L"cache_md5.dat",
};

// ── smk.conf file blinding ───────────────────────────────────────────────────

// Removes the jump-trigger templates from the smk.conf FILE.
//
// The engine reads both the DB row and this file, so blinding only the DB
// leaves the trigger live. Backs up, unlocks, rewrites, and reports whether
// anything actually changed.
std::vector<std::string> blind_smk_file(const std::vector<int>& tex_ids, bool dry_run) {
    std::vector<std::string> notes;

    const std::wstring fp = paths::smk_conf();
    if (fp.empty()) {
        notes.push_back("smk.conf: not found, file blinding skipped");
        return notes;
    }

    std::string text;
    if (!str::read_file(fp, text)) {
        notes.push_back("smk.conf: read failed");
        return notes;
    }

    bool changed = false;
    for (const int tid : tex_ids) {
        keymaps::TexMatch m;
        if (keymaps::blind_tex_in_text(text, tid, &m)) {
            changed = true;
            notes.push_back("smk.conf: blind Tex " + std::to_string(tid) + " (" + m.comm + ")");
        } else {
            // Absent is success: one fewer jump path to remove, not a failure.
            notes.push_back("smk.conf: Tex " + std::to_string(tid) + " already absent (ok)");
        }
    }

    if (!changed) return notes;
    if (dry_run) {
        notes.insert(notes.begin(), "DRYRUN: smk.conf templates would be removed");
        return notes;
    }

    const std::wstring bak = fp + L".bak-" + str::timestamp_compact_w();
    if (str::copy_file(fp, bak)) {
        notes.push_back("smk.conf backup: " + str::to_utf8(bak));
    } else {
        notes.push_back("smk.conf: backup FAILED, aborting file blind");
        return notes;
    }

    // MUST clear the read-only lock before overwriting — quarantine sets it on
    // purpose, and the runtime restore is blocked by exactly this attribute.
    // _blind_smk_file in the Python build cleared it first too; skipping this
    // would make the whole fix a silent no-op on a quarantined machine.
    str::set_readonly(fp, false);

    if (!str::write_file(fp, text)) {
        notes.push_back("smk.conf: write FAILED");
        return notes;
    }

    notes.push_back("smk.conf: written (binary mode, LF endings preserved)");
    return notes;
}

bool smk_file_is_readonly() {
    const std::wstring fp = paths::smk_conf();
    return !fp.empty() && str::is_readonly(fp);
}

} // namespace

// ── Identity / registry ──────────────────────────────────────────────────────

std::string_view key_name(Key k) {
    switch (k) {
        case Key::AutoSwitch: return "autoswitch";
        case Key::Latency:    return "latency";
        case Key::NoFrameGen: return "noframegen";
        case Key::Priority:   return "priority";
    }
    return "unknown";
}

const std::vector<Def>& registry() {
    // pages.py::FIXES, carried over with its wording intact. The "why" strings
    // are the only record of WHY each fix exists and what was empirically
    // observed, so they are not paraphrased.
    static const std::vector<Def> kRegistry = {
        {Key::AutoSwitch, Page::Keymaps, true,
         "Fix Auto-Switching",
         "Flattens every smart layout in the active mode, reads the jump-trigger "
         "Tex templates from GameLoop's own jump table, removes them from "
         "Configs.db and smk.conf, locks smk.conf read-only and quarantines the "
         "engine's local template pack. The read-only lock is the durable part: "
         "the runtime restore cannot overwrite it. If the engine reverts "
         "something anyway, the drift alert fires.",
         "Reversible via backups. If GameLoop updates, re-run this "
         "(a new smk.conf ships writable with the templates back)."},

        {Key::Latency, Page::Performance, false, "Low-latency ON",
         "Smaller frame queue = best feel-per-cost.",
         "Some GameLoop builds do not carry this key; it is then reported as "
         "unsupported instead of being created."},

        {Key::NoFrameGen, Page::Performance, false, "Frame-gen OFF",
         "Fake frames add input lag. Real fps > fake fps.",
         "Some GameLoop builds do not carry this key; it is then reported as "
         "unsupported instead of being created."},

        {Key::Priority, Page::VmPriority, false, "Set live process priorities",
         "Emulator+VM -> High, UI -> High, Assistant -> Above, DldSvr -> Below. "
         "Applies to running processes now - resets on exit.",
         "Requires admin (SeDebugPrivilege) to reach SYSTEM-owned processes. "
         "Priorities reset when GameLoop exits."},
    };
    return kRegistry;
}

std::vector<Def> for_page(Page p) {
    std::vector<Def> out;
    for (const auto& d : registry()) {
        if (d.page == p) out.push_back(d);
    }
    // Stable partition so starred entries lead, without disturbing registry
    // order within each group.
    std::stable_partition(out.begin(), out.end(), [](const Def& d) { return d.star; });
    return out;
}

const Def* find(Key k) {
    for (const auto& d : registry()) {
        if (d.key == k) return &d;
    }
    return nullptr;
}

std::wstring require_db() {
    const std::wstring dbp = paths::appdata_db();
    if (dbp.empty()) {
        throw db::Error(
            "Configs.db not found - is GameLoop installed/launched for this user?");
    }
    return dbp;
}

std::vector<int> blind_tex_ids() {
    // Primary series + the 20000-offset twin series.
    constexpr int kPrimary[] = {10004, 10046};
    std::vector<int> ids;
    for (int id : kPrimary) {
        ids.push_back(id);
        ids.push_back(id + 20000);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

bool needs_gameloop_closed(const std::vector<Key>& keys) {
    // Everything that writes Configs.db or smk.conf. Priority changes apply to
    // running processes and must NOT require a close.
    for (Key k : keys) {
        switch (k) {
            case Key::Priority:
                continue;
            default:
                return true;
        }
    }
    return false;
}

// ── Individual fixes ─────────────────────────────────────────────────────────

std::vector<std::string> quarantine(bool dry_run) {
    std::vector<std::string> notes;

    const std::wstring ano = paths::ano_tmp_dir();
    if (ano.empty() || !str::dir_exists(ano)) {
        notes.push_back("ano_tmp: not found (no GameLoop version dir?)");
        return notes;
    }

    const std::wstring quar = paths::ano_tmp_quarantine_dir();

    int found = 0;
    // `pattern` is a std::wstring_view, not a pointer: each element of the
    // array decays to `const wchar_t*`, and writing `const auto*` for that
    // would declare a pointer to the POINTER.
    for (const std::wstring_view pattern : kQuarantinePatterns) {
        for (const auto& name : str::glob(ano, pattern)) {
            const std::wstring src = str::path_join(ano, name);
            if (!str::file_exists(src)) continue;

            ++found;
            if (dry_run) {
                notes.push_back("DRYRUN: would quarantine " + str::to_utf8(name));
                continue;
            }

            if (!str::create_dirs(quar)) {
                notes.push_back("quarantine FAILED: cannot create " + str::to_utf8(quar));
                continue;
            }

            const std::wstring dst = str::path_join(quar, name);
            if (str::move_file(src, dst)) {
                notes.push_back("quarantined: " + str::to_utf8(name));
            } else {
                notes.push_back("quarantine FAILED: " + str::to_utf8(name) +
                                " (file may be in use)");
            }
        }
    }

    if (dry_run) {
        notes.insert(notes.begin(), "DRYRUN: " + std::to_string(found) +
                                       " ano_tmp item(s) to quarantine");
        return notes;
    }

    // The read-only lock is the part that actually holds. The pack regenerates;
    // the lock does not, because the runtime restore cannot overwrite a
    // read-only file.
    const std::wstring smk = paths::smk_conf();
    if (!smk.empty() && str::set_readonly(smk, true)) {
        notes.push_back("smk.conf -> read-only (engine re-burn blocked)");
    } else {
        notes.push_back("smk.conf read-only NOT set (missing?)");
    }

    if (found == 0) notes.push_back("ano_tmp template pack already quarantined");
    return notes;
}

std::vector<std::string> set_clarity(int level, bool dry_run) {
    const std::wstring dbp = require_db();

    std::string current;
    {
        db::Connection con(dbp);
        current = perf::local_user_config_raw(con, paths::kPkg);
    }

    // The verify callback re-reads through a fresh query, which is what proves
    // the bytes are in the file rather than merely in our buffer.
    const std::string pkg(paths::kPkg);
    return db::guarded_updates(dbp, {perf::set_clarity_op(pkg, current, level)}, dry_run,
                               [pkg, level](const db::Connection& c) {
                                   return perf::clarity_verify(c, pkg, level);
                               })
        .notes;
}

std::vector<std::string> set_latency(bool dry_run) {
    const std::wstring dbp = require_db();

    std::string current;
    {
        db::Connection con(dbp);
        current = perf::local_user_config_raw(con, paths::kPkg);
    }

    return db::guarded_updates(
               dbp,
               {perf::set_flag_op(paths::kPkg, current, perf::kLowLatency,
                                  perf::kLowLatencyValue)},
               dry_run)
        .notes;
}

std::vector<std::string> set_no_frame_gen(bool dry_run) {
    const std::wstring dbp = require_db();

    std::string current;
    {
        db::Connection con(dbp);
        current = perf::local_user_config_raw(con, paths::kPkg);
    }

    return db::guarded_updates(
               dbp,
               {perf::set_flag_op(paths::kPkg, current, perf::kFrameGen, perf::kFrameGenValue)},
               dry_run)
        .notes;
}

std::vector<std::string> set_priorities(bool dry_run) {
    if (dry_run) return {"DRYRUN: priorities preview"};
    return procs::set_priorities();
}

// ── fullchain ────────────────────────────────────────────────────────────────

std::vector<std::string> disable_auto_switch(bool dry_run) {
    const std::wstring dbp = require_db();

    std::vector<db::Op> ops;
    std::vector<std::string> head;

    std::optional<keymaps::Solution> pick;
    std::string active_mode;
    std::vector<int> tex_ids;
    std::string smk;
    bool recentlyused_present = false;

    {
        db::Connection con(dbp);

        // The ACTIVE mode, discovered from lastmodeid. Newer GameLoop builds
        // ship a single mode (13); the classic one uses 145.
        active_mode = keymaps::read_lastmodeid(con, paths::kPkg)
                          .value_or(std::string(kModeMultiplayer));

        std::vector<keymaps::Solution> active_sols;
        for (const auto& s : keymaps::solutions(con, paths::kPkg)) {
            if (s.mode == active_mode) active_sols.push_back(s);
        }

        // The Tex ids that can jump the engine out of this mode, read from the
        // engine's own jump table (fallback: the known fixed list, for older
        // builds whose table carries no ModeID attributes).
        tex_ids = keymaps::jump_tex_ids(con, paths::kPkg, active_mode);
        if (tex_ids.empty()) tex_ids = blind_tex_ids();
        head.push_back("jump triggers: " + std::to_string(tex_ids.size()) +
                       " Tex id(s) derived from the engine jump table");

        // 1. Flatten every smart layout inside the active mode. On the newer
        //    single-mode keymap that is all of the engine's switch rules; on
        //    the classic one it is mode 145's four solutions ('Multi Player'
        //    with 93 rules is one runtime solution-flip from auto-switching).
        for (const auto& s : active_sols) {
            if (s.rule_count == 0) continue;

            auto flat_ops = keymaps::flatten_user_blob_ops(con, paths::kPkg, s.mode, s.sol);
            if (!flat_ops.empty()) {
                ops.insert(ops.end(), flat_ops.begin(), flat_ops.end());
                head.push_back("flatten '" + s.name + "': stripped to 0 rules");
            } else {
                head.push_back("flatten '" + s.name + "': already 0 rules");
            }
        }

        // 2. Pin a flat layout in the active mode. If none reports flat yet,
        //    pin the solution with the fewest rules - the flatten above runs in
        //    the same transaction, so it lands flat.
        pick = keymaps::pick_flat_for_mode(active_sols, active_mode, "mp");
        if (!pick) {
            for (const auto& s : active_sols) {
                if (!pick || s.rule_count < pick->rule_count) pick = s;
            }
        }
        if (!pick) {
            throw db::Error("no keymap layout found on this PC");
        }

        auto pin_ops = keymaps::pin_flat_ops(con, paths::kPkg, pick->mode, pick->sol);
        ops.insert(ops.end(), pin_ops.begin(), pin_ops.end());
        head.push_back("pin: " + pick->name + " (" + pick->sol + ")");

        recentlyused_present = keymaps::read_recentlyused(con, paths::kPkg).has_value();

        // 3. Legacy DMZ/BR destinations, when the build has them. The official
        //    source check below skips the whole block on builds without them.
        for (const auto& [mode, sol, name] :
             {std::tuple{kModeDmz, kSolDmz, kNameDmz}, std::tuple{kModeBr, kSolBr, kNameBr}}) {
            const auto official = keymaps::read_official_blob(con, paths::kPkg, mode, sol);
            if (!official || official->empty()) {
                head.push_back("flatten " + std::string(name) +
                               ": official source missing, skipped");
                continue;
            }

            auto reg = keymaps::register_mode_ops(paths::kPkg, mode, sol, name);
            ops.insert(ops.end(), reg.begin(), reg.end());

            db::Op blob = keymaps::set_user_blob_op(paths::kPkg, mode, sol,
                                                    keymaps::flatten_blob(*official, sol, name));
            blob.describe = "flat user blob " + std::string(mode) + "/" + std::string(sol) +
                            " (0 rules)";
            ops.push_back(std::move(blob));

            head.push_back("flatten " + std::string(name) + ": registered + 0-rule blob");
            if (recentlyused_present) {
                // scrub_recent_op still speaks mode 145; on the newer keymap the
                // recentlyused pointer is engine noise anyway.
                if (active_mode == std::string(kModeMultiplayer)) {
                    ops.push_back(keymaps::scrub_recent_op(paths::kPkg, 145));
                } else {
                    head.push_back("scrub recentlyused: pointer noise on this build, skipped");
                }
            } else {
                head.push_back("scrub recentlyused: absent on this build, skipped");
            }
        }

        // 4. Blind the DB mirror in the same transaction.
        if (auto v = keymaps::read_smk(con, paths::kPkg)) smk = *v;
    }

    std::vector<std::string> blinded;
    for (const int tid : tex_ids) {
        keymaps::TexMatch m;
        if (keymaps::blind_tex_in_text(smk, tid, &m)) {
            blinded.push_back("blind Tex " + std::to_string(tid) + " (" + m.comm + ")");
            head.push_back("blind: Tex " + std::to_string(tid) + " trigger removed (" +
                           m.comm + ")");
        } else {
            head.push_back("blind: Tex " + std::to_string(tid) + " already absent (ok)");
        }
    }
    if (!blinded.empty()) {
        auto op = keymaps::set_smk_op(paths::kPkg, smk);
        op.describe = str::join(blinded, " + ");
        ops.push_back(std::move(op));
    }

    // ONE transaction → ONE backup → ONE rollback.
    auto res = db::guarded_updates(dbp, ops, dry_run);

    std::vector<std::string> notes = head;
    notes.insert(notes.end(), res.notes.begin(), res.notes.end());

    // The file half and the quarantine are best-effort hardening that runs
    // AFTER the database commit, exactly as in the Python build. Failing them
    // must not invalidate the committed database work.
    try {
        auto file_notes = blind_smk_file(tex_ids, dry_run);
        notes.insert(notes.end(), file_notes.begin(), file_notes.end());
    } catch (const std::exception& e) {
        notes.push_back(std::string("smk.conf blinding FAILED: ") + e.what());
    }

    try {
        auto q_notes = quarantine(dry_run);
        notes.insert(notes.end(), q_notes.begin(), q_notes.end());
    } catch (const std::exception& e) {
        notes.push_back(std::string("quarantine FAILED: ") + e.what());
    }

    return notes;
}

// ── Allocation ───────────────────────────────────────────────────────────────

std::vector<std::string> apply_alloc(int cores, int mem_gb, bool dry_run) {
    const auto host = procs::host_resources();

    if (dry_run) {
        return {"DRYRUN: alloc " + std::to_string(cores) + "c/" + std::to_string(mem_gb) +
                "GB (host " + std::to_string(host.cores) + "c/" +
                std::to_string(host.mem_gb) + "GB)"};
    }

    reg::HostResources h;
    h.cores = host.cores;
    h.physical_cores = host.physical_cores;
    h.mem_gb = host.mem_gb;
    h.commit_total_gb = host.commit_total_gb;
    h.commit_limit_gb = host.commit_limit_gb;

    // Throws when the request would starve Windows; the UI shows the message.
    auto notes = reg::set_perf(cores, mem_gb, h);
    log::info("alloc -> " + std::to_string(cores) + "c/" + std::to_string(mem_gb) + "GB");
    return notes;
}

// ── State detection ──────────────────────────────────────────────────────────

std::vector<Key> detect_applied() {
    std::vector<Key> applied;

    const std::wstring dbp = paths::appdata_db();
    if (dbp.empty()) return applied;

    try {
        db::Connection con(dbp);
        const std::string active_mode = keymaps::read_lastmodeid(con, paths::kPkg)
                                            .value_or(std::string(kModeMultiplayer));

        // The DB smk mirror is dormant (the engine re-fills it harmlessly), so
        // cleanliness is judged on the smk.conf FILE, which is what actually
        // drives scene detection. The Tex ids come from the engine's jump
        // table when it has them.
        std::vector<int> blind_ids = keymaps::jump_tex_ids(con, paths::kPkg, active_mode);
        if (blind_ids.empty()) blind_ids = blind_tex_ids();

        const std::wstring smk_path = paths::smk_conf();
        bool tex_clean = false;
        if (!smk_path.empty()) {
            std::string text;
            if (str::read_file(smk_path, text)) {
                const auto ids = keymaps::tex_ids_in_text(text);
                tex_clean = true;
                for (int id : blind_ids) {
                    if (std::find(ids.begin(), ids.end(), id) != ids.end()) tex_clean = false;
                }
            }
        }

        bool pin_ok = false, active_all_flat = true, saw_active = false;
        std::optional<std::string> active_solution;
        {
            std::vector<db::Value> p; // keymap_mode.unlogin.<pkg>.<active mode>
            p.emplace_back(keymaps::mode_key(paths::kPkg, active_mode));
            if (auto v = con.query_one("SELECT value0 FROM key_map_configs_cache_official WHERE key=?", p)) {
                try {
                    const auto j = json::parse(v->as_text());
                    if (j.contains("lastSolutionId") && j["lastSolutionId"].is_string()) {
                        active_solution = j["lastSolutionId"].get<std::string>();
                    }
                } catch (...) {
                    // A malformed mode row just means "no active solution".
                }
            }
        }
        for (const auto& s : keymaps::solutions(con, paths::kPkg)) {
            if (s.mode != active_mode) continue;
            saw_active = true;
            if (s.rule_count != 0) active_all_flat = false;
            // pin: the ACTIVE mode's ACTIVE solution has 0 rules. A flat
            // layout that is NOT selected cannot be the pin target - one mode
            // can hold several solutions, flat and smart side by side.
            if (s.rule_count == 0 && active_solution && *active_solution == s.sol) {
                pin_ok = true;
            }
        }
        if (!saw_active) active_all_flat = false;

        // The durable guarantee is the read-only lock. The engine regenerates
        // the ano_tmp pack at will, so quarantining it proves nothing on its
        // own - the lock state is what matters.
        const bool quar_ok = smk_file_is_readonly();

        if (pin_ok && active_all_flat && tex_clean && quar_ok) {
            applied.push_back(Key::AutoSwitch);
        }
    } catch (const std::exception& e) {
        log::warn(std::string("detect_applied: ") + e.what());
    }

    return applied;
}

} // namespace glt::fixes