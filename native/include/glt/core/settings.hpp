// ─────────────────────────────────────────────────────────────────────────────
// glt/core/settings.hpp — persistent, user-facing tuner preferences.
//
// Stored in %APPDATA%\GameLoopTuner\settings.json (never inside GameLoop's own
// folders). Every field maps to a real behaviour in the app:
//
//   install_root / configs_db / smk_conf  manual path overrides ("" = auto)
//   accent                                theme accent preset name
//   show_intro                            play startup intro animation
//   dry_run                               simulate Apply All without writing
//   confirm_close                         ask before closing GameLoop on Apply
//   drift_watch                           background revert monitoring
//   drift_interval_s                      drift poll interval (seconds)
//   auto_update_check                     check GitHub releases on launch
//   baseline_done                         first-run restore point was saved
//   guide_done                            spotlight onboarding was seen/skipped
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <string>
#include <string_view>

namespace glt::settings {

struct UserSettings {
    std::wstring install_root;
    std::wstring configs_db;
    std::wstring smk_conf;

    std::string accent = "ember";
    bool show_intro = true;
    bool dry_run = false;
    bool confirm_close = true;
    bool drift_watch = true;
    int drift_interval_s = 30;
    bool auto_update_check = true;
    bool baseline_done = false;
    bool guide_done = false;
};

// Directory %APPDATA%\GameLoopTuner ("" if shell known-folder lookup fails).
[[nodiscard]] std::wstring config_dir();

// Full path to settings.json.
[[nodiscard]] std::wstring file_path();

// Current in-memory snapshot (thread-safe by value copy).
[[nodiscard]] UserSettings get();

// Loads settings.json from disk into the in-memory snapshot. Missing or
// malformed files fall back to defaults without throwing. Called once early.
void load();

// Validates/clamps ranges, persists atomically, and updates the in-memory
// snapshot. Returns true when the file was written.
bool save(const UserSettings& s);

// Restores factory defaults (also persisted).
[[nodiscard]] UserSettings reset_defaults();

// Pure validation helper exposed for tests.
[[nodiscard]] bool is_valid_accent(std::string_view accent);

} // namespace glt::settings
