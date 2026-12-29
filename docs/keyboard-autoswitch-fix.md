# Keyboard auto-switch fix — root cause, the durable chain, and the portable script

Companion to [`keymap-auto-switch.md`](keymap-auto-switch.md) (the investigation
trail on classic builds) and [`14-current-keymap-system.md`](14-current-keymap-system.md)
(the mode-13 generation). This document is the operating manual for the fix:
what breaks your layout, why each step exists, and how
[`scripts-ps/Fix-KeyboardAutoSwitch.ps1`](../scripts-ps/Fix-KeyboardAutoSwitch.ps1)
applies the identical chain without the tuner binary.

## TL;DR

GameLoop does **live scene detection**: while the game runs it matches `<Tex>`
image templates from `smk.conf` against the screen and flips the active keymap
mode when it recognises a lobby / skill-select box. Editing keymaps in the UI
loses to this. The durable fix is five local steps, in this order:

| # | Step | Why it is load-bearing |
|---|---|---|
| 1 | **Flatten** every user layout of the active mode (strip `<SwitchOperation>` smart rules) | Any in-memory engine flip then lands on fixed keys that cannot change |
| 2 | **Pin** a flat layout (`lastSolutionId`) + `lastmodeid` | The mode the engine returns to always starts from a 0-rule layout |
| 3 | **Legacy destinations** (classic builds only): flat 0-rule user blobs for DMZ/BR | Defense in depth if a legacy jump ever fires anyway |
| 4 | **Blind** the jump-trigger `<Tex>` templates in the DB mirror **and** the `smk.conf` file | No template, nothing for scene detection to match |
| 5 | **Lock + quarantine**: move `ano_tmp` pack aside, mark `smk.conf` **read-only** | The kill-switch. The runtime restore cannot overwrite a read-only file, even though the engine regenerates the pack |

Skipping step 5 is why hand-edits "work until they don't": the engine re-burns
`smk.conf` mid-session from its local pack (`ano_tmp/ob_*.zip`), so a blinded
but writable file grows its templates back. Blocking Tencent's servers does
not help — the pack is local. Verified live: with the file locked, the pack
may regenerate yet the mode never jumps.

## How the pieces fit

- `Configs.db` — `%APPDATA%\Tencent\GameLoop\db\Configs.db` (Roaming). Tables
  `key_map_configs_cache_official (key, value0, value1, …)` and
  `configs (key, value, …)`. **Never copy this file raw while GameLoop is
  closed-or-running against a live WAL** — the `-wal` sidecar can be
  megabytes bigger than the main file (observed: 4 KB main, 2.4 MB WAL on a
  fresh install). Backups go through `VACUUM INTO` / the SQLite online
  backup API, which fold the WAL into a consistent snapshot.
- User blobs `keymap_data.unlogin.<pkg>.<mode>.<sol>` — writable. Official
  blobs `offcial_keymap_data2.…` (GameLoop's own misspelling — do not
  "correct" it) are never written by the fix.
- `lastmodeid.unlogin.<pkg>` — active mode. `keymap_mode.unlogin.<pkg>.<mode>`
  — per-mode JSON (`lastSolutionId`, `solutions{…}`).
- The jump table `offcial_config2.<pkg>` (`value1`) is the engine's own list
  of `<Switch Name=… TextureId="N" ModeID="M">` triggers. A switch whose
  `ModeID` differs from the active mode is a **mode-jump trigger**; it fires
  on Tex templates **10000+N and 30000+N** in `smk.conf`. Ids are derived
  from this table at run time — never assumed (see below for why).
- `smk.conf` (`config\<pkg>\smk.conf`) is the **operative** template source.
  The DB row `androws.<pkg>.smk` is a dormant mirror the engine refills
  harmlessly; blinding it is hygiene, and `-Verify` deliberately does not
  gate on it.

### Modes across generations

| Generation | Active | Jump targets | Notes |
|---|---|---|---|
| Classic | 145 (Multiplayer) | 146 (BR), 531686 (DMZ) | Known Tex triggers 10004 (lobby mailbox → DMZ), 10046 (skill box → BR), +20000 twins |
| Current (mode 13) | 13 | 2220, 2221 (2221 is named DMZ in the jump table) | Jump-table key is suffixed (below); triggers are build-specific |

