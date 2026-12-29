// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/app.hpp — application state, the pending queue and Apply All.
//
// Ported from legacy-python/src/main.py, minus the Tkinter.
//
// THREADING CONTRACT
// ------------------
// ImGui is not thread-safe. Every worker (Apply All, the close ladder, the
// dashboard gather, the drift monitor) runs on its own thread and may only
// touch App through post(). That queue is drained once per frame on the render
// thread, which is the native equivalent of Tkinter's `self.after(0, ...)`.
//
// Nothing else in this class is allowed to be called from a worker thread.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "glt/core/backups.hpp"
#include "glt/core/bundle.hpp"
#include "glt/core/netinfo.hpp"
#include "glt/core/disk.hpp"
#include "glt/core/drift.hpp"
#include "glt/core/fixes.hpp"
#include "glt/core/i18n.hpp"
#include "glt/core/keymaps.hpp"
#include "glt/core/log.hpp"
#include "glt/core/preflight.hpp"
#include "glt/core/procs.hpp"
#include "glt/core/registry.hpp"
#include "glt/core/settings.hpp"
#include "glt/core/update.hpp"

namespace glt::ui {

// ── Navigation ───────────────────────────────────────────────────────────────

enum class Page {
    Dashboard,
    Keymaps,
    Performance,
    VmPriority, // folded into Performance's tabs; kept for compatibility
    Network,
    Backups,
    Settings,
    Logs,
};

[[nodiscard]] const char* page_title(Page p);

// ── Drift badge ──────────────────────────────────────────────────────────────

enum class DriftState {
    NoBaseline, // no Configs.db, or the user has not applied anything yet
    Stable,     // green — everything matches the baseline
    Drifted,    // amber — GameLoop reverted something
};

[[nodiscard]] std::string drift_text(DriftState s);
[[nodiscard]] bool drift_is_warn(DriftState s);

// ── Log console model ────────────────────────────────────────────────────────

struct LogEntry {
    std::string timestamp; // HH:MM:SS
    std::string text;
    log::Level level = log::Level::Info;
    bool is_group_header = false;
};

// ── App ──────────────────────────────────────────────────────────────────────

class App {
public:
    App();
    ~App();

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // ── Lifecycle ──────────────────────────────────────────────────────────
    void startup();           // lightweight headless init for CLI commands
    void startup_gui_async(); // non-blocking init with progress for the intro
    void shutdown();          // stop threads, join workers, flush the queue

    // Startup progress (0..4 steps; intro polls these without blocking).
    [[nodiscard]] int startup_steps_done() const { return startup_steps_done_.load(); }
    [[nodiscard]] bool startup_finished() const { return startup_finished_.load(); }

    // Intro replay trigger (Settings -> "Play Intro").
    void request_intro_replay() { intro_replay_.store(true); }
    bool consume_intro_replay() { return intro_replay_.exchange(false); }

    // ── Language (i18n) ──────────────────────────────────────────────────
    [[nodiscard]] std::string_view language() const { return language_; }
    [[nodiscard]] bool language_is_automatic() const { return language_auto_; }
    // "" or "auto" switches back to follow the Windows UI language; a concrete
    // code pins that language. Unknown codes are logged and ignored.
    void choose_language(std::string_view code);

    // ── Thread-safe UI queue ───────────────────────────────────────────────
    // Callable from any thread. Runs on the render thread during drain().
    void post(std::function<void()> fn);
    void drain();     // called once per frame, render thread only

    // ── Logging ────────────────────────────────────────────────────────────
    void log(std::string msg, log::Level level = log::Level::Info);
    void log_many(const std::vector<std::string>& msgs, log::Level level = log::Level::Info);
    void log_group(const std::string& title);
    void clear_log();

    [[nodiscard]] const std::vector<LogEntry>& log_entries() const { return log_entries_; }
    [[nodiscard]] std::vector<LogEntry> log_snapshot() const;
    [[nodiscard]] std::size_t log_count() const;
    [[nodiscard]] bool log_auto_scroll() const { return log_auto_scroll_; }
    void set_log_auto_scroll(bool v) { log_auto_scroll_ = v; }

