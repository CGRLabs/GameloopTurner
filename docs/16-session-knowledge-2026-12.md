# 16 — Session knowledge (2026-12-08/09): live system, keymap generations, tools

Consolidated record of everything learned while working on the live install.
Companions: `14-current-keymap-system.md` (system deep dive),
`15-fix-audit.md` (fix-by-fix verdicts), and the `research/` folders in the
repo root (raw snapshots, extracted tools, backups lists).

Nothing below changed a file unless it says so. All writes were backed up.

---

## 1. Live system reference

| Item | Value |
|---|---|
| GameLoop installer version | `7.0.19.05` (ARP) |
| App build | `7.0.176.0` |
| Engine image | `5.10.7000.128` |
| Install root | `D:\Program Files\Tencent\GameLoop` (HKLM `InstallPath`) |
| GameLoopData | `D:\Program Files\Tencent\GameLoopData` |
| AppData | `%APPDATA%\Tencent\GameLoop` |
| Master DB | `%APPDATA%\Tencent\GameLoop\db\Configs.db` |
| smk.conf | `%APPDATA%\Tencent\GameLoop\config\com.activision.callofduty.shooter\smk.conf` |
| Service | `GameLoopService`, **Manual** start, Running |
| Host | 8 logical CPUs, 16 GB physical RAM (32 GB with pagefile) |

The install is the **classic layout** (GameLoopData sibling of GameLoop), not
the `C:\ARENA\GameLoop` Hub layout. `HKLM\SOFTWARE\Tencent\GameLoop` carries
`InstallPath`; the WOW6432Node mirror has only Hyper-V/VT flags.

## 2. Keymap generation on the live install

The DB is the **mode-13 generation**:

- one mode: `13` ("Team competition"), solutions named "Smart key layout",
  "venz keymap", "mpkeymap", "brkeymap" after our imports;
- official source: `offcial_keymap_data2.<pkg>.13.28`;
- jump table `offcial_config2.<pkg>` references ModeIDs **13, 2220, 2221**;
- `lastmodeid = 13`; `recentlyused = {"13":…,"2220":…,"2221":…}`;
- the 2220/2221 blobs were smart (185 / 103 rules) and are the BR/DMZ jump
  destinations.

Schema: `configs(id, key, value, encrypt, json_data)`,
`key_map_configs_cache_official(id, key, value0..value4)`,
`key_map_screenshot(pkg_name, mode_id, solution_id, pic)` where `pic` is a
**base64 JPEG** preview, `migrate_status_tb`, `global_config`,
`key_map_aux_setting`. No triggers existed initially.

### Engine ownership (observed repeatedly)

At launch, GameLoop rewrites `lastmodeid`, `offcial_config2`, the
`androws.<pkg>.smk` mirror, `default.key_mapping` and `smk.conf`, and it
creates new mode-13 solutions. Editing those rows does not stick. What did
stick:

- flattened blob **contents** (user and official) survived launches;
- **guard triggers** (`_cache_upd/_cache_ins/_cache_del` with `RAISE(FAIL)` on
  `offcial_%` rows) blocked the engine's official-row rewrites;
- a **read-only `smk.conf`** is not overwritten - the durable kill-switch.

### Current live state (after our experiments)

- All mode-13 blobs: `mp.txt` layout, 0 switch rules.
- Official 2220/2221 blobs: flattened to 0 rules.
- Guard triggers installed.
- `smk.conf`: read-only, 189 Tex templates; jump Tex ids 10012/10020/10022/10046
  and twins 30020/30022/30046 removed.
- `clarity = 2` (written with GameLoop closed; the running game can overwrite it -
  it jumped to 5 once during play and was set back to 2).

## 3. Export formats: two generations

| File | Mode | Solution | Mappings | Switch rules |
|---|---|---|---|---|
| `mp.txt` | 145 "Multi Player" | `mpkeymap` | 27 | 0 |
| `br.txt` | 146 "Battle Royale" | `brkeymap` | 31 | 0 |
| `betakey.txt` | **13 "Team competition"** | `venz keymap` | 19 | 23 |

The current GameLoop importer accepts `betakey.txt`-style files and rejects
`mp.txt`/`br.txt`; the Hub/Smart Tool UI does the opposite. **`betakey.txt` is
the current system's export**, despite its name.

Conversion that works: keep the accepted envelope (ModeID 13, StartInfo,
Switch dictionary, encoding) and swap in the Hub `<KeyMapSolution>`. This is
implemented in the tuner as:

```
GameLoopTuner-Beta.exe --convert-keymap <hub.txt> <template.txt> <out.txt>
```

