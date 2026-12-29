#include "glt/ui/app.hpp"

#include "glt/core/db.hpp"
#include "glt/core/bundle.hpp"
#include "glt/core/i18n.hpp"
#include "glt/core/journal.hpp"
#include "glt/core/log.hpp"
#include "glt/core/paths.hpp"
#include "glt/core/netinfo.hpp"
#include "glt/core/perf.hpp"
#include "glt/core/registry.hpp"
#include "glt/core/report.hpp"
#include "glt/core/settings.hpp"
#include "glt/core/strings.hpp"
#include "glt/core/update.hpp"
#include "glt/ui/theme.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj_core.h>

namespace glt::ui {

using glt::i18n::tr;

const char* page_title(Page p) {
    switch (p) {
        case Page::Dashboard:   return tr("Dashboard");
        case Page::Keymaps:     return tr("Keymaps");
        case Page::Performance: return tr("Performance");
        case Page::VmPriority:  return tr("VM & Priority");
        case Page::Network:     return tr("Network & Servers");
        case Page::Backups:     return tr("Backups");
        case Page::Settings:    return tr("Settings");
        case Page::Logs:        return tr("Logs");
    }
    return "?";
}

std::string drift_text(DriftState s) {
    switch (s) {
        case DriftState::NoBaseline: return std::string(tr("Monitor idle"));
        case DriftState::Stable:     return std::string(tr("Protected"));
        case DriftState::Drifted:    return std::string(tr("Drifted"));
    }
    return "?";
}

bool drift_is_warn(DriftState s) { return s == DriftState::Drifted; }

namespace {

std::vector<fixes::Key> detect_applied_safe() {
    try {
        return fixes::detect_applied();
    } catch (...) {
        return {};
    }
}

} // namespace

// ── Lifecycle ────────────────────────────────────────────────────────────────

App::App() : ui_thread_id_(std::this_thread::get_id()) {
    settings::load();
    host_ = procs::host_resources();
    drift_ = std::make_unique<drift::DriftMonitor>();
}

App::~App() { shutdown(); }

void App::startup() {
    // Lightweight synchronous init for CLI commands (--create-bundle, etc.):
    // those run synchronously against core and exit, so starting polling or
    // HTTP update workers here would only add delay and join cost.
    log("GameLoop Tuner started.", log::Level::Info);
    language_ = i18n::init();
    {
        const auto saved = i18n::load_choice();
        language_auto_ = !saved || str::ascii_lower(str::trim(*saved)) == "auto";
    }
}

void App::startup_gui_async() {
    log("GameLoop Tuner started (v" + std::string(report::kVersion) + ").", log::Level::Info);
    log("GameLoop root: " +
            (paths::install_root().empty() ? std::string("not found yet")
                                           : str::to_utf8(paths::install_root())),
        log::Level::Info);

    // Parallel independent refreshes (each spawns its own guarded worker).
    refresh_host();
    refresh_dashboard();
    refresh_backups();
    refresh_guest_dns();
    refresh_discovered_installs();
    ensure_first_run_baseline(); // capture the original settings once, quietly

    spawn_worker([this] {
        const auto cfg = settings::get();

        // Stage 1: discover already-applied fixes (SQLite reads off UI thread).
        const auto applied = detect_applied_safe();
        post([this, applied] {
            applied_ = applied;
            if (!applied_.empty()) {
                std::vector<std::string> names;
                for (fixes::Key k : applied_) names.emplace_back(fixes::key_name(k));
                log("Detected active fixes: " + str::join(names, ", "), log::Level::Info);
            }
        });
        startup_steps_done_.store(1);

        // Stage 2: drift baseline (can take a moment when Configs.db is busy).
        if (!paths::appdata_db().empty()) {
            std::scoped_lock op_lock(drift_op_mutex_);
            drift_->set_baseline();
            drift_->set_interval_s(cfg.drift_interval_s);
            if (cfg.drift_watch && !shutting_down_.load()) {
                drift_->start(cfg.drift_interval_s);
                post([this] { drift_state_ = DriftState::Stable; });
            } else {
                post([this] { drift_state_ = DriftState::NoBaseline; });
            }
        } else {
            post([this] {
                log("Configs.db not found. If GameLoop is installed in a custom location "
                    "or under another profile, choose it in Settings -> GameLoop Locations.",
                    log::Level::Warning);
                drift_state_ = DriftState::NoBaseline;
            });
        }
        startup_steps_done_.store(2);

        if (cfg.auto_update_check) {
            post([this] { check_update(false); });
        }

        // Re-detect drift once dashboard refresh finishes so the UI doesn't
        // show "Monitor idle" while baseline was actually captured.
        post([this] {
            const auto cfg_now = settings::get();
            if (cfg_now.drift_watch && drift_ && !paths::appdata_db().empty()) {
                drift_state_ = DriftState::Stable;
            }
            startup_steps_done_.store(4);
            startup_finished_.store(true);
        });
    });
}

void App::apply_drift_settings() {
    const auto cfg = settings::get();
    spawn_worker([this, cfg] {
        std::scoped_lock op_lock(drift_op_mutex_);
        if (!drift_ || shutting_down_.load()) return;
        drift_->stop();
        if (cfg.drift_watch) {
            drift_->set_baseline();
            const int iv = settings::get().drift_interval_s;
            drift_->set_interval_s(iv);
            if (!shutting_down_.load()) drift_->start(iv);
            post([this] {
                if (!shutting_down_.load()) drift_state_ = DriftState::Stable;
            });
        } else {
            post([this] {
                if (!shutting_down_.load()) drift_state_ = DriftState::NoBaseline;
            });
        }
    });
}

void App::shutdown() {
    if (shutdown_done_) return;
    shutdown_done_ = true;
    shutting_down_.store(true);

    {
        std::scoped_lock op_lock(drift_op_mutex_);
        if (drift_) drift_->stop(); // condition-variable wake -> fast
    }

    for (auto& slot : workers_) {
        if (slot.thread.joinable()) slot.thread.join();
    }
    workers_.clear();

    drift_.reset();

    std::deque<std::function<void()>> dropped;
    {
        std::scoped_lock lock(queue_mutex_);
        dropped.swap(queue_);
    }
}

// ── Settings ─────────────────────────────────────────────────────────────────

void App::save_app_settings(const settings::UserSettings& s, bool rescan_paths) {
    const auto old = settings::get();
    if (!settings::save(s)) {
        log("Failed to save settings.json (check folder permissions).", log::Level::Error);
        toast("Could not save settings", log::Level::Error);
        return;
    }

    theme::set_accent(s.accent);
    if (old.drift_watch != s.drift_watch || old.drift_interval_s != s.drift_interval_s) {
        apply_drift_settings();
    }

    if (rescan_paths) {
        reload_locations();
    } else {
        refresh_dashboard();
    }
}

void App::reset_app_settings() {
    const auto defaults = settings::reset_defaults();
    theme::set_accent(defaults.accent);
    paths::invalidate_cache();
    apply_drift_settings();
    reload_locations();
    toast("Settings reset to defaults.", log::Level::Success);
}

void App::reload_locations() {
    paths::invalidate_cache();
    if (!drift_) return;

    log_group("Re-scanning GameLoop locations");
    spawn_worker([this] {
        {
            std::scoped_lock op_lock(drift_op_mutex_);
            if (drift_) drift_->stop();
        }
        const std::wstring root = paths::install_root();
        const std::wstring db = paths::appdata_db();
        const auto applied = detect_applied_safe();

        if (drift_ && !db.empty()) {
            drift_->set_baseline();
        }

        post([this, root, db, applied] {
            applied_ = applied;
            const auto cfg = settings::get();
            if (cfg.drift_watch && !db.empty() && drift_) {
                std::scoped_lock op_lock(drift_op_mutex_);
                drift_->set_interval_s(cfg.drift_interval_s);
                drift_->start(cfg.drift_interval_s);
                drift_state_ = DriftState::Stable;
            } else {
                drift_state_ = DriftState::NoBaseline;
            }

            log("Install root: " + (root.empty() ? std::string("not found") : str::to_utf8(root)),
                root.empty() ? log::Level::Warning : log::Level::Info);
            log("Configs.db: " + (db.empty() ? std::string("not found") : str::to_utf8(db)),
                db.empty() ? log::Level::Warning : log::Level::Info);

            refresh_host();
            refresh_dashboard();
            refresh_backups();
            refresh_guest_dns();
            refresh_discovered_installs();
            ensure_first_run_baseline(); // retry if GameLoop was missing on first launch
            toast("Locations re-scanned.", root.empty() || db.empty() ? log::Level::Warning
                                                                     : log::Level::Success);
        });
    });
}

void App::refresh_discovered_installs() {
    spawn_worker([this] {
        auto roots = paths::discover_install_roots();
        post([this, roots = std::move(roots)]() mutable {
            discovered_installs_ = std::move(roots);
        });
    });
}

void App::set_dry_run(bool v) {
    auto cfg = settings::get();
    cfg.dry_run = v;
    if (!settings::save(cfg)) {
        log("Could not save dry-run preference.", log::Level::Warning);
    }
}

// ── Language ─────────────────────────────────────────────────────────────────

void App::choose_language(std::string_view code) {
    const std::string c = str::ascii_lower(str::trim(code));

    if (c.empty() || c == "auto") {
        language_auto_ = true;
        i18n::save_choice("auto");
        const std::string detected = i18n::detect_system_language();
        if (!i18n::set_language(detected)) i18n::set_language("en");
        language_ = std::string(i18n::current());
        log("UI language: " + language_ + " (auto).", log::Level::Info);
        return;
    }

    if (i18n::set_language(c)) {
        language_auto_ = false;
        i18n::save_choice(c);
        language_ = c;
        log("UI language: " + c + " (saved choice).", log::Level::Info);
        return;
    }

    log("UI language '" + c + "' is not available; keeping " + language_ + ".",
        log::Level::Warning);
}

// ── Worker tracking & UI queue ───────────────────────────────────────────────

void App::spawn_worker(std::function<void()> fn) {
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::thread t([this, fn = std::move(fn), done]() mutable {
        struct DoneGuard {
            std::shared_ptr<std::atomic<bool>> flag;
            ~DoneGuard() { flag->store(true); }
        } guard{done};

        try {
            fn();
        } catch (const std::exception& e) {
            const std::string msg = e.what();
            glt::log::error("worker exception: " + msg);
            post([this, msg] {
                if (!shutting_down_.load()) {
                    log("Background task error: " + msg, log::Level::Error);
                    busy_.store(false);
                }
            });
        } catch (...) {
            glt::log::error("worker exception: unknown");
            post([this] {
                if (!shutting_down_.load()) {
                    log("Background task failed unexpectedly.", log::Level::Error);
                    busy_.store(false);
                }
            });
        }
    });

    workers_.push_back(WorkerSlot{std::move(t), std::move(done)});
}

void App::reap_workers() {
    for (auto it = workers_.begin(); it != workers_.end();) {
        if (it->done && it->done->load(std::memory_order_acquire)) {
            if (it->thread.joinable()) it->thread.join();
            it = workers_.erase(it);
        } else {
            ++it;
        }
    }
}

void App::post(std::function<void()> fn) {
    if (!fn || shutting_down_.load()) return;
    std::scoped_lock lock(queue_mutex_);
    if (queue_.size() >= 4096) queue_.pop_front();
    queue_.push_back(std::move(fn));
}

void App::drain() {
    if (on_ui_thread()) reap_workers();

    std::deque<std::function<void()>> batch;
    {
        std::scoped_lock lock(queue_mutex_);
        batch.swap(queue_);
    }

    for (auto& fn : batch) {
        if (!fn) continue;
        try {
            fn();
        } catch (const std::exception& e) {
            log(std::string("ui callback error: ") + e.what(), log::Level::Error);
        }
    }
}

// ── Logging ──────────────────────────────────────────────────────────────────

void App::log(std::string msg, log::Level level) {
    glt::log::write(level, msg);

    std::scoped_lock lock(log_mutex_);
    log_entries_.push_back(LogEntry{str::timestamp_time(), std::move(msg), level, false});
    if (log_entries_.size() > kMaxLogEntries) {
        log_entries_.erase(log_entries_.begin(),
                           log_entries_.begin() + (log_entries_.size() - kMaxLogEntries));
    }
}

void App::log_many(const std::vector<std::string>& msgs, log::Level level) {
    for (const auto& m : msgs) log(m, level);
}

void App::log_group(const std::string& title) {
    std::scoped_lock lock(log_mutex_);
    log_entries_.push_back(
        LogEntry{str::timestamp_time(), title, log::Level::Progress, true});
}

void App::clear_log() {
    std::scoped_lock lock(log_mutex_);
    log_entries_.clear();
    glt::log::clear_mem();
}

std::vector<LogEntry> App::log_snapshot() const {
    std::scoped_lock lock(log_mutex_);
    return log_entries_;
}

std::size_t App::log_count() const {
    std::scoped_lock lock(log_mutex_);
    return log_entries_.size();
}

// ── Navigation ───────────────────────────────────────────────────────────────

void App::show_page(Page p) {
    if (p == Page::VmPriority) p = Page::Performance;
    page_ = p;
    if (p == Page::Dashboard || p == Page::Performance || p == Page::Keymaps) {
        refresh_dashboard();
    }
    if (p == Page::Backups) refresh_backups();
    if (p == Page::Network) {
        if (network_.last_refresh.time_since_epoch().count() == 0) refresh_network();
        refresh_guest_dns();
    }
}

// ── Pending queue ────────────────────────────────────────────────────────────

void App::toggle_pending(fixes::Key k, bool on) {
    const auto pit = std::find(pending_.begin(), pending_.end(), k);
    if (on) {
        if (pit == pending_.end()) pending_.push_back(k);
    } else if (pit != pending_.end()) {
        pending_.erase(pit);
    }
}

void App::set_alloc_pending(int cores, int mem_gb, bool on) {
    alloc_cores_ = cores;
    alloc_mem_gb_ = mem_gb;
    alloc_pending_ = on;
}

void App::set_clarity_pending(int level, bool on) {
    clarity_level_ = level;
    clarity_pending_ = on;
}

void App::clear_pending() {
    pending_.clear();
    alloc_pending_ = false;
    clarity_pending_ = false;
    log("Queued changes cleared.", log::Level::Info);
}

bool App::is_queued(fixes::Key k) const {
    return std::find(pending_.begin(), pending_.end(), k) != pending_.end();
}

bool App::is_applied(fixes::Key k) const {
    return std::find(applied_.begin(), applied_.end(), k) != applied_.end();
}

bool App::is_pending(fixes::Key k) const { return is_queued(k); }

int App::pending_count() const {
    int n = static_cast<int>(pending_.size());
    if (alloc_pending_) ++n;
    if (clarity_pending_) ++n;
    return n;
}

// ── Host ─────────────────────────────────────────────────────────────────────

int App::recommended_cores() const {
    return perf::recommend_vm(host_.physical_cores, host_.cores, host_.mem_gb).cores;
}

int App::recommended_mem_gb() const {
    return perf::recommend_vm(host_.physical_cores, host_.cores, host_.mem_gb).mem_gb;
}

int App::max_cores() const {
    int c = std::max(2, perf::recommend_vm(host_.physical_cores, host_.cores,
                                          host_.mem_gb).max_cores);
    if (dash_.alloc.cpu_cores && *dash_.alloc.cpu_cores > c) {
        c = static_cast<int>(*dash_.alloc.cpu_cores);
    }
    return c;
}

int App::max_mem_gb() const {
    int m = std::max(3, perf::recommend_vm(host_.physical_cores, host_.cores,
                                          host_.mem_gb).max_mem_gb);
    if (dash_.alloc.memory_gb && *dash_.alloc.memory_gb > m) {
        m = static_cast<int>(*dash_.alloc.memory_gb);
    }
    return m;
}

void App::refresh_host() {
    spawn_worker([this] {
        const auto h = procs::host_resources();
        post([this, h] {
            host_ = h;
        });
    });
}

// ── Dashboard ────────────────────────────────────────────────────────────────

void App::refresh_dashboard() {
    // UI-thread-only coalescing: rapid page switches never stack concurrent
    // SQLite gathers, and a newer request during a gather queues one follow-up.
    if (dash_refreshing_) {
        dash_refresh_again_ = true;
        return;
    }
    dash_refreshing_ = true;

    spawn_worker([this] {
        Dashboard d;
        // Engine processes only: GameLoopService is an always-on background
        // daemon shown in its own card, not a running emulator.
        d.procs = procs::running(true);
        d.service = procs::service_status();
        d.alloc = reg::perf_allocation();
        d.install_root = paths::install_root();
        d.db_path = paths::appdata_db();
        d.build_dir = paths::app_version_dir(d.install_root);
        d.drive = disk::game_drive_status(d.install_root);

        if (!d.db_path.empty()) {
            try {
                db::Connection con(d.db_path, 5000);

                const auto dr = keymaps::drift_report(con, paths::kPkg);
                d.lastmodeid = dr.lastmodeid;
                d.mode145_solution = dr.mode145_solution;
                d.recentlyused = dr.recentlyused;
                d.active_solution = dr.active_solution;
                d.solutions = keymaps::solutions(con, paths::kPkg);
                d.jump_tags = keymaps::jump_tags(con, paths::kPkg);
                d.jump_tex_ids = keymaps::jump_tex_ids(
                    con, paths::kPkg, d.lastmodeid.value_or(std::string("145")));

                for (const auto& t : db::triggers(con)) d.triggers.push_back(t.name);

                d.local_user_config = perf::local_user_config_raw(con, paths::kPkg);
                d.host_config = perf::host_config_raw(con, paths::kPkg);
            } catch (const db::Error& e) {
                d.db_error = e.what();
            }
        }

        const std::wstring smk_path = paths::smk_conf();
        d.smk_readonly = !smk_path.empty() && str::is_readonly(smk_path);

        // ── Smart protection verdict ───────────────────────────────────────
        // Mirrors fixes::detect_applied(): every active-mode solution flat,
        // active solution pinned with 0 rules, no active-mode jump triggers in
        // smk.conf, and smk.conf read-only. The ano_tmp cache is regenerated
        // by GameLoop at will and is NOT part of the verdict (the read-only
        // lock is the durable kill-switch).
        bool active_all_flat = false;
        bool pin_ok = false;
        {
            const std::string lm = d.lastmodeid.value_or("");
            bool saw = false;
            bool all_flat = true;
            for (const auto& s : d.solutions) {
                if (s.mode != lm) continue;
                saw = true;
                if (s.rule_count != 0) all_flat = false;
                if (s.rule_count == 0 && d.active_solution && s.sol == *d.active_solution) {
                    pin_ok = true;
                }
            }
            active_all_flat = saw && all_flat;
        }
        bool triggers_clean = false;
        if (!smk_path.empty()) {
            std::string smk_text;
            if (str::read_file(smk_path, smk_text)) {
                const auto present = keymaps::tex_ids_in_text(smk_text);
                std::vector<int> watch = d.jump_tex_ids; // active-mode jump list
                if (watch.empty()) watch = {10004, 10046, 30004, 30046};
                triggers_clean = true;
                for (int id : watch) {
                    if (std::find(present.begin(), present.end(), id) != present.end()) {
                        triggers_clean = false;
                        break;
                    }
                }
            }
        }
        bool ano_clean = true;
        if (const std::wstring ano = paths::ano_tmp_dir(); !ano.empty()) {
            for (const auto* pat : {L"ob_*.zip", L"config2.dat.*", L"cache_crc.dat", L"cache_md5.dat"}) {
                if (!str::glob(ano, pat).empty()) {
                    ano_clean = false;
                    break;
                }
            }
        }
        d.smk_triggers_clean = triggers_clean;
        d.ano_tmp_clean = ano_clean;
        d.keymap_protected = active_all_flat && pin_ok && triggers_clean && d.smk_readonly;

        d.preflight = preflight::run();

        post([this, d = std::move(d)]() mutable {
            dash_ = std::move(d);
            dash_refreshing_ = false;
            if (dash_refresh_again_) {
                dash_refresh_again_ = false;
                refresh_dashboard();
            }
        });
    });
}

// ── Network / DNS ────────────────────────────────────────────────────────────

void App::refresh_network() {
    if (network_.busy) return;
    network_.busy = true;
    network_.error.clear();
    spawn_worker([this] {
        std::string err;
        auto conns = glt::core::netinfo::capture(&err);

        // Prioritise game-server / Tencent endpoints and cap ping work so a
        // large socket table cannot turn one Refresh into a 30-second scan.
        std::vector<std::string> seen;
        int pings = 0;
        auto prio_ping = [&](const auto& c) {
            if (c.remote_ip.empty() || c.remote_ip == "0.0.0.0" ||
                c.remote_ip.rfind("127.", 0) == 0 || pings >= 14) return;
            if (c.state == "LISTEN") return;
            for (const auto& s : seen) if (s == c.remote_ip) return;
            seen.push_back(c.remote_ip);
            ++pings;
            const int ms = glt::core::netinfo::ping_ms(c.remote_ip);
            for (auto& c2 : conns) {
                if (c2.remote_ip == c.remote_ip) {
                    c2.ping_ms = ms;
                    c2.reachable = (ms >= 0);
                }
            }
        };
        for (const auto& c : conns) if (c.role == "Game server") prio_ping(c);
        for (const auto& c : conns) prio_ping(c);

        const bool wifi = glt::core::netinfo::is_wifi();
        (void)wifi; // is_wifi() is cached natively and cheap for pages to query.

        post([this, conns = std::move(conns), err]() mutable {
            network_.conns = std::move(conns);
            network_.error = err;
            network_.busy = false;
            network_.last_refresh = std::chrono::steady_clock::now();
            if (!err.empty()) {
                log("Network capture: " + err, log::Level::Warning);
            } else {
                log("Network refresh complete: " + std::to_string(network_.conns.size()) +
                        " guest connections captured.",
                    log::Level::Info);
            }
        });
    });
}

void App::flush_dns_async() {
    if (network_.busy) return;
    network_.busy = true;
    spawn_worker([this] {
        const std::string out = glt::core::netinfo::flush_dns();
        post([this, out] {
            network_.busy = false;
            log_group("Flush Windows DNS");
            std::istringstream iss(out);
            std::string line;
            int shown = 0;
            while (std::getline(iss, line) && shown < 6) {
                line = std::string(str::trim(line));
                if (!line.empty()) {
                    log(line, log::Level::Info);
                    ++shown;
                }
            }
            const bool ok = out.find("Could not") == std::string::npos &&
                            out.find("Failed") == std::string::npos &&
                            out.find("timed out") == std::string::npos;
            toast(ok ? "Windows DNS cache flushed." : "DNS flush reported a problem",
                  ok ? log::Level::Success : log::Level::Warning);
        });
    });
}

void App::apply_guest_dns(std::string dns1, std::string dns2) {
    if (busy()) return;
    busy_.store(true);
    log_group("Guest DNS update");
    spawn_worker([this, dns1 = std::move(dns1), dns2 = std::move(dns2)]() mutable {
        try {
            const auto notes = glt::core::netinfo::set_guest_dns(dns1, dns2);
            const auto cur = glt::core::netinfo::read_guest_dns();
            post([this, notes, cur] {
                log_many(notes, log::Level::Success);
                guest_dns_ = cur;
                busy_.store(false);
                toast("Guest DNS updated. Restart GameLoop to apply.", log::Level::Success);
            });
        } catch (const std::exception& e) {
            const std::string what = e.what();
            post([this, what] {
                log("Guest DNS update failed: " + what, log::Level::Error);
                busy_.store(false);
                toast("DNS update failed — check details in Logs", log::Level::Error);
            });
        }
    });
}

void App::refresh_guest_dns() {
    spawn_worker([this] {
        const auto cur = glt::core::netinfo::read_guest_dns();
        post([this, cur] { guest_dns_ = cur; });
    });
}

// ── Backups ──────────────────────────────────────────────────────────────────

void App::refresh_backups() {
    if (backups_refreshing_) return;
    backups_refreshing_ = true;
    spawn_worker([this] {
        auto list = backups::list_backups(paths::appdata_db());
        post([this, list = std::move(list)]() mutable {
            backups_ = std::move(list);
            backups_refreshing_ = false;
        });
    });
}

void App::create_quick_backup() {
    if (busy()) return;
    busy_.store(true);
    log_group("Quick backup");

    spawn_worker([this] {
        std::vector<std::string> notes;
        bool any_ok = false;
        bool any_err = false;

        const std::wstring dbp = paths::appdata_db();
        if (dbp.empty()) {
            notes.push_back("Configs.db not found — database backup skipped.");
            any_err = true;
        } else {
            try {
                const std::wstring dst = db::backup(dbp);
                if (dst.empty()) {
                    notes.push_back("Configs.db backup failed.");
                    any_err = true;
                } else {
                    notes.push_back("Configs.db backed up: " + str::to_utf8(dst));
                    any_ok = true;
                }
            } catch (const std::exception& e) {
                notes.push_back(std::string("Configs.db backup failed: ") + e.what());
                any_err = true;
            }
        }

        const std::wstring smk = paths::smk_conf();
        if (!smk.empty()) {
            const std::wstring dst = smk + L".bak-" + str::timestamp_compact_w();
            if (str::copy_file(smk, dst)) {
                str::set_readonly(dst, false); // keep .bak easy to manage/delete
                notes.push_back("smk.conf backed up: " + str::to_utf8(dst));
                any_ok = true;
            } else {
                notes.push_back("smk.conf backup failed (file copy error).");
                any_err = true;
            }
        }

        post([this, notes, any_ok, any_err] {
            log_many(notes, any_err ? log::Level::Warning : log::Level::Success);
            refresh_backups();
            toast(any_ok ? "Backup created." : "Backup failed — see Logs",
                  any_ok ? (any_err ? log::Level::Warning : log::Level::Success)
                         : log::Level::Error);
            busy_.store(false);
        });
    });
}

void App::restore_backup(std::size_t index) {
    if (index >= backups_.size() || busy()) return;

    const auto item = backups_[index];
    char prompt[320];
    std::snprintf(prompt, sizeof(prompt),
                  tr("Restore %s?\n\nGameLoop will be closed first. A safety snapshot of "
                     "the current file is saved before restoring."),
                  str::to_utf8(item.filename).c_str());
    ask(prompt,
        [this, item](bool yes) {
            if (!yes) {
                log("Restore cancelled.", log::Level::Info);
                return;
            }
            busy_.store(true);
            log_group("Restore " + str::to_utf8(item.filename));

            spawn_worker([this, item] {
                if (!procs::running().empty()) {
                    procs::CloseOptions opts;
                    opts.force = true;
                    const auto res = procs::close_gameloop(opts);
                    if (!res.ok) {
                        post([this, notes = res.notes] {
                            log_many(notes, log::Level::Warning);
                            log("Restore aborted — GameLoop is still running.",
                                log::Level::Error);
                            toast("Restore aborted: GameLoop still running", log::Level::Error);
                            busy_.store(false);
                        });
                        return;
                    }
                }

                // Backup names are "<target>.bak-<stamp>": the original target
                // path is exact even when the live file is missing or custom.
                std::wstring target = item.kind == "smk" ? paths::smk_conf()
                                                        : paths::appdata_db();
                if (target.empty()) {
                    const auto bakpos = item.path.rfind(L".bak-");
                    if (bakpos != std::wstring::npos) target = item.path.substr(0, bakpos);
                }

                const auto fn = item.kind == "smk" ? &backups::restore_smk
                                                   : &backups::restore_db;
                try {
                    const auto res = fn(target, item.path);
                    bool ok = true;
                    for (const auto& line : res) {
                        if (line.find("restore failed") != std::string::npos) ok = false;
                    }
                    if (ok && drift_) drift_->set_baseline();

                    post([this, res, ok] {
                        for (const auto& l : res) {
                            const bool bad = l.find("restore failed") != std::string::npos;
                            log(l, bad ? log::Level::Error : log::Level::Success);
                        }
                        if (ok) {
                            drift_state_ = DriftState::Stable;
                            log("Restore verified. Relaunch GameLoop to load it.", log::Level::Success);
                            toast("Backup restored. Relaunch GameLoop.", log::Level::Success);
                        } else {
                            toast("Restore did not complete — see Logs", log::Level::Error);
                        }
                        refresh_backups();
                        refresh_dashboard();
                        busy_.store(false);
                    });
                } catch (const std::exception& e) {
                    const std::string what = e.what();
                    post([this, what] {
                        log("Restore failed: " + what, log::Level::Error);
                        toast("Restore failed", log::Level::Error);
                        busy_.store(false);
                    });
                }
            });
        });
}

// ── First-run restore point ──────────────────────────────────────────────────

std::wstring App::baseline_path() {
    const std::wstring dir = settings::config_dir();
    return dir.empty() ? std::wstring{} : str::path_join(dir, L"baseline.gltbak");
}

void App::ensure_first_run_baseline() {
    if (busy()) return;
    auto cfg = settings::get();
    const std::wstring bp = baseline_path();

    if (cfg.baseline_done) {
        // Refresh the displayed creation time from the bundle (read-only).
        if (!bp.empty() && str::file_exists(bp)) {
            baseline_ready_ = true;
            if (baseline_created_.empty()) {
                try {
                    if (auto b = bundle::read_bundle(bp)) baseline_created_ = b->created;
                } catch (...) {}
            }
        }
        return;
    }
    if (paths::appdata_db().empty()) return; // retry once GameLoop is found

    busy_.store(true);
    log_group("First-run restore point");
    spawn_worker([this] {
        std::vector<std::string> notes;
        bool ok = false;
        std::string created;
        try {
            // 1. Native quick backups (Configs.db + smk.conf) — these appear in
            //    the Backups page and work with its per-file Restore buttons.
            const std::wstring dbp = paths::appdata_db();
            if (!dbp.empty()) {
                const std::wstring dst = db::backup(dbp);
                if (!dst.empty()) {
                    notes.push_back("First-run Configs.db backup: " + str::to_utf8(dst));
                    ok = true;
                }
            }
            const std::wstring smk = paths::smk_conf();
            if (!smk.empty()) {
                const std::wstring dst = smk + L".bak-" + str::timestamp_compact_w();
                if (str::copy_file(smk, dst)) {
                    (void)str::set_readonly(dst, false); // keep the .bak manageable
                    notes.push_back("First-run smk.conf backup: " + str::to_utf8(dst));
                    ok = true;
                }
            }

            // 2. Full baseline bundle (DB rows + smk.conf + registry) — this is
            //    what "Restore original settings" applies in one step.
            const std::wstring bp = baseline_path();
            if (!bp.empty()) {
                auto b = bundle::capture_bundle("First-run baseline - original settings");
                created = b.created;
                if (bundle::write_bundle(bp, b)) {
                    notes.push_back("First-run baseline bundle: " + str::to_utf8(bp));
                    ok = true;
                }
            }
        } catch (const std::exception& e) {
            notes.push_back(std::string("First-run restore point error: ") + e.what());
        }

        post([this, notes, ok, created] {
            log_many(notes, ok ? log::Level::Success : log::Level::Warning);
            if (ok) {
                auto s = settings::get();
                s.baseline_done = true;
                if (settings::save(s)) {
                    baseline_ready_ = true;
                    baseline_created_ = created;
                    toast("Restore point saved - you can always go back.", log::Level::Success);
                } else {
                    log("Could not record baseline_done in settings.json", log::Level::Warning);
                }
            } else {
                log("First-run restore point could not be created - see Logs.",
                    log::Level::Warning);
            }
            refresh_backups();
            busy_.store(false);
        });
    });
}

void App::restore_baseline() {
    if (busy()) return;

    const std::wstring bp = baseline_path();
    if (bp.empty() || !str::file_exists(bp)) {
        log("Restore original settings: no baseline.gltbak found.", log::Level::Warning);
        toast("No first-run restore point found on this PC.", log::Level::Warning);
        return;
    }

    Prompt p;
    p.title = "Restore original settings?";
    p.body =
        "GameLoop will be closed first. Your settings go back to the snapshot "
        "saved when the tuner first opened on this PC.\n\n"
        "A safety copy of the current settings is made before anything is "
        "written. Relaunch GameLoop afterwards so it loads the restored settings.";
    p.restores = {
        "Keymap layout, smart rules and scene triggers (Configs.db)",
        "Keymap template file smk.conf (its read-only lock is cleared)",
        "VM CPU cores and RAM allocation (GameLoop registry)",
        "Render clarity, low-latency and frame-gen settings",
    };
    p.not_covered = {
        "Guest DNS in androws.conf is NOT restored - set it back on the Network page "
        "(its previous value was saved as androws.conf.bak-...)",
        "Files moved into ano_tmp quarantine are NOT moved back (GameLoop recreates that cache)",
        "Process priorities and the Windows DNS cache are temporary - nothing to undo",
        "GameLoop updates, in-game settings and game progress are never touched",
    };
    p.confirm_label = "Restore original settings";
    p.cancel_label = "Cancel";

    ask_detailed(std::move(p), [this, bp](bool yes) {
        if (!yes) {
            log("Restore original settings cancelled.", log::Level::Info);
            return;
        }
        busy_.store(true);
        log_group("Restore original settings");

        spawn_worker([this, bp] {
            try {
                if (!procs::running().empty()) {
                    procs::CloseOptions co;
                    co.force = true;
                    const auto res = procs::close_gameloop(co);
                    if (!res.ok) {
                        post([this, notes = res.notes] {
                            log_many(notes, log::Level::Warning);
                            log("Restore aborted: GameLoop is still running.", log::Level::Error);
                            toast("Restore aborted - close GameLoop first", log::Level::Error);
                            busy_.store(false);
                        });
                        return;
                    }
                }
                auto b = bundle::read_bundle(bp);
                if (!b) {
                    post([this] {
                        log("Restore failed: baseline.gltbak is missing or corrupt.",
                            log::Level::Error);
                        toast("Restore failed - baseline unreadable", log::Level::Error);
                        busy_.store(false);
                    });
                    return;
                }
                auto notes = bundle::apply_bundle(*b, bundle::ApplyOptions{true, true, true}, false);
                post([this, notes = std::move(notes)] {
                    log_many(notes, log::Level::Success);
                    {
                        std::scoped_lock op_lock(drift_op_mutex_);
                        if (drift_) drift_->set_baseline();
                    }
                    drift_state_ = DriftState::Stable;
                    clear_pending();
                    log("Original settings restored. Relaunch GameLoop.", log::Level::Success);
                    toast("Original settings restored - relaunch GameLoop.", log::Level::Success);
                    refresh_backups();
                    refresh_dashboard();
                    busy_.store(false);
                });
            } catch (const std::exception& e) {
                const std::string what = e.what();
                post([this, what] {
                    log("Restore failed: " + what, log::Level::Error);
                    toast("Restore failed - see Logs", log::Level::Error);
                    busy_.store(false);
                });
            }
        });
    });
}

// ── Backup Bundle (.gltbak) ──────────────────────────────────────────────────

void App::create_bundle(std::wstring save_path, std::string title) {
    if (busy()) return;
    busy_.store(true);
    log_group("Create Bundle");

    spawn_worker([this, save_path = std::move(save_path),
                  title = std::move(title)]() mutable {
        try {
            auto b = bundle::capture_bundle(title);
            if (!bundle::write_bundle(save_path, b)) {
                post([this] {
                    log("Bundle write failed.", log::Level::Error);
                    busy_.store(false);
                });
                return;
            }
            post([this, path = std::move(save_path)] {
                log("Bundle created: " + str::to_utf8(path), log::Level::Success);
                toast("Bundle saved.", log::Level::Success);
                busy_.store(false);
            });
        } catch (const std::exception& e) {
            post([this, what = std::string(e.what())] {
                log("Bundle creation failed: " + what, log::Level::Error);
                busy_.store(false);
            });
        }
    });
}

bool App::open_bundle(std::wstring path) {
    bundle_path_ = std::move(path);
    try {
        auto b = bundle::read_bundle(bundle_path_);
        if (!b) {
            log("Failed to read bundle (corrupt or tampered).", log::Level::Error);
            bundle_.reset();
            bundle_diffs_.clear();
            return false;
        }
        bundle_ = std::move(*b);
        bundle_diffs_ = bundle::diff_bundle(*bundle_);
        log("Bundle opened: " + bundle_->title, log::Level::Success);
        return true;
    } catch (const std::exception& e) {
        log("Failed to read bundle: " + std::string(e.what()), log::Level::Error);
        bundle_.reset();
        bundle_diffs_.clear();
        return false;
    }
}

void App::apply_bundle(bool dry_run) {
    if (!bundle_ || busy()) return;

    busy_.store(true);
    log_group(dry_run ? "Apply Bundle (preview)" : "Apply Bundle");
    const auto b_copy = *bundle_;             // value copy: no race with clear_bundle()
    const auto opts = bundle_options_;        // value copy of section toggles

    spawn_worker([this, b_copy, opts, dry_run] {
        try {
            if (!dry_run && (opts.configs_db || opts.smk_conf) && !procs::running().empty()) {
                procs::CloseOptions copts;
                copts.force = true;
                const auto cres = procs::close_gameloop(copts);
                if (!cres.ok) {
                    post([this] {
                        log("Bundle apply aborted: could not close GameLoop.",
                            log::Level::Error);
                        busy_.store(false);
                    });
                    return;
                }
            }
            auto notes = bundle::apply_bundle(b_copy, opts, dry_run);
            if (!dry_run && drift_) drift_->set_baseline();
            post([this, notes = std::move(notes), dry_run] {
                log_many(notes, log::Level::Success);
                if (!dry_run) {
                    drift_state_ = DriftState::Stable;
                    log("Bundle applied. Relaunch GameLoop.", log::Level::Success);
                    refresh_dashboard();
                    refresh_backups();
                }
                toast(dry_run ? "Bundle preview finished." : "Bundle applied.",
                      log::Level::Success);
                busy_.store(false);
            });
        } catch (const std::exception& e) {
            post([this, what = std::string(e.what())] {
                log("Bundle apply failed: " + what, log::Level::Error);
                toast("Bundle apply failed", log::Level::Error);
                busy_.store(false);
            });
        }
    });
}

void App::clear_bundle() {
    bundle_.reset();
    bundle_diffs_.clear();
    bundle_path_.clear();
}

// ── CLI (headless) support ───────────────────────────────────────────────────

std::string App::create_bundle_sync(std::wstring save_path, std::string title) {
    std::ostringstream out;
    try {
        auto b = bundle::capture_bundle(title);
        if (!bundle::write_bundle(save_path, b)) {
            out << "FAILED: could not write bundle to " << str::to_utf8(save_path);
            return out.str();
        }
        out << "OK: bundle created at " << str::to_utf8(save_path)
            << " | sections: configs_db=" << b.configs_db.size()
            << ", smk_conf=" << (b.smk_conf.empty() ? 0 : 1)
            << ", registry=" << b.registry.size()
            << ", source: " << b.source_system.hostname << "/" << b.source_system.gameloop_version;
        return out.str();
    } catch (const std::exception& e) {
        out << "FAILED: " << e.what();
        return out.str();
    }
}

std::string App::apply_bundle_sync(bool dry_run) {
    std::ostringstream out;
    if (!bundle_) {
        out << "FAILED: no bundle loaded";
        return out.str();
    }
    try {
        auto notes = bundle::apply_bundle(*bundle_, bundle_options_, dry_run);
        for (const auto& n : notes) out << n << "\n";
        out << (dry_run ? "DRYRUN complete" : "APPLY complete");
        return out.str();
    } catch (const std::exception& e) {
        out << "FAILED: " << e.what();
        return out.str();
    }
}

std::string App::list_backups_sync() {
    std::ostringstream out;
    auto dbp = paths::appdata_db();
    if (dbp.empty()) {
        out << "FAILED: Configs.db not found - GameLoop not installed?";
        return out.str();
    }
    auto list = backups::list_backups(dbp);
    if (list.empty()) {
        out << "No backups found.";
        return out.str();
    }
    for (const auto& e : list) {
        out << str::to_utf8(e.filename) << " | " << e.kind << " | " << e.bytes
            << " bytes | " << str::to_utf8(e.path) << "\n";
    }
    return out.str();
}

// ── Self-update ──────────────────────────────────────────────────────────────

void App::check_update(bool manual) {
    if (update_.busy) return;
    update_.busy = true;
    if (manual) update_.error.clear();

    spawn_worker([this, manual] {
        try {
            auto rel = update::fetch_latest();
            const bool avail = update::is_newer(rel.tag, report::kVersion);
            post([this, rel = std::move(rel), avail, manual] {
                update_.checked = true;
                update_.busy = false;
                update_.available = avail;
                update_.tag = rel.tag;
                update_.page_url = rel.page_url;
                update_.asset_url = rel.asset_url;
                update_.notes = rel.notes;
                update_.sha256 = rel.sha256;
                update_.size = rel.asset_size;
                update_.error.clear();
                update_.downloaded_ok = false;
                update_.setup_path.clear();
                update_.kind = rel.kind;
                if (avail) {
                    log("Update available: " + rel.tag + " (this build is v" +
                            report::kVersion + "). See Settings.",
                        log::Level::Info);
                } else if (manual) {
                    log("You are on the latest published release (v" +
                            std::string(report::kVersion) + ").", log::Level::Info);
                }
            });
        } catch (const std::exception& e) {
            const std::string msg = e.what();
            post([this, manual, msg] {
                update_.checked = true;
                update_.busy = false;
                update_.error = msg;
                log(manual ? "Update check failed: " + msg
                           : "Update check skipped: " + msg,
                    manual ? log::Level::Warning : log::Level::Info);
            });
        }
    });
}

void App::install_update(bool auto_mode) {
    if (update_.busy || !update_.available) return;
    update_.busy = true;
    update_.error.clear();

    // Snapshot fields needed by the worker on the UI thread.
    const auto kind = update_.kind;
    const auto tag = update_.tag;
    const auto asset_url = update_.asset_url;
    const auto sha256 = update_.sha256;
    const auto asset_size = update_.size;

    spawn_worker([this, kind, tag, asset_url, sha256, asset_size, auto_mode] {
        try {
            std::wstring target;
            {
                wchar_t temp_dir[MAX_PATH];
                const DWORD n = ::GetTempPathW(MAX_PATH, temp_dir);
                const std::wstring base =
                    kind == glt::update::Kind::Installer
                        ? (n > 0 && n < MAX_PATH ? std::wstring(temp_dir, n) : std::wstring())
                        : update::running_exe_dir();
                if (!base.empty()) {
                    target = str::path_join(base,
                                            str::to_wide("GameLoopTunerSetup-") +
                                                str::to_wide(tag) + L".exe");
                }
            }
            if (target.empty()) {
                throw update::Error("could not resolve a download path for the update");
            }

            update::Release rel;
            rel.tag = tag;
            rel.asset_url = asset_url;
            rel.sha256 = sha256;
            rel.asset_size = asset_size;
            rel.kind = kind;

            std::uint64_t last_posted = 0;
            const std::string hex = update::download_verified(
                rel, target, [this, &last_posted](std::uint64_t done, std::uint64_t total) {
                    if (done - last_posted < 262144 && (total == 0 || done < total)) return;
                    last_posted = done;
                    post([this, done, total] {
                        update_.downloaded = done;
                        if (total > 0) update_.size = total;
                    });
                });

            post([this, target, hex, auto_mode] {
                update_.downloaded = update_.size;
                update_.setup_path = target;
                update_.downloaded_ok = true;
                update_.busy = false;
                log("Downloaded and verified (sha256 " + hex.substr(0, 16) + "...).",
                    log::Level::Success);

                auto perform_install = [this] {
                    std::string err;
                    if (update_.kind == glt::update::Kind::Installer) {
                        if (update::launch_installer(update_.setup_path, err)) {
                            log("Installer launched; closing the tuner.", log::Level::Info);
                            request_exit();
                        } else {
                            log("Update not installed: " + err, log::Level::Warning);
                        }
                    } else {
                        if (update::self_replace(update_.setup_path, err)) {
                            log("Update installed; restarting the tuner.", log::Level::Info);
                            request_exit();
                        } else {
                            log("Update not installed: " + err, log::Level::Warning);
                        }
                    }
                };

                if (auto_mode) {
                    log("Automatic update ready (" + update_.tag + "); installing now.",
                        log::Level::Info);
                    perform_install();
                    return;
                }

                char prompt[256];
                std::snprintf(prompt, sizeof(prompt),
                              update_.kind == glt::update::Kind::Installer
                                  ? tr("Install %s now? The installer closes the tuner and "
                                       "replaces the current installation.")
                                  : tr("Install %s now? The tuner replaces itself with the "
                                       "verified update and restarts."),
                              update_.tag.c_str());
                ask(prompt, [this, perform_install](bool yes) {
                    if (!yes) {
                        log("Install postponed; the verified update stays downloaded.",
                            log::Level::Info);
                        return;
                    }
                    perform_install();
                });
            });
        } catch (const std::exception& e) {
            const std::string msg = e.what();
            post([this, msg] {
                update_.busy = false;
                update_.error = msg;
                log("Update download failed: " + msg, log::Level::Error);
            });
        }
    });
}

void App::maybe_auto_update() {
    if (busy() || update_.busy || exit_requested()) return;
    if (!settings::get().auto_update_check) return;
    if (!update_.checked) {
        check_update(false);
        return;
    }
    // Verified download already done: do not retry a failed install every frame.
    if (update_.available && !update_.downloaded_ok) {
        install_update(true);
    }
}

// ── Modal prompt queue ───────────────────────────────────────────────────────

void App::ask(std::string question, std::function<void(bool)> on_answer) {
    Prompt p;
    p.title = "Confirm Action";
    p.body = std::move(question);
    p.confirm_label = "Yes";
    p.cancel_label = "No";
    ask_detailed(std::move(p), std::move(on_answer));
}

void App::ask_detailed(Prompt details, std::function<void(bool)> on_answer) {
    Prompt p = std::move(details);
    if (p.title.empty()) p.title = "Confirm Action";
    if (p.confirm_label.empty()) p.confirm_label = "Yes";
    if (p.cancel_label.empty()) p.cancel_label = "No";
    {
        std::scoped_lock lock(prompt_mutex_);
        if (prompt_pending_.load()) {
            if (prompt_queue_.size() < 16) {
                prompt_queue_.emplace_back(std::move(p), std::move(on_answer));
            }
            return;
        }
        prompt_ = p.body;
        prompt_details_ = std::move(p);
        prompt_action_ = std::move(on_answer);
        prompt_pending_.store(true);
    }
}

void App::answer_prompt(bool yes) {
    if (!prompt_pending_.exchange(false)) return;

    std::function<void(bool)> action;
    {
        std::scoped_lock lock(prompt_mutex_);
        action = std::move(prompt_action_);
        prompt_action_ = nullptr;
        prompt_.clear();
        prompt_details_ = Prompt{};
        if (!prompt_queue_.empty()) {
            prompt_ = prompt_queue_.front().first.body;
            prompt_details_ = std::move(prompt_queue_.front().first);
            prompt_action_ = std::move(prompt_queue_.front().second);
            prompt_queue_.pop_front();
            prompt_pending_.store(true);
        }
    }
    if (action) action(yes);
}

// ── Apply ────────────────────────────────────────────────────────────────────

void App::apply_all() {
    start_apply_flow(pending_, true);
}

void App::apply_fixes(std::vector<fixes::Key> keys) {
    start_apply_flow(std::move(keys), false);
}

void App::start_apply_flow(std::vector<fixes::Key> keys, bool include_extras, bool force_auto) {
    if (busy()) return;

    const bool alloc = include_extras && alloc_pending_;
    const bool clarity = include_extras && clarity_pending_;
    const int cores = alloc_cores_;
    const int mem = alloc_mem_gb_;
    const int level = clarity_level_;
    const bool dry = settings::get().dry_run;

    // Smart skip: when protection is already fully active, do not ask the user
    // to close GameLoop or rewrite files again — unless this is a dry-run
    // preview or an explicit forced re-apply from Advanced options.
    if (!force_auto && !dry && dash_.keymap_protected) {
        const auto before = keys.size();
        keys.erase(std::remove(keys.begin(), keys.end(), fixes::Key::AutoSwitch), keys.end());
        if (keys.size() != before) {
            log("Auto-switch protection is already active — skipped (nothing to redo).",
                log::Level::Info);
            if (keys.empty() && !alloc && !clarity) {
                toast("Keymap is already fixed and locked — nothing to redo.",
                      log::Level::Success);
                return;
            }
        }
    }

    if (keys.empty() && !alloc && !clarity) {
        toast("Nothing queued. Tick options first, or use Fix Keymaps.", log::Level::Info);
        log("Nothing to apply. Tick fixes on the pages first.", log::Level::Info);
        return;
    }

    busy_.store(true); // lock out duplicate Apply clicks during preflight

    spawn_worker([this, keys = std::move(keys), alloc, cores, mem, clarity, level, dry]() mutable {
        const bool touches_db = std::any_of(keys.begin(), keys.end(),
                                            [](fixes::Key k) { return k != fixes::Key::Priority; }) ||
                                clarity;

        if (touches_db && !paths::appdata_db().empty()) {
            const auto pf = preflight::run();
            if (pf.overall == preflight::Status::Fail) {
                post([this, pf] {
                    log_group("Pre-flight check FAILED");
                    for (const auto& c : pf.checks) {
                        if (c.status == preflight::Status::Fail) {
                            log("  " + c.name + ": " + c.detail, log::Level::Error);
                        }
                    }
                    log("Apply aborted — install does not match the expected schema. "
                        "Check GameLoop location in Settings, or see Logs.",
                        log::Level::Error);
                    toast("GameLoop install/schema check failed — nothing written", log::Level::Error);
                    page_ = Page::Logs;
                    busy_.store(false);
                });
                return;
            }
            if (pf.overall == preflight::Status::Warn) {
                std::vector<std::string> warns;
                for (const auto& c : pf.checks) {
                    if (c.status == preflight::Status::Warn) {
                        warns.push_back("Pre-flight warning — " + c.name + ": " + c.detail);
                    }
                }
                post([this, warns] { log_many(warns, log::Level::Warning); });
            }
        }

        const auto live = procs::running();
        std::vector<fixes::Key> closable;
        for (fixes::Key k : keys) if (k != fixes::Key::Priority) closable.push_back(k);

        post([this, keys = std::move(keys), closable, live_n = static_cast<int>(live.size()),
              alloc, cores, mem, clarity, level, dry]() mutable {
            const auto cfg = settings::get();
            if (!dry && !closable.empty() && live_n > 0 && cfg.confirm_close) {
                char prompt[256];
                std::snprintf(prompt, sizeof(prompt),
                              tr("GameLoop is running (%d processes).\n\nDB and smk.conf "
                                 "writes need it closed.\n\nClose it now?"), live_n);
                ask(prompt,
                    [this, keys = std::move(keys), alloc, cores, mem, clarity, level, dry](bool yes) mutable {
                        if (!yes) {
                            log("Apply cancelled — close GameLoop first.", log::Level::Info);
                            toast("Apply cancelled", log::Level::Info);
                            busy_.store(false);
                            return;
                        }
                        run_apply(keys, alloc, cores, mem, clarity, level, dry);
                    });
            } else {
                run_apply(keys, alloc, cores, mem, clarity, level, dry);
            }
        });
    });
}

void App::run_apply(std::vector<fixes::Key> keys, bool alloc, int cores, int mem_gb,
                    bool clarity, int clarity_level, bool dry) {
    busy_.store(true);
    page_ = Page::Logs; // stream progress visibly without re-triggering dashboard gathers
    log_group(dry ? "Apply All (Dry-run preview — nothing written)" : "Apply All");

    spawn_worker(
        [this, keys = std::move(keys), alloc, cores, mem_gb, clarity, clarity_level, dry]() mutable {
            const std::wstring dbp = paths::appdata_db();
            const std::wstring jpath = journal::path_for(dbp);

            int total = static_cast<int>(keys.size()) + (alloc ? 1 : 0) + (clarity ? 1 : 0);
            int success = 0;
            std::vector<fixes::Key> succeeded_keys;

            // Dry-run NEVER closes processes or touches GameLoop.
            std::vector<fixes::Key> closable;
            for (fixes::Key k : keys) if (k != fixes::Key::Priority) closable.push_back(k);

            if (!dry && !closable.empty() && !procs::running().empty()) {
                post([this] { log("Closing GameLoop before applying fixes...", log::Level::Info); });
                procs::CloseOptions copts;
                copts.grace_wait_s = 5;
                copts.kill_wait_ms = 1500;
                copts.force = true;
                const auto cres = procs::close_gameloop(copts);
                post([this, notes = cres.notes] { log_many(notes, log::Level::Info); });
                if (!cres.ok) {
                    post([this] {
                        log("Apply aborted: GameLoop could not be closed. Close it manually "
                            "before applying fixes.", log::Level::Error);
                        toast("Apply aborted: GameLoop still running", log::Level::Error);
                        busy_.store(false);
                    });
                    return;
                }
                post([this] { log("GameLoop closed cleanly.", log::Level::Success); });
            }

            for (fixes::Key k : keys) {
                const std::string name(fixes::key_name(k));
                try {
                    std::vector<std::string> notes;
                    switch (k) {
                        case fixes::Key::AutoSwitch: notes = fixes::disable_auto_switch(dry); break;
                        case fixes::Key::Latency:    notes = fixes::set_latency(dry); break;
                        case fixes::Key::NoFrameGen: notes = fixes::set_no_frame_gen(dry); break;
                        case fixes::Key::Priority:   notes = fixes::set_priorities(dry); break;
                    }

                    post([this, name, notes, dry] {
                        log("[" + name + "] " + (dry ? "preview ready" : "applied"),
                            log::Level::Success);
                        for (const auto& n : notes) log("  " + n, log::Level::Info);
                    });

                    if (!dry && !jpath.empty()) {
                        (void)journal::record(jpath, name,
                                              "{\"backup\": \"see Configs.db.bak-* in the db dir\"}");
                    }
                    ++success;
                    succeeded_keys.push_back(k);
                } catch (const std::exception& e) {
                    post([this, name, msg = std::string(e.what())] {
                        log("[" + name + "] FAILED: " + msg, log::Level::Error);
                    });
                }
            }

            if (alloc) {
                // Capture previous allocation BEFORE writing it (journal undo).
                const auto before = reg::perf_allocation();
                try {
                    auto notes = fixes::apply_alloc(cores, mem_gb, dry);
                    post([this, notes, dry] {
                        log(dry ? "[alloc] preview ready" : "[alloc] applied", log::Level::Success);
                        for (const auto& n : notes) log("  " + n, log::Level::Info);
                    });
                    if (!dry && !jpath.empty()) {
                        (void)journal::record(
                            jpath, "alloc",
                            "{\"cores\": " +
                                std::string(before.cpu_cores ? std::to_string(*before.cpu_cores) : "null") +
                                ", \"mem_gb\": " +
                                std::string(before.memory_gb ? std::to_string(*before.memory_gb) : "null") +
                                "}");
                    }
                    ++success;
                } catch (const std::exception& e) {
                    post([this, msg = std::string(e.what())] {
                        log("[alloc] FAILED: " + msg, log::Level::Error);
                    });
                }
            }

            if (clarity) {
                try {
                    auto notes = fixes::set_clarity(clarity_level, dry);
                    post([this, notes, dry] {
                        log(dry ? "[clarity] preview ready" : "[clarity] applied", log::Level::Success);
                        for (const auto& n : notes) log("  " + n, log::Level::Info);
                    });
                    ++success;
                } catch (const std::exception& e) {
                    post([this, msg = std::string(e.what())] {
                        log("[clarity] FAILED: " + msg, log::Level::Error);
                    });
                }
            }

            if (!dry && drift_) {
                std::scoped_lock op_lock(drift_op_mutex_);
                if (!shutting_down_.load()) drift_->set_baseline();
            }

            post([this, success, total, dry, alloc, clarity, keys, succeeded_keys]() mutable {
                for (fixes::Key k : succeeded_keys) {
                    if (std::find(applied_.begin(), applied_.end(), k) == applied_.end()) {
                        applied_.push_back(k);
                    }
                }
                // Remove only succeeded fixes from pending_ (untouched toggles stay queued).
                pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                              [&](fixes::Key k) {
                                                  return std::find(succeeded_keys.begin(),
                                                                   succeeded_keys.end(), k) != succeeded_keys.end();
                                              }), pending_.end());
                if (!dry) {
                    if (alloc) alloc_pending_ = false;
                    if (clarity) clarity_pending_ = false;
                    drift_state_ = DriftState::Stable;
                    log("Finished: " + std::to_string(success) + " of " + std::to_string(total) +
                            " applied successfully. Relaunch GameLoop to load changes.",
                        log::Level::Progress);
                    toast("Done! Relaunch GameLoop to use your changes.",
                          success == total ? log::Level::Success : log::Level::Warning);
                } else {
                    log("Dry-run preview complete (" + std::to_string(success) + " of " +
                            std::to_string(total) + " simulated). Nothing was changed.",
                        log::Level::Success);
                    toast("Preview complete — nothing was changed.", log::Level::Info);
                }
                refresh_dashboard();
                busy_.store(false);
            });
        });
}