Nothing in the fix hardcodes a mode id: the active mode is read from
`lastmodeid` (fallback 145), layouts and solution ids from the mode JSONs,
and legacy flattening only runs when the exact classic official blobs exist.
That is what lets one script serve both generations.

### The suffixed jump-table key (why derivation matters)

Current builds store the jump table under
`offcial_config2.<pkg>.2.7.0.19.12.policy1.<content-hash>` instead of the bare
classic key. Reading only the bare key returns nothing, and the old fallback
({10004, 10046, 30004, 30046}) then misses this build's real triggers
(**10012, 10020, 10022, 10046 + 30000 twins** — parachute/backpack/skill-box
jumps to mode 2220). Symmetrically, Tex 10004 still exists in this build's
`smk.conf` but its `TextureId=4` switch carries **no** `ModeID` (an in-mode
switch, not a jump), so it must *not* be blinded on derivation alone. The fix
therefore unions every `offcial_config2.<pkg>%` row and keeps only
`ModeID ≠ active` triggers; the known-id fallback applies only when a build
has no ModeID jumps at all. (Native `keymaps.cpp::jump_tex_ids` was widened
to match — see CHANGELOG.)

## What the script does, step by step

`scripts-ps/Fix-KeyboardAutoSwitch.ps1` (Windows PowerShell 5.1 and PowerShell
7; `Fix-KeyboardAutoSwitch.bat` is the double-click wrapper):

1. **Discover** — no usernames, drives or versions hardcoded:
   - `Configs.db` from the Roaming AppData known folder; `smk.conf` derived
     from it (`<root>\config\<pkg>\smk.conf`). Override: `-DbPath`/`-SmkPath`.
   - Install root: `GameLoopService` image path → ProgramFiles variables →
     every fixed drive (`Program Files\Tencent\GameLoop`, `Tencent\GameLoop`,
     `Program Files\GameLoop`, `GameLoop`) → HKLM/HKCU registry. Override:
     `-InstallRoot`. (Current installers use `C:\Program Files\GameLoop` —
     the bare layout.)
   - Newest `Application\<version>` by **numeric** component compare
     (lexical sorting puts `10.0.0.0` before `7.0.167.0`).
   - Package: `-Package`, default `com.activision.callofduty.shooter`.