`keymaps::convert_hub_export()` is pure string surgery - no AI, no heuristics.

## 4. COD Mobile Smart Tool 2.1.2 (GameLoopHub)

Electron app (NSIS installer, unsigned). Analyzed statically, never executed
by us. Key facts:

- Bundled keymap `data/db.xml` is the **old generation** (145/146/531686).
- "Apply Keymap": kills GameLoop, deletes WAL/SHM, opens the whole DB with
  sql.js, **deletes every CODM keymap row**, writes its payload, recreates old
  triggers, rewrites the whole DB. It fails on the new schema because it runs
  `DELETE FROM key_map_screenshot WHERE key LIKE ?` and the new table has no
  `key` column.
- "Restore DB": deletes the live DB and copies a 57 KB bundled reference DB
  over it (jump table 361 chars vs ~14,000 live; official layout 50-char
  placeholder; no screenshot table). **Do not use.**
- On "launch game" it drops `gl_helper.exe` in `%TEMP%` under a random name and
  runs it hidden; the helper patches `GameLoopEmulator.exe` memory
  (`ReadProcessMemory`/`VirtualProtectEx`/`WriteProcessMemory`, rule names
  `version_patch`, `digit_patch`, `optimization_patch`, `prologue_patch_a`).
  This is the anti-cheat-risky "injection".
- Its own UI disclaimer mentions ban risk.

## 5. XD Performance Fix / XD SPEED UP ANDRO

Same unsigned .NET WPF single-file binary (71 MB) under
`%LOCALAPPDATA%\Programs\XD Performance Fix`; the second shortcut passes
`--speedup`. Static analysis only.

- Main mode: forces a Samsung `SM-X946B` identity into `*.guest_config`,
  forces clarity/DPI/vsync via triggers on PUBG (`com.tencent.ig`) config rows,
  and can run `bcdedit /set hypervisorlaunchtype off` (disables Hyper-V, WSL2,
  Docker, Windows Sandbox, VirtualBox compat until reverted).
- Speed-up mode: ADB tweaks - animation scales, pointer speed, background
  process limit, scan/background drawers off, cached_apps_freezer disabled,
  fixed-performance-mode, `pm compile -m speed-profile`, dexopt, logcat clear,
  `pm trim-caches 512M`, `am kill-all`.
- No memory injection found in this tool.

## 6. VM allocation: UI vs registry

The in-game Performance Settings screen shows the **preset tier's nominal
values** (`SimulatorHardwareConfig.mid = 4 cores / 4 GB` for "Medium"), not the
effective override. Live registry `Settings\Common` held
`PerformanceCpuCoreNum = 6`, `PerformanceMemoryGb = 8`, `PerformanceMode = 1`.
Choosing **Custom** in the UI is what displays/edits the real numbers.

## 7. Tuner changes made in this session

- Hub variant removed end-to-end (sources, tests, variant picker, CMake targets).
- Fix registry consolidated 13 → 4: `AutoSwitch`, `Latency`, `NoFrameGen`,
  `Priority`. The auto-switch chain is now active-mode based and derives jump
  Tex ids from the engine's own jump table.
- `--diagnose` CLI added (paths, preflight, keymap, registry, backups, smk).
- Preflight version check fixed to read the HKCU app build, not the HKLM
  installer version; `7.0.176.0` marked validated.
- Dashboard reworked: summary strip + responsive two-column cards + Drive and
  Service cards.
- Navigation simplified: Backup Bundle merged into Backups as a tab; sidebar
  down to 8 entries; Keymaps renamed "Keymap Fix".
- Sidebar status widget, Performance presets, and long About text removed.

## 8. Backups and where things are saved

- `research/2026-12-08-before-smarttool/` - first full snapshot.
- `research/cod-smart-tool-2.1.2/safety-backups/` - DB + smk + registry exports.
- `Configs.db.bak-*` in `%APPDATA%\Tencent\GameLoop\db` (8+ backups,
  including `bak-permanent-*`, `bak-experiment1..4-*`, `bak-clarity-*`).
- `smk.conf.bak-permanent-*`, `smk.conf.bak-twins-*` beside `smk.conf`.
- Registry exports contain device identifiers - keep private.

## 9. Open questions

- Where the keybinding UI reads the active layout from (DB mirrors are not
  authoritative; guest-side state is the leading hypothesis).
- What modes 2220/2221 exactly are (BR/DMZ), and whether their flattened
  official blobs stay flat after a GameLoop update.
- Whether guard triggers can upset a future GameLoop update (remove them
  before updating if anything misbehaves).