// ── Close / Launch GameLoop ──────────────────────────────────────────────────

void App::close_gameloop() {
    if (busy()) return;
    busy_.store(true);
    log_group("Close GameLoop");

    spawn_worker([this] {
        if (procs::running().empty()) {
            post([this] {
                log("GameLoop is not running.", log::Level::Info);
                toast("GameLoop is not running.", log::Level::Info);
                busy_.store(false);
                refresh_dashboard();
            });
            return;
        }

        procs::CloseOptions opts;
        opts.grace_wait_s = 6;
        opts.kill_wait_ms = 2000;
        opts.force = true;
        opts.stop_service_now = false;

        const auto res = procs::close_gameloop(opts);
        post([this, res] {
            log_many(res.notes, log::Level::Info);
            if (res.ok) {
                log("GameLoop closed cleanly.", log::Level::Success);
                toast("GameLoop closed cleanly.", log::Level::Success);
            } else {
                std::string names;
                for (const auto& p : res.left) {
                    if (!names.empty()) names += ", ";
                    names += str::to_utf8(p.name) + "(" + std::to_string(p.pid) + ")";
                }
                log("Still running: " + names + ". Try tray icon -> Quit.", log::Level::Error);
                toast("Could not close all GameLoop processes", log::Level::Error);
            }
            busy_.store(false);
            refresh_dashboard();
        });
    });
}