2. **Preflight** — tables/columns the fix was reverse-engineered against must
   exist, otherwise it stops loud instead of writing no-ops (mirrors the
   tuner's install-health gate).
3. **Close GameLoop** (admin required; the script self-elevates via UAC).
   Writes under a live engine get overwritten on exit. `-KeepGameLoopOpen`
   refuses instead (exit 3). The Windows service is never stopped.
4. **Back up** `Configs.db` via `VACUUM INTO
   …Configs.db.bak-fixkeyboard-<stamp>`; refuse to write without it.
5. **One transaction** (`BEGIN IMMEDIATE … COMMIT`, `.bail on`): flatten +
   pin + legacy + blind-DB-mirror (steps 1–4 above). Any error rolls the
   whole batch back; the backup is kept either way.
6. **Blind the file**: backup `smk.conf.bak-fixkeyboard-<stamp>`, clear the
   read-only lock (re-runs on a locked file must work), rewrite binary-safe
   (LF preserved, BOM preserved if present).
7. **Quarantine + lock**: move `ob_*.zip`, `config2.dat.*`, `cache_crc.dat`,
   `cache_md5.dat` from `ano_tmp` to `ano_tmp_quarantine`, then set
   `smk.conf` read-only **last** — this is the step that makes it stick.
8. **Verify by fresh re-read.** Exit 0 only if all four hold: flat layout
   pinned, active mode fully flat, no jump templates in the file, file
   read-only. Elevated runs leave a transcript at
   `%TEMP%\glt-fixkeyboard-<stamp>.log`.

`sqlite3.exe` is taken from `-SqlitePath`, PATH, or common tool locations;
otherwise the official SQLite tools are downloaded once to
`%TEMP%\glt-sqlite-tools` and run only if size **and** pinned SHA-256 match
(`sqlite-tools-win-x64-3500400.zip`, 6430656 bytes,
`8CE18347…13AD5`). Offline machines: pass `-SqlitePath`.

### Usage

```powershell
.\Fix-KeyboardAutoSwitch.ps1            # apply (UAC prompt; closes GameLoop)
.\Fix-KeyboardAutoSwitch.ps1 -DryRun    # show the exact plan, write nothing
.\Fix-KeyboardAutoSwitch.ps1 -Verify    # read-only verdict, exit 0 = solved
.\Fix-KeyboardAutoSwitch.ps1 -Revert    # restore .bak-fixkeyboard-* backups
.\Fix-KeyboardAutoSwitch.bat            # double-click equivalent
```

Exit codes: `0` ok/verified · `1` failed or verify mismatch · `2` bad
usage / GameLoop not found · `3` GameLoop still running, refused to write.

### Acceptable noise after a successful fix

- The engine refills the **DB smk mirror** with templates at launch.
  Dormant — the file is what scene detection reads. `-Verify` reports but
  does not fail on it. (Observed live on the 2026-12-29 relaunch.)
- `recentlyused_mode` and pointer fields flip in memory. Harmless once
  every landing is a 0-rule layout — which is why they are not gated on.
- The `ano_tmp` pack regenerates. Harmless while `smk.conf` is read-only.

### After a GameLoop update

An update can ship a fresh writable `smk.conf` with templates back (the
sidebar **Drifted** state in the tuner). Re-run the script — it is
idempotent and re-blinds/re-locks in one pass.

### Relationship to the other implementations

- **Native tuner** (`native/src/core/fixes.cpp::disable_auto_switch`) — the
  reference implementation. This script mirrors its chain step-for-step;
  the two differences are deliberate script-side hardenings: every
  occurrence of a Tex id is removed (native removes the first per id), and
  every occurrence is counted in the log.
- **`Force-KeymapLock.ps1`** — the earlier prototype. It additionally
  flattens *official* blobs and installs `_cache_*` guard triggers, which
  the proven chain does not do (official rows are trigger-guarded on
  classic builds, and the current tuner deliberately never writes them).
  It also reads only the exact jump-table key, picks the version directory
  lexically with a hardcoded `D:\…` first, and downloads SQLite unverified.
  Prefer this script; the prototype is kept for reference.

## Case study: fresh reinstall, 2026-12-29 (this project owner's PC)

- Installer `7.0.19.12`, app build `7.0.224.0`, install root
  `C:\Program Files\GameLoop` (bare layout — neither classic candidate
  matches; found via the `GameLoopService` image path).
- Active mode **13**; two user layouts (`brkeymap`, `mpkeymap`), both
  already 0-rule — so flatten was a no-op and the work was pin + blind +
  lock + quarantine. Legacy DMZ/BR skipped (no classic official rows).
- Jump table under the suffixed key; derived triggers
  {10012, 10020, 10022, 10046, 30012, 30020, 30022, 30046}; 7 present in
  the file (30012 already absent).
- Result: `smk.conf` 196 → 189 Tex templates, read-only; 3 pack files
  quarantined; backups `…bak-fixkeyboard-20261229-132252` (DB + smk.conf).
- Proof: GameLoop relaunched and fully initialized (UI + emulator up);
  re-verify still **SOLVED** — file blinded and locked, pin intact. The
  engine refilled only the dormant DB mirror, as predicted.
- Build `7.0.224.0` was added to the tuner's validated-versions list on
  the strength of this run.

## Troubleshooting

| Symptom | Action |
|---|---|
| UAC declined / not admin | The script exits 2 and says so. Approve the prompt, or run from an elevated terminal. |
| `sqlite3.exe could not be obtained` | No network and nothing on PATH: install SQLite tools and pass `-SqlitePath`. |
| Exit 3, GameLoop still running | Let it close GameLoop (default), or tray-quit manually and re-run. Never write under a live engine. |
| `-Verify` exit 1 after applying | Read its checklist lines; re-run the apply (idempotent). If a line persists, the build's schema/template format changed — attach the `%TEMP%\glt-fixkeyboard-*.log` transcript to a bug report. |
| Layout still switches in-game | Check `-Verify` says SOLVED *with the game closed*, then relaunch once. If pointers flip but keys stay fixed per layout, that is the acceptable-noise case above. |
| Want the original behaviour back | `-Revert` restores the timestamped DB + smk.conf backups, moves the pack back and clears the lock. Backups are kept on disk. |
