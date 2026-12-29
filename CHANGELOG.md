# Changelog

All notable changes to this project are documented here.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

* **First-run restore point + one-click rollback.** On the first launch with
  GameLoop found, the tuner quietly saves Configs.db + smk.conf backups and a
  full `.gltbak` baseline in `%APPDATA%\GameLoopTuner\baseline.gltbak`. Overview
  and Backups show a **Restore original settings** button; its confirmation
  explicitly lists what is restored (keymap, smk.conf, clarity/latency flags,
  VM allocation) and what is **not** covered (guest DNS in `androws.conf`,
  `ano_tmp` quarantine, transient process priorities / DNS cache). Restoring
  closes GameLoop, takes a safety snapshot first, and verifies the SHA-256
  digest of the baseline.
* **Spotlight onboarding guide.** After the startup intro on first launch, a
  dimmed walkthrough highlights the protection status, the restore point,
  keymap protection, clarity, locations and backups with plain-language
  explanations. Replayable from Settings.
* **Automatic self-update on launch.** `auto_update_check` now defaults to ON:
  the tuner checks GitHub Releases on startup and automatically downloads and
  installs any newer release after SHA-256 verification (no prompt in auto
  mode). Can be disabled in Settings.
* **Render Clarity now uses GameLoop's real enum** (`0 Auto, 1 4K, 2 2K,
  3 1080p, 4 900p, 5 720p`) instead of a 1–3 guess, so values 4 and 5 display
  correctly and Apply appears as soon as the selection differs from the live
  value.
* **Real application icon** (`IDI_ICON1`) drawn in the sidebar and intro via a
  DX11 texture instead of a recoloured redraw; hype wording removed.

## [2.5.0] — 2026-12-29

### Added

* **"Icon Ember" theme.** Deep-navy surfaces with an ember accent (`#EA542A`)
  sampled straight from `mythic.png`; selectable alternatives (Aurora Indigo,
  Mint Emerald, Neon Violet) in Settings. Edge-to-edge sidebar + page canvas
  with no nested-window insets.
* **Code-rendered startup intro** (diamond emblem, tick ring, sweeping arc,
  glow, drifting grid, live startup status, progress bar; Space/Enter/Esc/click
  to skip; can be replayed or disabled in Settings).
* **Persistent app settings** in `%APPDATA%\GameLoopTuner\settings.json`:
  install-root / Configs.db / smk.conf overrides, accent, intro, dry-run,
  confirm-before-close, background drift monitoring + interval, auto update
  check.
* **Flexible GameLoop discovery + manual overrides.** Install root is found via
  the `GameLoopService` image path, HKLM/HKCU registry, Uninstall keys,
  Program Files and a fixed-drive scan; an explicit override never silently
  falls back to another drive's install.
* **New widget kit:** gradient primary / outlined secondary / soft danger /
  ghost buttons, segmented tabs, custom sliders, animated toggles, drawlist
  badges and pills, gauges, key/value rows, log console.
* **Smart "already fixed" detection.** Overview and Keymaps say the keymap is
  already fixed and locked and skip the redundant re-apply; anything reverting
  flips the page back to "Protection needed".
* **Full Settings page:** GameLoop locations (install / Configs.db / smk.conf
  with browse, auto, detected-install picker, lock status), safety &
  automation, appearance & language, updates/maintenance/about.
* **Quick backup** now covers both Configs.db and smk.conf; new
  `test_new_features.cpp` suite (intro state machine, settings validation,
  path normalisation, IPv4/DNS JSON, `/proc/net` parser, GLABox process plan).

### Changed

* Sidebar reorganized to Overview / Keymaps / Performance / Network /
  Backups / Settings / Activity & Logs; Performance hosts VM-priority tools in
  a tab; Keymaps moved to a dedicated page.
* Backups list shows DATABASE and SMK.CONF snapshots with correct restore
  indexing; restore takes a pre-restore safety snapshot and refuses while
  GameLoop is running.
* Network capture picks the first online ADB serial instead of a hardcoded
  one; DNS input boxes no longer overwrite what you are typing.
