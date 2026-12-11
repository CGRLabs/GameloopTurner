# Research: live system snapshot (before CODM Smart Tool)

Date: 2026-12-08. Purpose: understand the live GameLoop/CODM install **read-only**,
then compare after the CODM Smart Tool changes the keymap system.

## What is in this folder

| Item | What it is |
|---|---|
| `snapshot/Configs.db` | Consistent copy of the live DB, taken via SQLite's online backup API with the source opened `mode=ro` (the live main file is 16 KB with a 1.7 MB WAL - a raw copy would be torn). |
| `snapshot/smk.conf` | Copy of the smart-key template file (live one untouched). |
| `snapshot/com.tencent.androws.conf` | Engine config copy. |
| `snapshot/com.activision.callofduty.shooter.conf` | CODM guest flags copy. |
| `snapshot/system-probe.txt` | Versions, build dir listing, ano_tmp, Setup.json kill list, disk. |
| `registry/*.reg` | Exports of HKCU/HKLM GameLoop registry trees. **Private data - do not share.** |
| `take_snapshot.py` | Reproducible snapshot script. |
| `analyze_snapshot.py` / `deep_dive.py` | Read-only analysis of the copies. |
| `analysis-before.md`, `deep-dive-before.md` | Generated findings. |
| `compare_snapshots.py` | Diffs two snapshot folders (before vs after). |

Nothing outside this folder was written. No GameLoop file, registry value,
hosts entry, or setting was modified.

## Live system (before)

- GameLoop build `7.0.176.0` (installer `7.0.19.05`), engine `5.10.7000.128`,
  install root `D:\Program Files\Tencent\GameLoop` (from HKLM `InstallPath`).
- Classic install layout (GameLoopData sibling), not the `C:\ARENA` Hub layout.
- Keymap DB is a **new generation**:
  - one mode: `13`, one solution `1796750563333` = "Smart key layout"
    (badge version 223, official solution `28`);
  - user blob `keymap_data.unlogin.<pkg>.13.1796750563333` = 94 `SwitchOperation`
    rules (per-key Enable/Disable rules, e.g. `MissileVolley`, `FlyDown`);
  - official blob `offcial_keymap_data2.<pkg>.13.28`;
  - `lastmodeid` = `13`, `recentlyused_mode` = `{"13": ...}`;
  - jump table `offcial_config2.<pkg>` = 147 `<Switch>` entries referencing
    ModeIDs `13`, `2220`, `2221`;
  - **no triggers** in the DB snapshot (the old trigger-guard scheme is gone);
  - old modes 145/146/531686 do not exist on this install.
- `smk.conf`: 196 Tex ids (148 primary + 48 30xxx), writable (no read-only lock).
  Jump-trigger ids: 10004 present (lobby mailbox), 10046 present,
  30046 present, **30004 absent**.
- `ano_tmp`: only cache files (no `ob_*.zip` pack yet).
- Guest DNS still `114.114.114.114` / `119.29.29.29`.

## Why the current tuner cannot tune this install

`fixes::pin_flat()` and `full_chain()` require a **flat (0-rule)** solution in
mode 145. This install has neither mode 145 nor any 0-rule solution, so the
chain fails at the first step. The mode/solution discovery, drift keys and
flatten logic are all written against the 145/146/531686 generation.

## Next step

After the CODM Smart Tool runs, take an "after" snapshot into a sibling folder
and run `compare_snapshots.py <before-dir> <after-dir>` to see exactly which DB
rows, blobs, Tex ids and registry values it changed.
