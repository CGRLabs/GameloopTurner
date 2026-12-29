// ─────────────────────────────────────────────────────────────────────────────
// glt/core/paths.hpp — portable path discovery.
//
// Ported from legacy-python/src/core/paths.py. The contract is unchanged and
// load-bearing: NO hardcoded usernames, drive letters or GameLoop versions. The
// Python build enumerated GetLogicalDrives() and looked for
//   <drive>\Program Files\Tencent\GameLoop
//   <drive>\Tencent\GameLoop
// across every fixed volume, plus the three ProgramFiles environment
// variables. That exact candidate list and that exact preference order are
// reproduced here, because changing it changes which install gets modified on
// a machine that has both a C: and a D: GameLoop.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace glt::paths {

inline constexpr std::string_view kApp = "GameLoop";

// The CODM Mobile package whose keymaps we tune.
//
// This is UTF-8 (a std::string_view), not a wstring_view, because every
// consumer of it builds a Configs.db KEY — and the whole key/value layer works
// in UTF-8. smk_conf() converts it once where it needs a wide path.
inline constexpr std::string_view kPkg = "com.activision.callofduty.shooter";

// %APPDATA%\Tencent\GameLoop\db\Configs.db, or "" when absent.
// NOTE: the Python build returned '' rather than throwing when the file was
// missing, and every caller branches on that to show "is GameLoop installed?".
[[nodiscard]] std::wstring appdata_db();

// %APPDATA%\Tencent\GameLoop\config\<pkg>\smk.conf, or "" when absent.
[[nodiscard]] std::wstring smk_conf();

// Directory holding Configs.db (used for backups + the journal file).
[[nodiscard]] std::wstring db_dir();

// %TEMP% directory, or "" when unavailable.
[[nodiscard]] std::wstring temp_dir();

// Root of the GameLoop installation, or "" when not found.
// Honours a manual override from settings (install_root) first.
[[nodiscard]] std::wstring install_root();

// True when `root` looks like a real GameLoop install (has Application\ or a
// launcher executable), rather than merely being an empty folder named GameLoop.
[[nodiscard]] bool looks_like_install_root(std::wstring_view root);

// Turns a user-picked folder (or path to GameLoop.exe / Application / a version
// folder) into the actual install root. Returns "" for an unusable path.
[[nodiscard]] std::wstring normalize_install_root(std::wstring_view picked);

// Every distinct GameLoop install found on this machine (override first when
// set), from the service image path, registry, ProgramFiles and fixed drives.
[[nodiscard]] std::vector<std::wstring> discover_install_roots();

// Drops cached path resolutions (call after changing settings overrides).
void invalidate_cache();

// %APPDATA%\Tencent\GameLoop (the folder holding db\ and config\<pkg>\), or ""
// when unknown. Derived from Configs.db when a custom DB path is in use.
[[nodiscard]] std::wstring user_data_dir();

// Shared VM data folder (contains app\config\com.tencent.androws.conf).
// Resolved from HKLM GameLoopData, sibling of install root, or install root.
[[nodiscard]] std::wstring game_data_dir();

// Full path to GameLoopData\app\config\com.tencent.androws.conf, or "".
[[nodiscard]] std::wstring androws_conf();

// Newest <root>\Application\<ver> directory, or "" when absent.
//
// "Newest" is a NUMERIC component-wise compare, not a lexical one. The Python
// original used sorted(glob(...))[-1], which put "10.0.0.0" before "7.0.167.0"
// and picked the wrong build after a major-version bump. See
// str::version_less().
[[nodiscard]] std::wstring app_version_dir(std::wstring_view root = {});

// <root>\Application\<ver>\<name> when that file exists, else "".
[[nodiscard]] std::wstring exe_in_build(std::wstring_view name, std::wstring_view root = {});

// Primary launcher executable for starting GameLoop (GameLoopLauncher.exe / GameLoop.exe / AppMarket.exe)
[[nodiscard]] std::wstring launcher_exe(std::wstring_view root = {});

// Command-line arguments the chosen launcher needs, or "" when it needs none.
// Newer builds ship a root GameLoopLauncher.exe stub that does nothing when
// started bare — the shortcuts invoke it as
//   GameLoopLauncher.exe --from "4" --launch-proc-name "GameLoop.exe"
// so the stub dispatches to the version-dir GameLoop.exe. Verified live on
// 7.0.224.0: bare launch spawns nothing, the shortcut form launches fully.
[[nodiscard]] std::wstring launcher_args(std::wstring_view root = {});

// adb.exe inside the current build directory — the guest-side verification tool.
[[nodiscard]] std::wstring adb_exe(std::wstring_view root = {});

// <root>\Application\<ver>\ano_tmp — the engine's LOCAL template pack directory.
// This is the directory quarantine moves files out of; it only exists on
// builds that ship the packed keymap configs.
[[nodiscard]] std::wstring ano_tmp_dir();

// <root>\Application\<ver>\ano_tmp_quarantine — where quarantine moves them to.
[[nodiscard]] std::wstring ano_tmp_quarantine_dir();

// Registry-derived install location, as a fallback when no fixed-drive scan
// finds it. Reads HKLM\SOFTWARE\Tencent\GameLoop (and the WOW6432Node mirror).
[[nodiscard]] std::wstring install_root_from_registry();

struct HostInfo {
    std::wstring machine; // "AMD64" / "x86" / "ARM64"
    std::wstring release; // "10.0.19045"
    std::wstring version; // "10.0.19045.4291"
};

[[nodiscard]] HostInfo host_info();

} // namespace glt::paths