* Process plan includes `GLABoxHeadless.exe` / `GLABoxSVC.exe`; processes are
  matched against the selected install root.
* Font atlas glyph ranges trimmed per role (only the symbol blocks and 28 MDL2
  icons actually used), cutting resident memory from ~380 MB to ~144 MB.
* Release build: version 2.5.0 single-sourced into the resource file; `/GS`
  stack cookies enabled.

## [Unreleased]

### Changed

* **The GameLoop Hub (TAC) variant was removed.** The tool now ships a single
  build (`GameLoopTuner-Beta.exe`). The Hub-only sources, its test suite, the
  first-launch variant selector and the variant persistence were deleted; the
  Hub research notes remain under `docs/targets/` for reference.
* **New keymap-generation notes** from a live install are documented in
  `docs/14-current-keymap-system.md` (mode 13 "Smart key layout", the newer
  `Configs.db` columns, and how Hub-style exports differ from what the current
  engine accepts).

### Added

* **Self-update from GitHub Releases.** One silent check per launch against
  `api.github.com/repos/CGRLabs/GameloopTurner` (WinHTTP, system proxy, 5 s
  timeouts); when a newer release exists, the About page grows an *Updates*
  card and the sidebar marks the About entry with an amber dot. The asset for
  the running build is selected automatically — the setup exe when attached
  directly, else the variant portable exe (`GameLoopTuner-Beta.exe` /
  `GameLoopTuner-Hub.exe`), matching what `release.yml` actually publishes.
  Downloads stream into %TEMP% (or the install directory for the portable
  path) while being hashed, and are **refused unless the SHA-256 matches the
  digest the release API reports** — a digestless candidate is skipped, not
  trusted. Install is user-confirmed: the setup path launches the installer
  via `runas` and exits; the portable path self-replaces (running binary
  parked as `<exe>.old`, cleaned up next launch, tuner restarts). Repo URL is
  the current CGRLabs home — the old realLLUKS name no longer resolves on
  the API (HTTP 404), and the About page links were moved with it.
  A `--update-check` console flag exercises the real network path and prints
  the verdict (also the CI-friendly smoke test).
* **UI localisation.** English, Arabic, Spanish, Portuguese, Indonesian,
  Russian, Turkish and Vietnamese. Detected from the Windows display
  language, overridable from a new About card (instant switch — the font
  atlas now covers Latin Extended, Cyrillic, Arabic and Vietnamese diacritics
  up front), persisted to `%APPDATA%\GameLoopTuner\language.txt` with an
  "Automatic (Windows)" default. The lookup key IS the English string, so a
  missing translation degrades to English, never to a blank widget. Tables
  are one shared key list plus per-language positional arrays with
  `static_assert` alignment — a forgotten entry is a compile error. Logs and
  the diagnostic report stay English deliberately (bug-report material).
* **Install preflight.** A read-only schema check (`glt/core/preflight`)
  verifies the install still matches what the fixes were reverse-engineered
  against: install root, Configs.db, expected tables/columns, engine keymap
  state, and the smk.conf shape (blinded + read-only reads as healthy).
  The Dashboard shows the verdict as an *Install Health* card, **Apply All
  refuses to run** on an INCOMPATIBLE verdict instead of silently no-op'ing
  after a GameLoop schema change, and the report gains a `[preflight]`
  section so a broken install can be supported from the report alone.
* **Portable keyboard auto-switch script.** `scripts-ps/Fix-KeyboardAutoSwitch.ps1`
  (plus a double-click `.bat` wrapper) applies the recommended chain without the
  tuner binary: discover Configs.db / smk.conf / install root / newest build
  numerically, preflight the schema, close GameLoop, back up via `VACUUM INTO`,
  flatten + pin the *discovered* active mode in one transaction, derive jump
  Tex ids from the engine's own jump table, blind DB + file, quarantine
  `ano_tmp`, lock `smk.conf` read-only, then verify by fresh re-read.
  `-DryRun`, `-Verify` (exit 0 = solved) and `-Revert` are supported; the
  sqlite3 download fallback is pinned and SHA-256-verified. Manual and the
  7.0.224.0 fresh-reinstall case study: `docs/keyboard-autoswitch-fix.md`.
  Applied and re-verified after a relaunch on a live 7.0.224.0 install.