void App::launch_gameloop() {
    const std::wstring exe = paths::launcher_exe();
    if (exe.empty()) {
        log("GameLoop launcher not found. Check Settings -> GameLoop Locations.",
            log::Level::Error);
        toast("GameLoop executable not found — check Settings", log::Level::Error);
        return;
    }

    const std::wstring args = paths::launcher_args();
    // Set working directory to the executable's own folder so custom install
    // locations resolve relative DLLs, config and Image paths properly.
    const std::wstring workdir = str::path_parent(exe);
    HINSTANCE res = ::ShellExecuteW(nullptr, L"open", exe.c_str(),
                                    args.empty() ? nullptr : args.c_str(),
                                    workdir.c_str(), SW_SHOW);
    if (reinterpret_cast<INT_PTR>(res) > 32) {
        log("Launched GameLoop: " + str::to_utf8(exe), log::Level::Success);
        toast("GameLoop launched.", log::Level::Success);
        refresh_dashboard();
    } else {
        log("Failed to launch GameLoop (error code " +
                std::to_string(reinterpret_cast<INT_PTR>(res)) + ")", log::Level::Error);
        toast("Failed to launch GameLoop", log::Level::Error);
    }
}

void App::toast(std::string msg, log::Level level) {
    post([this, m = std::move(msg), level]() mutable {
        toast_.message = std::move(m);
        toast_.level = level;
        toast_.expires_at = std::chrono::steady_clock::now() + std::chrono::milliseconds(3800);
        toast_.active = true;
    });
}

