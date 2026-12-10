# 14 — Current keymap system (live findings, 2026-12)

Companion to `09-knowledge-map.md` and `keymap-auto-switch.md`. Everything below
was observed **read-only** on a live install unless marked otherwise.

## System inspected

| Item | Value |
|---|---|
| GameLoop installer version | `7.0.19.05` (ARP) |
| App build | `7.0.176.0` (`Application\7.0.176.0`) |
| Engine image | `5.10.7000.128` |
| Install root | `D:\Program Files\Tencent\GameLoop` (HKLM `InstallPath`) |
| GameLoopData | `D:\Program Files\Tencent\GameLoopData` |
| Service | `GameLoopService`, Running, start type **Manual** |

This build is the newer **mode-13 keymap generation**, not the
145/146/531686 one the tuner was originally written against.

## Configs.db schema (newer generation)

Tables: `configs`, `global_config`, `key_map_aux_setting`,
`key_map_configs_cache_official`, `key_map_screenshot`, `migrate_status_tb`.

- `configs(id INTEGER PK AUTOINCREMENT, key, value, encrypt, json_data)`
- `key_map_configs_cache_official(id, key, value0, value1, value2, value3, value4)`
- `key_map_screenshot(pkg_name, mode_id, solution_id, pic)` — `pic` is a
  **base64 JPEG** of the layout preview.

No triggers existed in the observed DB (the old `_cache_*` / `_conf_*`
protection triggers were absent).

## Keymap rows observed (CODM package)

- One mode: **13**, display name "Team competition".
- Solutions: `1796750563333` ("Smart key layout", official source `28`) and
  `1796753779183` ("venz keymap", created by the engine at launch).
- Active blob: `<KeyMapSolution>…<KeyMapping>…<SwitchOperation EnableSwitch=
  "…" DisableSwitch="…"/></KeyMapping>…` (94 rules at first capture).
- Official source: `offcial_keymap_data2.<pkg>.13.28`.
- `lastmodeid` = `13`; `recentlyused_mode` = `{"13": <unix>}`.
- Jump table `offcial_config2.<pkg>` (`value1`) references ModeIDs
  **13, 2220, 2221**; modes 2220/2221 have their own official blobs
  (185 and 103 rules in one capture).

## The engine owns the keymap state

Observed repeatedly: after writing old-generation rows (145/146/531686),
`mp.txt` bindings or a flat blob into the DB, the next GameLoop launch rewrote
`lastmodeid`, the jump table, the `smk` mirror and `default.key_mapping` back to
the mode-13 state. Official-row guard triggers (`_cache_upd/_cache_ins/
_cache_del` with `RAISE(FAIL)`) **did** hold the official blobs in place, but the
keybinding UI still showed the engine's layout. Conclusion: the UI reads a
source outside the rows we can edit (most likely guest-side state), and DB edits
alone cannot switch the keymap generation.

## Export formats: two generations

Two text exports of the same XML family `<KeyMapFileData>` exist:

| File | Mode | Name | Solution | Mappings | Switch rules |
|---|---|---|---|---|---|
| `mp.txt` | 145 | Multi Player | `mpkeymap` | 27 | 0 |
| `br.txt` | 146 | Battle Royale | `brkeymap` | 31 | 0 |
| `betakey.txt` | 13 | Team competition | `venz keymap` | 19 | 23 |

The current system's importer accepts `betakey.txt`-style files and rejects
`mp.txt`/`br.txt`; the Hub/Smart Tool UI does the opposite. Difference is the
mode the file targets and the solution format, not the outer wrapper.

**mp/br were successfully imported into the current system** by converting
them: keep the accepted `betakey.txt` envelope (ModeID 13, StartInfo, Switch
dictionary, encoding) and swap in the Hub `KeyMapSolution` contents. The
converter lives with the research notes, not in the product.

## Other settings observations

- `clarity`, `frame_rate`, `low_latency_mode`, `default_frame_gen_on` were all
  **absent** from `local_user_config` on this build. Writing `clarity=2` was
  accepted and persisted across a launch.
- `host_config` still carries `default_frame_rate=120`, `maximum_frame_rate=240`.
- `smk.conf` (196 Tex ids) is rewritten by the engine on launch; Tex 10004,
  10046, 30046 present, 30004 absent.
- Guest DNS in `androws.conf`: `114.114.114.114`, `119.29.29.29`.

## Smart Tool (GameLoopHub) 2.1.2 — static analysis summary

- Electron app; bundled payload `data/db.xml` is an old-generation keymap
  (modes 145/146/531686).
- "Apply Keymap" kills GameLoop, deletes WAL/SHM, deletes all CODM keymap rows,
  writes the payload, recreates the old triggers and rewrites the whole DB.
  It fails on the newer schema (its SQL refers to `key_map_screenshot.key`,
  which does not exist here).
- "Restore DB" replaces the live DB with a 57 KB bundled reference DB whose
  keymap rows are placeholders (jump table 361 chars vs ~14,000 live).
- On "launch game" it drops a hidden random-named `gl_helper.exe` in `%TEMP%`
  and runs it; the helper is a process memory patcher for
  `GameLoopEmulator.exe` (`ReadProcessMemory`/`VirtualProtectEx`/
  `WriteProcessMemory`, rules `version_patch`, `digit_patch`,
  `optimization_patch`, `prologue_patch_a`).
- The app is unsigned and its own UI disclaimer mentions ban risk.
- It was **never executed** during this analysis.

## Open questions

- Where does the keybinding UI actually read the active layout from?
- What do modes 2220 / 2221 correspond to (BR / DMZ)?
- Should the guard triggers be removed after testing?