    // ── Navigation ─────────────────────────────────────────────────────────
    void show_page(Page p);
    [[nodiscard]] Page page() const { return page_; }

    // ── Pending queue ──────────────────────────────────────────────────────
    void toggle_pending(fixes::Key k, bool on);
    void set_alloc_pending(int cores, int mem_gb, bool on);
    void set_clarity_pending(int level, bool on);
    void clear_pending();

    [[nodiscard]] bool is_pending(fixes::Key k) const; // queued for Apply
    [[nodiscard]] bool is_queued(fixes::Key k) const;
    [[nodiscard]] bool is_applied(fixes::Key k) const; // currently applied on system
    [[nodiscard]] bool alloc_pending() const { return alloc_pending_; }
    [[nodiscard]] int alloc_cores() const { return alloc_cores_; }
    [[nodiscard]] int alloc_mem_gb() const { return alloc_mem_gb_; }
    [[nodiscard]] bool clarity_pending() const { return clarity_pending_; }
    [[nodiscard]] int clarity_level() const { return clarity_level_; }

    // Count shown on the Apply All button. Fixes plus at most two extras
    // (allocation, clarity), matching the Python button.
    [[nodiscard]] int pending_count() const;

    // ── Settings & dry-run ─────────────────────────────────────────────────
    [[nodiscard]] settings::UserSettings app_settings() const { return settings::get(); }
    void save_app_settings(const settings::UserSettings& s, bool rescan_paths = false);
    void reset_app_settings();
    void reload_locations(); // invalidate cache + re-scan paths + re-baseline
    void refresh_discovered_installs();
    [[nodiscard]] const std::vector<std::wstring>& discovered_installs() const {
        return discovered_installs_;
    }

    [[nodiscard]] bool dry_run() const { return settings::get().dry_run; }
    void set_dry_run(bool v);

    // ── Actions (all return immediately; progress streams to the log) ───────
    void apply_all();
    void apply_fixes(std::vector<fixes::Key> keys); // apply an explicit set immediately
    void quick_apply_fix(fixes::Key k) { apply_fixes({k}); }
    // True when auto-switch protection is already fully in place.
    [[nodiscard]] bool keymap_protected() const { return dash_.keymap_protected; }
    // Power-user escape hatch (Advanced): re-run the chain even when it looks
    // protected (e.g. after a GameLoop update or a manual file edit).
    void reapply_protection() { start_apply_flow({fixes::Key::AutoSwitch}, false, true); }
    void close_gameloop();
    void launch_gameloop();
    void revert_all();
    void export_report();

    // ── Self-update (GitHub Releases) ────────────────────────────────────
    // check_update runs on a worker; results arrive through post(). A manual
    // check reports failures loudly, the automatic startup check logs them at
    // Info because offline is a normal state.
    struct UpdateState {
        bool checked = false;        // a completed check exists
        bool available = false;      // a newer release is published
        bool busy = false;           // check or download running
        bool downloaded_ok = false;  // asset on disk, digest verified
        glt::update::Kind kind = glt::update::Kind::None;
        std::string error;           // last failure, shown on the About card
        std::string tag;             // "v2.1.0"
        std::string page_url;        // release page
        std::string asset_url;
        std::string notes;
        std::string sha256;
        std::uint64_t size = 0;
        std::uint64_t downloaded = 0;
        std::wstring setup_path;
    };
    void check_update(bool manual);
    // Downloads (if needed) and installs a verified release. With auto_mode,
    // skips the confirmation prompt (used by the startup auto-updater); the
    // SHA-256 digest is still mandatory before anything is launched.
    void install_update(bool auto_mode = false);
    // Called from the frame loop after startup/intro/guide: checks on launch
    // and installs automatically when enabled in settings.
    void maybe_auto_update();
    [[nodiscard]] const UpdateState& update() const { return update_; }