void App::revert_all() {
    show_page(Page::Backups);
    log("To revert changes, restore a backup from the list.", log::Level::Info);
}

void App::export_report() {
    if (busy()) return;
    busy_.store(true);
    log_group("Diagnostic report");
    spawn_worker([this] {
        const std::string path = report::export_to_desktop();
        post([this, path] {
            if (path.empty()) {
                log("Report export failed.", log::Level::Error);
                toast("Report export failed", log::Level::Error);
            } else {
                log("Report written: " + path, log::Level::Success);
                toast("Diagnostic report saved to Desktop.", log::Level::Success);
            }
            busy_.store(false);
        });
    });
}

// ── Drift ────────────────────────────────────────────────────────────────────

void App::pump_drift() {
    if (!drift_ || shutdown_done_) return;

    auto reports = drift_->drain_pending();
    for (auto& drifts : reports) {
        drift_reports_.push_back(std::move(drifts));
    }
    if (drift_reports_.size() > 16) {
        drift_reports_.erase(drift_reports_.begin(), drift_reports_.end() - 16);
    }

    if (reports.empty()) return;

    drift_state_ = DriftState::Drifted;
    log_group("Drift Detected");

    bool tex_drift = false;
    for (const auto& report : reports) {
        for (const auto& item : report) {
            log(drift::format(item), log::Level::Drift);
            if (item.key == "file_tex_clean" || item.key == "smk_readonly") tex_drift = true;
        }
    }

    if (tex_drift) {
        log("The engine restored a jump-trigger template or unlocked smk.conf. "
            "Re-run the recommended fix to re-blind and re-lock.",
            log::Level::Warning);
    } else {
        log("A tracked setting reverted. Re-apply from the Keymaps / Performance page.",
            log::Level::Warning);
    }

    ask("GameLoop reverted a setting (drift detected).\n\nRe-apply the recommended "
        "keymap fix now? GameLoop will be closed if needed.",
        [this](bool yes) {
            if (!yes) {
                log("Drift re-apply declined.", log::Level::Info);
                return;
            }
            apply_fixes({fixes::Key::AutoSwitch});
        });
}

} // namespace glt::ui