* Unit tests for all three: version parse/compare (incl. prerelease tags
  like `1.2.0.beta` and the "10.0.0 vs 9.99.99" numeric trap), release
  selection + digest refusal, SHA-256 known vectors, i18n fallback + table
  load, and the preflight pass/warn/fail matrix against fixture databases.

### Changed

* **Version is single-sourced.** `report::kVersion` now reads
  `GLT_VERSION` from `project(... VERSION ...)` (the installer target already
  did); a release cannot ship two disagreeing numbers.
* **CI size regression line recalibrated 2.0 → 2.2 MB.** The 2.0 line
  predates the self-updater and the embedded translation tables (~+170 KB of
  deliberate scope). The alarm stays; it is recalibrated, not removed, and
  the trims that fit most of the growth under it are real: translation keys
  are stored once instead of per language, and the longest help paragraphs
  are translated only where they matter most (Arabic full, Spanish/
  Portuguese minus a few paragraphs, the rest short-string only).

### Fixed

* **Jump-trigger derivation on newer GameLoop builds.** The jump table now
  lives under a suffixed key (`offcial_config2.<pkg>.<ver>.policy1.<hash>`),
  so the exact-key read returned nothing and the fix fell back to the stale
  10004/10046 ids — leaving live triggers (10012/10020/10022 on mode-13
  builds facing mode 2220) in `smk.conf`. `jump_tex_ids` / `jump_tags_detail`
  now union the exact key and every suffixed sibling (fixture-DB tests pin
  both; the script does the same). Symmetrically, Tex 10004 is an in-mode
  switch on that generation and is correctly left alone.