    // Set by install_update after the installer is launched; the frame loop
    // checks it so teardown runs through the normal shutdown path.
    void request_exit() { exit_requested_.store(true); }
    [[nodiscard]] bool exit_requested() const { return exit_requested_.load(); }

    // ── Toast notifications ────────────────────────────────────────────────
    struct Toast {
        std::string message;
        log::Level level = log::Level::Success;
        std::chrono::steady_clock::time_point expires_at{};
        bool active = false;
    };

    void toast(std::string msg, log::Level level = log::Level::Success);
    [[nodiscard]] const Toast& current_toast() const { return toast_; }
    void dismiss_toast() { toast_.active = false; }

    // ── Busy state ─────────────────────────────────────────────────────────
    // Disables Apply All / Close GameLoop while a worker is running, so the
    // user cannot queue a second apply on top of the first.
    [[nodiscard]] bool busy() const { return busy_.load(); }

    // ── Drift ──────────────────────────────────────────────────────────────
    [[nodiscard]] DriftState drift_state() const { return drift_state_; }
    void set_drift_state(DriftState s) { drift_state_ = s; }
    [[nodiscard]] const std::vector<std::vector<drift::DriftItem>>& drift_reports() const {
        return drift_reports_;
    }

    // ── Network / servers (captured from the guest via ADB) ───────────────
    using NetConn = glt::core::netinfo::Connection;
    struct NetworkInfo {
        std::vector<NetConn> conns;
        std::string error;   // non-empty on failure
        bool busy = false;
        std::chrono::steady_clock::time_point last_refresh{};
    };
    void refresh_network();
    [[nodiscard]] const NetworkInfo& network() const { return network_; }
    [[nodiscard]] NetworkInfo& network_mut() { return network_; }
    void flush_dns_async();
    void apply_guest_dns(std::string dns1, std::string dns2);
    void refresh_guest_dns();
    [[nodiscard]] const std::pair<std::string, std::string>& guest_dns() const {
        return guest_dns_;
    }

    // ── Host resources (cached; the sliders need them every frame) ─────────
    [[nodiscard]] const procs::HostResources& host() const { return host_; }
    [[nodiscard]] int max_cores() const;
    [[nodiscard]] int max_mem_gb() const;
    // Evidence-backed VM allocation for this host (4 cores / 6 GB on a
    // 4C/8T 15.7 GB machine). See perf::recommend_vm.
    [[nodiscard]] int recommended_cores() const;
    [[nodiscard]] int recommended_mem_gb() const;

    // Refreshes host_ off the render thread. Cheap, but not free.
    void refresh_host();

    // ── Dashboard data ─────────────────────────────────────────────────────
    struct Dashboard {
        std::vector<procs::ProcInfo> procs;
        procs::ServiceStatus service;
        reg::PerfAllocation alloc;
        std::wstring install_root;
        std::wstring db_path;
        std::wstring build_dir;
        std::string db_error;
        // Install-shape verdict from glt/core/preflight (nullopt when the DB is
        // missing entirely — the Dashboard already says why).
        std::optional<preflight::Report> preflight;
        // keymap
        std::optional<std::string> lastmodeid;
        std::optional<std::string> active_solution;
        std::optional<std::string> mode145_solution;
        std::optional<std::string> recentlyused;
        std::vector<keymaps::Solution> solutions;
        std::vector<std::string> jump_tags;
        std::vector<int> jump_tex_ids;
        std::vector<std::string> triggers;
        bool smk_readonly = false;
        // Smart protection verdict: active layout flat (0 rules) + smk.conf
        // read-only + no jump-trigger templates left + local template pack
        // quarantined. Drives the "already fixed, no action needed" UI and
        // prevents redundant re-application.
        bool keymap_protected = false;
        bool smk_triggers_clean = false;
        bool ano_tmp_clean = true;
        // codm
        std::string local_user_config; // raw JSON
        std::string host_config;      // raw JSON
        disk::DriveStatus drive;
    };
    void refresh_dashboard();
    [[nodiscard]] const Dashboard& dashboard() const { return dash_; }

