# GameLoop + CODM research bundle

Everything learned about this machine's GameLoop / CODM setup, in one folder.
Assembled 2026-12-11. The authoritative document is `docs/00-master-gameloop-codm.md`.

## Start here

| File | What it is |
|---|---|
| `docs/00-master-gameloop-codm.md` | **The master reference** — emulator, CODM files, keymaps, measured performance, WHPX/Houdini/ANGLE translation stack, Windows factors, network, safety, rollback, drift, tool direction, external verification |
| `docs/17-live-map-2026-12-10.md` | First live probe (2026-12-10), kept as the raw forensic trail |
| `docs/18-performance-safety-report.md` | The standalone performance/safety write-up |
| `docs/anti-cheat-observation.md` | Anti-cheat research plan, evidence on "abnormal data", static findings, boundaries |
| `docs/anti-cheat-observation-results.md` | **Live passive capture results** — Pandora files and guest sockets stable over 20 s, host endpoints, tooling caveats |

## Measured data

| File | What |
|---|---|
| `measurements/codm-load.csv` | Baseline rows from `Measure-CodmLoad.ps1`, captured with CODM running |
| `observations/` | Created when the anti-cheat capture is run |

## Scripts

All read-only unless the name says otherwise. All discover the GameLoop install
from the service path — no hardcoded drive letters or versions.

| Script | Purpose | Writes |
|---|---|---|
| `Get-EmulatorDiagnosis.ps1` | Limiter report: VBS/HVCI, WHPX vs VT-x, host/guest balance, memory, USB suspend, oversampling | none |
| `Measure-CodmLoad.ps1` | One CSV row of host + guest load for A/B testing | CSV only |
| `Capture-AntiCheatObservation.ps1` | Passive capture — **currently unreliable**, see results doc; use direct Bash ADB instead | evidence files only |
| `Get-CodmConnections.ps1` | Guest sockets via ADB | none |
| `Monitor-Jitter.ps1` / `Monitor-Connection.ps1` | Ping / connection logging | CSV |
| `Backup-GameLoopSettings.ps1` | Export GameLoop registry key | backup files |
| `Restore-GameLoopSettings.ps1` | Import a `.reg`, backing up current first | registry |
| `Set-GameLoopRender.ps1` | `RenderMode` / `RenderUserType` / `ShowFps` | 3 registry values |
| `Force-KeymapLock.ps1` | Re-assert read-only `smk.conf` | file attribute |
| `New-VTxRestorePoint.ps1` | System Restore point | none |
| `Set-HypervisorOff.ps1` / `Set-HypervisorAuto.ps1` | Boot hypervisor toggle | one bcdedit value |

**Important:** `Set-HypervisorOff.ps1` writes `hypervisorlaunchtype off`, which on
this machine was **already off** and therefore did nothing. VBS/HVCI is what kept
the hypervisor alive. See master doc §20 before using either script.

## The performance picture in one paragraph

Three translation layers cost CPU: **Houdini** (CODM's arm64 code → x86_64 guest),
**WHPX** (VirtualBox forced through the Windows hypervisor because Memory Integrity
is on), and **ANGLE** (guest GLES → host D3D). The GPU sits at ~22%, the guest
peaks at 3.56 of 4 vCPU, and the host runs 53–75%. The guest is not short of RAM
(3.3 GB free) or cores, and reducing clarity does not fix a CPU-bound game.
Disabling VBS/HVCI is the only remaining lever with published, meaningful upside
(10–30% for VirtualBox under Hyper-V) — and it is a security trade-off.

## Resource reset (2026-12-11)

CODM's `PufferQts` / `ExtractQts` resource folders were backed up from the guest
to `D:\CODM-Resource-Backup\` (4.75 GB, 2,958 files) and then deleted inside the
guest so the game would re-download its resource/update files in-game. The game
APK, account state, `Config/`, `il2cpp/`, `Pandora/` and `RecordFiles/` were left
untouched. Restore instructions are in `D:\CODM-Resource-Backup\README.txt`.

This does **not** let you choose which guns or skins are downloaded — CODM
fetches its full resource set. It fixes stale/corrupt assets only.

## Safety

* No game files are modified anywhere in this bundle.
* The anti-cheat work is passive observation only — no hooks, patches, spoofing
  or bypass.
* "Abnormal data" (error 15035) is an automated environment flag, not a
  report-driven ban. See `anti-cheat-observation.md`.
* Every change documented in the master doc has a named rollback artefact.

## Notes

`notes/static-anti-cheat.txt` records the endpoint search on the host anti-cheat
binaries. It found only DigiCert code-signing URLs — the binaries are packed or
encrypted, so static analysis was inconclusive.