* **Install-root discovery for the bare layout.** Newer installers use
  `<drive>\Program Files\GameLoop` (no `Tencent\` folder); the fixed-drive
  scan now checks that layout after the Tencent ones, preserving the
  established preference order on existing installs.
* **Build 7.0.224.0 marked validated** in the install preflight, after the
  full chain was applied on a fresh install of it and re-verified still
  locked after a relaunch (engine refilled only the dormant DB mirror).

## [2.0.0] — 2026-10-18

### Added

* **`GameLoopTunerSetup.exe` — a first-party installer, replacing Inno Setup.**
  Lives in `native/installer/` and builds as a separate CMake target on the
  same `cmake --build` as the app. It links no imgui and no DX11 — only
  Win32, GDI, Shell and Advapi32 — so it lands at 180 KB instead of the
  ~1.5 MB an off-the-shelf setup costs to ship one self-contained file.
  Installs per-machine to `%ProgramFiles%\GameLoop Tuner`, adds Start Menu
  and optional desktop shortcuts, and registers an Apps & Features entry whose
  `UninstallString` points at the copy of the setup it leaves beside the app.
  The window is hand-painted in GDI so it matches the app without inheriting
  system control theming. Self-elevates via the `runas` verb rather than
  embedding `requireAdministrator`, so a declined UAC prompt is a reportable
  failure instead of a silent one. Supports `--silent` and `--no-desktop`.

### Changed

* **Licence is now Apache-2.0** (was MIT). Apache-2.0 §6 withholds any
  trademark licence, which is what stops a fork from using "Codmsurge" or
  "GameLoop Tuner" to endorse it. Forking and rebranding the application
  itself is still unrestricted. Added `NOTICE`.
* **Rewritten as a native C++20 Windows executable.** The Python + CustomTkinter
  implementation in `legacy-python/` is archived and no longer released.
* **Single-file distribution.** A **1.75 MB** `GameLoopTuner.exe` with a
  statically linked CRT (`/MT`), so there is no `vcruntime140.dll`, no runtime
  install and nothing unpacked into `%TEMP%`. Verified: the import table
  contains only system DLLs.
* **Admin rights requested by the embedded manifest.** Windows raises the UAC
  prompt before the process image is mapped, replacing the runtime messagebox
  the Python build showed.
* **UI rebuilt on Dear ImGui (Win32 + DirectX 11).** Fixed sidebar layout,
  custom charcoal-and-amber theme, and system fonts (Segoe UI / Consolas)
  loaded from `%WINDIR%\Fonts` with per-monitor DPI awareness — replacing the
  bundled bitmap default font.
* **Idle frame throttling.** Four sleep tiers plus whole-frame skipping. Measured
  at 0.22 s of CPU across a 38 s run, with the counter flat between 10 s and
  38 s once startup finished.
* **Close ladder uses native APIs with handle synchronization.** `CreateToolhelp32Snapshot`,
  `OpenProcess`/`TerminateProcess`, the process-management service APIs and
  `AdjustTokenPrivileges(SeDebugPrivilege)` replace the `tasklist` / `taskkill`
  / `sc` shell-outs. `kill_pids` now synchronizes with `WaitForSingleObject` to
  guarantee kernel unmapping and file-lock releases before database writes.
  Expanded process matching covers `AppMarket.exe`, `cefrendererprocess.exe`,
  `androidprocess.exe`, and `aow_exe.exe`. `run_apply` automatically verifies
  and closes GameLoop before database transactions execute.
* **Options & Performance page live synchronization.** Sliders and selectors
  now display and synchronize directly with live detected registry/database values
  (e.g., VM memory in GB, CPU cores, clarity tier, latency flags). Changing them
  outside or in GameLoop automatically updates the options page with no desync or
  confusion.

### Fixed

* **The UI was drawn into ImGui's implicit `Debug` window.** Nothing ever called
  `ImGui::Begin()`, so every widget was filed into the window ImGui creates when
  it has no explicit one — which supplies its own title bar, border, rounded
  corners and collapsing header around the whole application. The UI read as a
  window inside a window. `render_frame()` now opens exactly one window pinned to
  the full client area ( `WorkPos`/`WorkSize` ) and stripped of all chrome:
  `NoTitleBar | NoResize | NoMove | NoScrollbar | NoScrollWithMouse |
  NoCollapse | NoBringToFrontOnFocus | NoSavedSettings`, with window rounding and
  border size zeroed. The theme's `WindowPadding` is left in place, since that is
  what puts pages inside their margins.
* **Dashboard cards collapsed to a few pixels.** `theme::begin_card()` opened its
  child with `ImVec2(0, 0)`, and a `BeginChild` with a zero size takes the parent's
  **remaining** height (`BeginChildEx`: `size_default.y` is `size_avail.y` unless
  `AutoResizeY` is set). On the Dashboard the card's parent is an `AutoResizeY`
  wrapper inside a table cell, and an auto-resizing window has no height yet
  while its contents are still being submitted — so the card measured its
  available height as ~0. Six cards became slivers. On other pages the same card
  sits inside a plain scroll child with a real height, so the bug was invisible
  everywhere except the page it broke. Cards now carry `AutoResizeY` and size to
  their content.
* **`PopItemWidth() too many times!`** on the Dashboard. `card()` pushed
  `PushItemWidth`, called `BeginChild`, then called `PopItemWidth` — a push lands
  on whichever window is current and `BeginChild` switches that window, so the
  pop emptied the child's stack and left the parent's push dangling for the rest
  of the frame. The push and pop now both sit inside the child.
* **The UI rendered no text at all.** Two independent defects in the font atlas,
  both invisible to the compiler and at run time, combined to produce a window
  whose cards, buttons and layout drew perfectly and whose entire text layer
  was blank.

  1. *The glyph range table had no ASCII in it.* `kGlyphRanges` carried only the
     decorative blocks (U+2000–U+27BF, U+E000–F8FF). A non-null `glyph_ranges`
     argument to `AddFontFromFileTTF()` **replaces** ImGui's default set rather
     than extending it, and `ImFontAtlas::GetGlyphRangesDefault()` is exactly
     `{ 0x0020, 0x00FF }` — Basic Latin + Latin Supplement. So no letter, digit,
     space or punctuation was ever rasterised. ImGui's fallback glyph is `?`,
     which is itself ASCII and therefore equally absent, so `ImFont::RenderText()`
     hit `if (glyph == NULL) continue;` and silently skipped every character.
     The result is not tofu boxes — it is no text.

  2. *`ImFontConfig` was memset to zero.* `base_config()` zeroed the struct
     before setting its three fields, destroying the defaults that
     `ImFontConfig::ImFontConfig()` had just installed:
     `RasterizerMultiply = 1.0f`, `RasterizerDensity = 1.0f` and
     `GlyphMaxAdvanceX = FLT_MAX`. With density at 0, `font_size = size × 0 = 0`
     and nothing rasterises; with multiply at 0, the coverage lookup table zeroes
     every glyph's alpha; with max advance at 0, `ImClamp(advance, 0, 0) == 0`
     makes every glyph zero-width so text stacks on itself. The memset also left
     `FontDataOwnedByAtlas == false`, leaking the TTF buffers. ImGui guards this
     with `IM_ASSERT(RasterizerDensity > 0.0f && "Is ImFontConfig struct
     correctly initialized?")`, which compiles out of a release build.

  The table now leads with `0x0020–0x00FF` and covers every block the UI
  actually draws, and `base_config()` default-constructs and overwrites only the
  fields it means to change. Both guards are asserted in
  `native/tests/test_fonts.cpp`, which builds a real atlas and checks that the
  glyphs are present, non-zero-width and actually have lit pixels in the texture
  — the only checks that would have caught either defect.

* **Activity log wrote blank lines.** `App::log` moved its message into the UI
  ring *before* handing the same string to the file writer, so every persisted
  entry was empty. Found by a launch smoke test, not by the unit tests.
* **A button fired on every frame.** `action_row` returns `-1` when nothing is
  pressed; two call sites compared with `== 0` and used `else` for the
  secondary action, so "nothing" was read as a click. The Backups page
  therefore prompted for a backup on every frame.
* **Build directory selection.** `app_version_dir()` compared
   `Application/*.*.*` lexically, so after a major-version bump `10.0.0.0`
  sorted before `7.0.167.0` and the wrong build was chosen. It is now a numeric
  component-wise compare.
* **`smk.conf` backups are listed.** The Backups page globbed for them in the
   `Configs.db` directory, but they are written next to `smk.conf` in a
  different tree, so the restore path was unreachable from the UI.
* **`smk.conf` writes are binary-safe.** CRLF translation is no longer possible,
  which would have broken the next `<Tex>` match over the file.
* **Journal path resolution.** A missing `Configs.db` no longer produces a
  journal in `%USERPROFILE%`; nothing is written instead.

### Added

* **Unit tests** covering the `<Tex>` matcher, the `SwitchOperation` stripper,
   the DB key builders, blob flatness counting, the version sort, the secret
   scrubber, the perf read-modify-write contract, the fixes registry, the
   registry/path/process constants, the **font atlas** (glyph range table
   coverage plus a real atlas build proving ASCII glyphs rasterise with
   non-zero advance and non-zero coverage), and the **card layout** (that a card
   inside an `AutoResizeY` parent keeps a real height, that a card inside a plain
   parent does not swallow it, and that a taller card measures taller). None of
   them require GameLoop installed.
* **Diagnostic report** export (`About` page) — one scrubbed, size-capped text
  file covering paths, processes, registry, keymaps, triggers, `smk.conf`
  integrity, disk and backups.
* **GitHub Actions release workflow** with a pinned-dependency cache,
   `SHA256SUMS.txt`, an assertion that the executable has no non-system DLL
   imports, and a manifest check.
* **`docs/cxx-port-audit.md`** — the Python → C++ port contract, including the
   parity risks found during the audit and how each was resolved.

### Notes

* The recommended fix is unchanged: pin a flat layout, flatten the DMZ and BR
  destinations, blind the jump-trigger textures in both the database and
  `smk.conf`, lock `smk.conf` read-only, and quarantine the engine's local
  template pack. See [`docs/keymap-auto-switch.md`](docs/keymap-auto-switch.md).

## [0.17.0] — Python

* Last release of the Python/CustomTkinter build, archived under
  `legacy-python/`.

[2.0.0]: https://github.com/realLLUKS/GameloopTurner/releases
[0.17.0]: https://github.com/realLLUKS/GameloopTurner/releases