    // ── Backups page ───────────────────────────────────────────────────────
    void refresh_backups();
    [[nodiscard]] const std::vector<backups::BackupEntry>& backups() const { return backups_; }
    void restore_backup(std::size_t index);
    void create_quick_backup(); // backs up Configs.db AND smk.conf on a worker

    // ── First-run restore point ────────────────────────────────────────────
    // On the first launch with GameLoop found, saves a full baseline
    // (Configs.db + smk.conf quick backups plus a .gltbak bundle in
    // %APPDATA%\GameLoopTuner). Safe to call repeatedly: it is a no-op once
    // the baseline exists.
    void ensure_first_run_baseline();
    // Prompts with a clear list of what is and is not restored, then applies
    // the baseline bundle on a worker.
    void restore_baseline();
    [[nodiscard]] static std::wstring baseline_path();
    [[nodiscard]] bool baseline_ready() const { return baseline_ready_; }
    [[nodiscard]] const std::string& baseline_created() const { return baseline_created_; }

    // ── Backup Bundle (.gltbak) ────────────────────────────────────────────
    // Captures the whole GameLoop/CODM install and writes a .gltbak file to
    // `save_path` (user-chosen via file picker). Runs off the render thread.
    void create_bundle(std::wstring save_path, std::string title);

    // Reads a .gltbak file into memory for preview. Returns true on success.
    bool open_bundle(std::wstring path);

    // Applies the currently opened bundle to the live system (or dry-run).
    void apply_bundle(bool dry_run = false);

    // Clears the in-memory bundle and its diffs.
    void clear_bundle();

    // ── CLI (headless) support ─────────────────────────────────────────────
    // Synchronous bundle operations for agent/script use. Each returns a
    // human-readable result string suitable for stdout or JSON logging.
    //
    // create_bundle_sync() captures all settings and writes a .gltbak file.
    [[nodiscard]] std::string create_bundle_sync(std::wstring save_path,
                                                  std::string title);

    // apply_bundle_sync() applies the currently loaded bundle (or dry-run).
    // Returns per-section notes including version mismatches and auto-backup path.
    [[nodiscard]] std::string apply_bundle_sync(bool dry_run = false);

    // list_backups_sync() returns a newline-separated list of existing backups.
    [[nodiscard]] std::string list_backups_sync();

    // Per-section apply toggles (mirrors the UI checkboxes).
    [[nodiscard]] const bundle::ApplyOptions& bundle_options() const { return bundle_options_; }
    void set_apply_configs_db(bool v) { bundle_options_.configs_db = v; }
    void set_apply_smk_conf(bool v) { bundle_options_.smk_conf = v; }
    void set_apply_registry(bool v) { bundle_options_.registry = v; }

    [[nodiscard]] const std::optional<bundle::Bundle>& current_bundle() const { return bundle_; }
    [[nodiscard]] const std::vector<bundle::FieldDiff>& bundle_diffs() const { return bundle_diffs_; }
    [[nodiscard]] bool bundle_loaded() const { return bundle_.has_value(); }

    // ── Modal ──────────────────────────────────────────────────────────────
    // A confirmation a worker needs an answer to before it can continue.
    // The question and its callback are set from a worker and consumed by the
    // render thread, which is the only place ImGui may be touched.
    //
    // ask() is safe from any thread. The callback ALWAYS runs on the render
    // thread during drain(), so it is the correct place to touch App state.
    void ask(std::string question, std::function<void(bool)> on_answer);

    // Richer confirmation: title, body, and explicit lists of what will and
    // will NOT be changed. Used by "Restore original settings".
    struct Prompt {
        std::string title;
        std::string body;
        std::vector<std::string> restores;
        std::vector<std::string> not_covered;
        std::string confirm_label = "Yes";
        std::string cancel_label = "No";
    };
    void ask_detailed(Prompt details, std::function<void(bool)> on_answer);

    [[nodiscard]] bool has_pending_prompt() const { return prompt_pending_.load(); }
    [[nodiscard]] const std::string& pending_prompt() const { return prompt_; }
    [[nodiscard]] const Prompt& pending_prompt_details() const { return prompt_details_; }

    // Invokes the stored callback with the user's answer. Render thread only.
    void answer_prompt(bool yes);

private:
    struct WorkerSlot {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    // UI-thread-only worker pool tracking. spawn_worker wraps fn in a catch-all
    // guard so no uncaught worker exception can call std::terminate. Finished
    // threads are reaped on the render thread and all remaining joined on exit.
    void spawn_worker(std::function<void()> fn);
    void reap_workers();
    bool on_ui_thread() const { return std::this_thread::get_id() == ui_thread_id_; }

    void start_apply_flow(std::vector<fixes::Key> keys, bool include_extras, bool force_auto = false);
    void run_apply(std::vector<fixes::Key> keys, bool alloc, int cores, int mem_gb, bool clarity,
                   int clarity_level, bool dry);
    void apply_drift_settings();

    // ── UI-thread state ────────────────────────────────────────────────────
    std::mutex queue_mutex_;
    std::deque<std::function<void()>> queue_;

    mutable std::mutex log_mutex_;
    std::vector<LogEntry> log_entries_;
    bool log_auto_scroll_ = true;
    static constexpr std::size_t kMaxLogEntries = 2000;

    Page page_ = Page::Dashboard;

    std::vector<fixes::Key> pending_;   // queued for next Apply All
    std::vector<fixes::Key> applied_;   // detected as already applied (display only)
    bool alloc_pending_ = false;
    int alloc_cores_ = 4;
    int alloc_mem_gb_ = 8;
    bool clarity_pending_ = false;
    int clarity_level_ = 2;

    bool dry_run_ = false;
    std::atomic<bool> busy_{false};

    DriftState drift_state_ = DriftState::NoBaseline;
    std::vector<std::vector<drift::DriftItem>> drift_reports_;

    // Active UI language (glt/core/i18n.hpp). language_auto_ distinguishes "the
    // user pinned this language" from "it follows Windows" — the About card
    // needs exactly that to highlight the right chip.
    std::string language_ = "en";
    bool language_auto_ = true;

    UpdateState update_;
    std::atomic<bool> exit_requested_{false};

    procs::HostResources host_;
    Dashboard dash_;
    NetworkInfo network_;
    std::vector<backups::BackupEntry> backups_;
    std::vector<std::wstring> discovered_installs_;
    std::pair<std::string, std::string> guest_dns_;

    bool dash_refreshing_ = false;       // UI thread only
    bool dash_refresh_again_ = false;    // UI thread only
    bool backups_refreshing_ = false;    // UI thread only
    bool shutdown_done_ = false;         // UI thread only
    std::atomic<bool> shutting_down_{false};
    std::atomic<bool> intro_replay_{false};
    std::atomic<int> startup_steps_done_{0};
    std::atomic<bool> startup_finished_{false};
    std::thread::id ui_thread_id_;

    // Backup Bundle state (in-memory .gltbak being previewed).
    std::optional<bundle::Bundle> bundle_;
    std::vector<bundle::FieldDiff> bundle_diffs_;
    std::wstring bundle_path_;
    bundle::ApplyOptions bundle_options_;

    // Prompt plumbing. prompt_ and prompt_action_ are written under
    // prompt_mutex_ and read on the render thread.
    mutable std::mutex prompt_mutex_;
    std::string prompt_;
    Prompt prompt_details_;
    std::function<void(bool)> prompt_action_;
    std::deque<std::pair<Prompt, std::function<void(bool)>>> prompt_queue_;
    std::atomic<bool> prompt_pending_{false};

    bool baseline_ready_ = false;       // UI thread only
    std::string baseline_created_;      // ISO timestamp from the baseline bundle

    std::unique_ptr<drift::DriftMonitor> drift_;
    std::mutex drift_op_mutex_; // serialises monitor start/stop across workers

    std::vector<WorkerSlot> workers_;
    Toast toast_;

public:
    // Drains drift reports the monitor thread queued. Called from draw().
    void pump_drift();
};

} // namespace glt::ui