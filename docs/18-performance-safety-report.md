# 18 — Performance, tuning and safety report

**Machine:** i3-12100 (4C/8T) · 15.7 GB · RX 5700 XT 8 GB · Win 11 Pro 26100 ·
Dell E177FP 1280×1024 @ 60 Hz
**Software:** GameLoop 7.0.176.0 / engine 5.10.7000.128 · CODM 1.0.60 (17150)
**Written:** 2026-12-10, from live measurement, not inference.

---

## 0. The honest summary

You asked how to make the game "safely use pretty much all the resources."
The uncomfortable answer is: **it already has access to all of them, and that is
not what is limiting it.**

Three facts define your ceiling, in order of impact:

| # | Limiter | Evidence | Can it be changed? |
|---|---|---|---|
| 1 | **The VM runs on WHPX, not raw VT-x** | `UseNEMInstead=1`, `fHMEnabled=false`, `WinHvPlatform.dll` loaded | Yes — but it is a **security trade-off**, not a free win |
| 2 | **7.8× pixel oversampling** | renders 2560×1440, shows 916×515 | Yes — `clarity` tier |
| 3 | **Host CPU contention** | host 79%, guest 219% idle | Partly — background services, your own builds |

Notice what is *not* on the list: GPU (19.9%), RAM inside the guest (1.46 GB of
5.8 GB), and vCPU count (guest is idle more than half the time).

**Therefore: adding resources will not help. Removing overhead will.**
Raising VM RAM from 6 GB to 8 GB would actively *hurt*, because the host already
sits at 3.1 GB free and 22.5 GB committed against a 23.6 GB limit — you would
push Windows into paging, and paging stutter is far worse than any fps gain.

Safety comes first in this document (§9) and the rollback plan is §13. Nothing
here has been applied.

---

## 1. Measured baseline

Everything below was sampled with CODM in the foreground on 2026-12-10.

| Metric | Value |
|---|---|
| Host CPU total | 79% of 8 threads |
| `GLABoxHeadless` (VM backend) | 36.2% ≈ 2.9 threads |
| `GameLoopEmulator` | 1.7% |
| `dwm` | 3.0% |
| GPU 3D engine | 19.9% |
| CODM in guest | 149–174% (1.5–1.7 of 4 vCPU) |
| Guest CPU headroom | **219% idle of 400%** |
| CODM VmRSS | 1.46 GB of 5.79 GB |
| Guest swap | 8.0 GB allocated, **0 used** |
| Render buffer | **2560 × 1440** (3.69 MP) |
| Host window | 916 × 515 (0.47 MP) |
| Guest vsync | 8,333,333 ns → **120 Hz** |
| Panel | 1280 × 1024 @ **60 Hz** |
| Host memory | 3.1 GB free, 22.5 GB committed / 23.6 GB limit |
| Pagefile | 8 GB allocated, 450 MB in use |
| Android disk (VHD) | 15.6 GiB, dynamic |

### The paradox that explains everything

```
guest:  400% cpu,  169% user,  219% idle    ← over half of 4 vCPU idle
host:   79% total CPU                        ← nearly saturated
```

Android is relaxed while the host sweats. That is only possible if the work is
happening **outside** the guest: VM exits, draw-call translation, frame copying,
host compositing. This is the emulation tax, and it is the thing to attack.

---

## 2. The performance model

```
CODM → GLES/Vulkan → guest gralloc → AndrowsVideo
     → Wormhole shared memory (14.7 MB/frame @ 2560×1440)
     → AMD ANGLE (GLES → D3D) → RX 5700 XT → DWM → 60 Hz panel
```

What scales with **pixels**: the Wormhole copy, the blit/downscale, part of
ANGLE's work, GPU rasterisation.

What scales with **draw calls** (pixel-independent): ANGLE's per-call validation
and state translation, guest→host transitions.

What scales with **threads**: guest compute, which you have spare.

Practical reading: cutting resolution attacks the pixel-proportional half. It
will help, but it cannot remove the draw-call half — so expect **modest, real
gains, not a transformation**. The transformation, if it exists, is §3.

---

## 3. Limiter #1 — WHPX instead of VT-x (the big one)

From `Image\Logs\VBox.log` at boot:

```
fHMForced=true - No raw-mode support in this build!
UseNEMInstead       <integer> = 0x0000000000000001 (1)
HM: Setting fHMEnabled to false because fUseNEMInstead is set.
NEM: info: Found optional import WinHvPlatform.dll!WHvQueryGpaRangeDirtyBitmap
NEM: info: Found optional import WinHvPlatform.dll!WHvSetVirtualProcessorState
```

Translation: VirtualBox **cannot take VT-x directly**, because the Windows
hypervisor already owns it. It falls back to **NEM** — the Windows Hypervisor
Platform API (`WinHvPlatform.dll`). Every guest operation goes through the
Windows hypervisor instead of straight to the CPU.

Why the hypervisor owns VT-x: **VBS is running.**

```
VirtualizationBasedSecurityStatus : 2      (running)
SecurityServicesRunning           : {2}    (HVCI / Memory Integrity)
SecurityServicesConfigured        : {2}
```

HVCI (Core Isolation → Memory Integrity) keeps the hypervisor resident, which is
exactly what locks VirtualBox out of hardware virtualisation.

**This is very likely the dominant cost**, and it explains the guest-idle /
host-busy paradox better than anything else: the guest's work is cheap, but
every transition between guest and host is expensive.

### The trade-off — read before touching

Disabling VBS/HVCI (`bcdedit /set hypervisorlaunchtype off`, or turning off
Memory Integrity in Windows Security) would let GameLoop use VT-x directly.
Expected result: a **large** reduction in the 36% host overhead.

But:

* Memory Integrity is a real security feature. Disabling it lowers protection
  against kernel-level malware. **This is your decision, not mine to make.**
* WSL2, Docker, Windows Sandbox, and any Hyper-V feature stop working until you
  revert.
* Requires a reboot both ways.
* GameLoop's registry currently says `HyperVState=1`, so it is *configured* to
  expect Hyper-V. Test after changing, and revert if GameLoop fails to boot the
  VM.

### The safe way to test it

The repo already contains the tooling, written to be reversible:

| Script | Does |
|---|---|
| `scripts-ps/New-VTxRestorePoint.ps1` | Creates a System Restore point first |
| `scripts-ps/Set-HypervisorOff.ps1` | Records `hv-before-<stamp>.txt`, then one `bcdedit` write |
| `scripts-ps/Set-HypervisorAuto.ps1` | Reverts to the default |
| `scripts-ps/Backup-GameLoopSettings.ps1` | Exports the whole GameLoop registry key |

Recommended order: restore point → backup → `Set-HypervisorOff` → reboot →
launch CODM → re-run the §1 capture → compare. If the gain is not clearly worth
the security cost, `Set-HypervisorAuto` → reboot.

**Do not do this while you are mid-something.** It is a two-reboot experiment.

---

## 4. Limiter #2 — 7.8× oversampling

`clarity = 2` yields a **2560×1440** render buffer. That is composited at 120 Hz
and squeezed into a 916×515 window on a 1280×1024 panel.

| Target | Pixels | vs window | Copy at 120 fps |
|---|---|---|---|
| 2560×1440 (now) | 3.69 MP | 7.8× | ~1.8 GB/s |
| 1920×1080 | 2.07 MP | 4.4× | ~1.0 GB/s |
| 1280×720 | 0.92 MP | 2.0× | ~0.44 GB/s |

Even 720p still supersamples the 916×515 window. On a 17-inch 5:4 panel at
1280×1024, **tier 1 will look essentially identical** — you are throwing pixels
away before they reach the glass regardless.

Note honestly: because the GPU is at 19.9%, most of this cost is the copy/blit
path, not shading. So the gain is in host CPU, which is precisely where you are
constrained. That is the right place to win.

**Caveat:** I have measured tier 2 only. The tier→resolution table is inside
`GameLoop.exe`; tiers 1 and 3 must be measured, not assumed.

---

## 5. Limiter #3 — host contention

Background load measured *during gameplay*:

| Process | % of machine | Note |
|---|---|---|
| `searchindexer` | 9.4% | Windows Search, indexing your drives |
| `msmpeng` | 5.0% | Defender real-time scan |
| `dwm` | 3.0% | compositor, unavoidable |
| your builds (`rustc`, `makensis`) | varies | was 30% at one point |

Windows Search + Defender alone cost **more than the emulator UI**. On a
4-physical-core box that is not noise.

Mitigations, in order of safety:

1. **Don't compile during matches.** Cheapest win available, zero risk.
2. **Pause indexing while playing** — `Stop-Service WSearch` (reverts on reboot,
   or `Start-Service WSearch`). Safe, reversible, no config change.
3. **Defender exclusion for the GameLoop folders** — real but *security-relevant*:
   excluding `D:\Program Files\Tencent\GameLoop` and `GameLoopData` from real-time
   scanning stops Defender hashing multi-GB VHDs. Only do this if you accept the
   reduced coverage. Needs admin.
4. **Don't add VM RAM.** See §0.

---

## 6. Windows-side factors — complete table

| Item | Current | Effect on this workload | Recommendation | Risk |
|---|---|---|---|---|
| **VBS / HVCI** | **Running** | Forces WHPX; biggest single cost | Test off (§3) | **Security** |
| **USB selective suspend** | **Enabled (AC+DC)** | Micro-stalls on the RNDIS tether | Disable on AC | None |
| **Power plan** | High performance | Already correct | Leave | — |
| **Windows Search** | Automatic, running | 9.4% CPU during play | Stop during play | None |
| **Defender real-time** | On | 5% CPU; scans VHDs | Optional folder exclusion | Security |
| **Game Mode** | Not configured | Minor scheduler priority | Leave default | — |
| **HAGS** | Not configured (off) | Little effect here; GPU is idle | Leave off | — |
| **Fullscreen optimisation** | `DisableFullscreenOptimization=0` | Can add a frame of latency in fullscreen | Try 1 **only if** fullscreen feels laggy | Low |
| **Memory compression** | (not queryable non-admin) | Minor | Leave | — |
| **Pagefile** | 8 GB, 450 MB used | Headroom exists | Leave | — |
| **Committed memory** | 22.5 / 23.6 GB | Tight; paging risk under load | Reduce background apps | None |
| **Network throttling (MMCSS)** | Default | Throttles packet processing to 10/ms | `NetworkThrottlingIndex=0xFFFFFFFF` + `SystemResponsiveness=0` | Low |
| **DNS** | Engine hardcodes `114.114.114.114`, `119.29.29.29` | Dead/slow from your location | Override at adapter only | None |
| **Default routes** | 2 (tether 25, Wi-Fi 55) | Metrics break the tie cleanly; no flapping | Disable Wi-Fi during play | None |
| **Thermals** | i3-12100, stock cooler | Sustained 79% CPU load | Monitor; a cheap tower cooler is the real fix if throttling | None |
| **GPU driver** | 32.0.21045.29003 | Fine | Don't update mid-experiment | Low |

### On the USB selective suspend finding

It is **currently Enabled** on both AC and DC:

```
Power Setting GUID: 48e6b7a6-50f5-4782-a5d4-53bb8f07e226  (USB selective suspend)
Current AC Power Setting Index: 0x00000001
Current DC Power Setting Index: 0x00000001
```

For a USB-tethered network link this can cause brief device suspensions, which
surface as latency spikes. This is the single most defensible network tweak
available to you, and it costs nothing:

```powershell
# AC only; reversible with the same command using 1 instead of 0
powercfg /setacvalueindex SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 0
powercfg /setactive SCHEME_CURRENT
```

---

## 7. Network — what helps, what is myth

Your tether-beats-Wi-Fi observation is correct and well-founded. Most "gaming
network tweak" advice does not apply to you.

**Myths, for your case:**

* **Nagle / `TcpAckFrequency` / `TCPNoDelay`** — TCP-only. CODM's match traffic
  is UDP. These affect login and store HTTP at most. Skip them.
* **LSO / interrupt moderation / RSS** — the RNDIS adapter exposes exactly one
  tunable ("Network Address"). The knobs do not exist on this path.
* **`netsh winsock reset`** — a reboot and a wiped stack for a problem it does
  not address.
* **"Gaming VPN" accelerators** — only help if the node is good; otherwise they
  add a hop. You have none installed.

**Real, ranked:**

1. **Wired ethernet** — the only fix for the 103–860 ms jitter, which is
   carrier-side (phone radio + CGNAT). No local setting touches it.
2. **USB selective suspend off** (§6).
3. **DNS override at the adapter** — `1.1.1.1` / `8.8.8.8`, then
   `ipconfig /flushdns`. Never edit `androws.conf`; it is engine-wide and
   reverts on update.
4. **Keep the link clear** — no downloads, no syncing during matches.
5. **MMCSS throttling off** (§6).

**Honest framing:** your ping average is 576 ms with 700 ms of spread. That is a
mobile link. Tuning cannot make it good; it can only stop making it worse.

---

## 8. Scripts — what exists and what is worth writing

### Already in the repo (`scripts-ps/`)

| Script | Purpose | Safe? |
|---|---|---|
| `Backup-GameLoopSettings.ps1` | Export `HKCU\...\GameLoop` to `.reg` + readable `.txt` | Read-only |
| `Restore-GameLoopSettings.ps1` | Import a `.reg`, backing up current first | Reversible |
| `Set-GameLoopRender.ps1` | `RenderMode` / `RenderUserType` / `ShowFps` only | Yes, 3 values |
| `New-VTxRestorePoint.ps1` | System Restore point | Read-only |
| `Set-HypervisorOff.ps1` / `Set-HypervisorAuto.ps1` | VT-x experiment + revert | Reversible, **security cost** |
| `Monitor-Jitter.ps1` | Ping/jitter sampling over time | Read-only |
| `Get-CodmConnections.ps1` | Guest sockets via ADB | Read-only |
| `Force-KeymapLock.ps1` | Re-assert the read-only `smk.conf` lock | Yes |
| `Monitor-Connection.ps1` | Connection log | Read-only |

### Worth writing (not yet written)

1. **`Measure-CodmLoad.ps1`** — one command that captures the §1 table
   (host CPU per process, GPU, guest RSS/CPU, render buffer, vsync) into a
   timestamped CSV. This is what makes A/B testing real instead of vibes.
   *I effectively ran this by hand today; codifying it is the single most useful
   script for this project.*
2. **`Set-CodmClarity.ps1`** — backs up `Configs.db` via SQLite's online backup
   API, writes `local_user_config.clarity`, re-reads to verify, refuses if
   GameLoop is running. Must never copy the `.db` alone (WAL is 4 MB against a
   1.3 MB main file — a raw copy is torn).
3. **`Invoke-PlayMode.ps1` / `Exit-PlayMode.ps1`** — stop `WSearch`, drop
   non-essential background apps, restore afterwards. Reversible, no persistent
   config writes.
4. **`Test-VhdGrowth.ps1`** — report VHD high-water mark vs actual guest usage,
   so compaction is a decision rather than a guess.

### Rules any script in this repo should follow

* **Backup before write**, with a timestamped artefact.
* **Re-read and verify** after writing — a write that succeeded but did not
  stick is worse than a failure.
* **Refuse to run while GameLoop is running** if it touches `Configs.db`.
* **Never write to `offcial_*` rows**, identity blobs, or `named_filter` /
  `vattr_list`.
* **One concern per script**, with a matching revert.

---

## 9. Safety — the anti-cheat boundary

You named the right fear: **"abnormal data" bans.** Here is where the line
actually is.

### What CODM's protection is

`ACE-Trace.dll` and `TP3Helper.exe` on the host; a `Pandora` module (113 MB)
inside the guest. Anti-Cheat Expert watches, among other things: process
integrity, memory writes, loaded modules, and **device fingerprint consistency**.

### Three tiers

**Tier A — safe, invisible to the game.** The game cannot observe these:
clarity tier, window size, VM cores/RAM, host process priorities, Windows power
plan, DNS, USB suspend, background services, keymap XML in `Configs.db`,
`smk.conf`. *Nothing here changes what the game sees about itself.*

**Tier B — grey, changes the game's environment.** Disabling VBS (changes host
virtualisation, invisible to the guest), Defender exclusions, forcing a
different renderer (`RenderMode`). Low risk, but they alter how the guest runs.

**Tier C — never.** Anything that changes what the game believes it is running
on, or what it is running:

* Editing guest props (`ro.product.*`, `ro.hardware.gralloc`, GPU strings) to
  impersonate another device. **This is the "abnormal data" trigger.** An
  inconsistent fingerprint — SAMSUNG brand reporting an `i3-12100`, or a GPU
  string that changes between sessions — is exactly the pattern integrity checks
  look for.
* Patching `global-metadata.dat`, `.pak` bundles, or the APK.
* Any memory editing, injection, or overlay that draws into the game.
* Modifying `Pandora/` or `ACE-*` in any way.

**My earlier suggestion to "go after the Adreno spoof" was wrong for you.** It
would buy a graphics preset and risk the account. Withdrawn. The safe route to a
better-looking game is `clarity` (Tier A) and CODM's own in-game settings.

### If something goes wrong

1. Stop. Do not relaunch repeatedly — repeated failed integrity checks look worse
   than one.
2. Restore from the `.reg` / `Configs.db.bak-*` / `smk.conf.bak-*` artefacts.
3. `Set-HypervisorAuto.ps1` and reboot if you touched virtualisation.
4. If the account is flagged, contact support with the timeline; do not attempt
   further changes.

### The one rule that matters

**If a change alters what the game can observe about its own device, don't make
it.** Everything in Tier A is invisible by construction.

---

## 10. Changeable — back these up first

Exact keys and current values, so a restore is unambiguous.

```
HKCU\Software\Tencent\GameLoop\Settings\Common
  PerformanceCpuCoreNum           4
  PerformanceMemoryGb             6
  PerformanceMode                 0
  DisableFullscreenOptimization   0
  RenderMode                      0
  RenderUserType                  0

HKCU\Software\Tencent\GameLoop\Settings\GameLoop
  ShowFps                         0
  GameMode                        0
  AndroidSystemVolume             50
  RecordAudioSwitch               1
  KeyMapInputType                 1
  AndroidAdbMode                  0
  InstalledPkgAutoClearSwitch     1
```

```
%APPDATA%\Tencent\GameLoop\db\Configs.db          (+ -wal, -shm — all three)
%APPDATA%\Tencent\GameLoop\config\com.activision.callofduty.shooter\smk.conf
D:\Program Files\Tencent\GameLoopData\app\config\com.tencent.androws.conf
```

Backup command (the correct one, WAL-safe):

```powershell
# Do this with GameLoop CLOSED. Copying .db alone gives a torn database.
$src = "$env:APPDATA\Tencent\GameLoop\db"
$dst = "D:\GameLoopBackups\db-$(Get-Date -f yyyyMMdd-HHmmss)"
New-Item -ItemType Directory $dst -Force | Out-Null
Copy-Item "$src\Configs.db*" $dst
```

**Never** back up by copying `Configs.db` while GameLoop runs — the WAL was
4.1 MB against a 1.3 MB main file; you would capture a half-written state.

---

## 11. Things you did not ask about

Worth knowing, roughly by how much they could bite you.

1. **The VHD only grows.** `data.vhd` is dynamic at 15.6 GiB and never shrinks on
   its own. Every CODM patch you have ever installed is still costing disk.
   Compaction requires shutting down the emulator and is a real operation, not a
   toggle.
2. **ADB listens on `0.0.0.0:5555`.** Anyone on your LAN can reach the guest's
   debug bridge while the emulator runs. Fine at home, not on public Wi-Fi.
   `AndroidAdbMode=0` is the restricted setting; leave it.
3. **The `vfsdir` share exposes `C:\Users\SKULL` writable to the guest.** That is
   how the file manager works — it is by design, but it means anything running in
   the guest can read and write your whole user profile.
4. **`GameLoopService` is now StartMode Manual** (it was Automatic). The emulator
   will not auto-start; something has to launch it. Harmless, but it is a change
   from the documented state.
5. **A GameLoop update resets your keymap fix.** `smk.conf` ships writable with
   templates restored. Re-run the full chain after every update — the read-only
   lock is what survives, and only until the next update replaces the file.
6. **The build folder contains a 133 KB decoy `Image\data.vhd`.** The real disk is
   `GameLoop\Image\data.vhd`. Easy to mistake, dangerous to touch.
7. **Screenshots of the game are blocked** — the window carries `FLAG_SECURE`.
   `screencap` returns a 1.3 KB blank. Use the emulator's own recorder.
8. **`dumpsys gfxinfo` does not exist on this build.** Presented fps cannot be
   measured over ADB. `ShowFps=1` in the emulator is the only trustworthy source.
9. **The guest has 8 GB of swap, unused.** That is why CODM at 1.46 GB never
   pressures its own memory — the guest is not your memory problem; the host is.
10. **`low_system_memory_threshold_gb = 23`** makes the engine classify a 15.7 GB
    host as low-memory. Suspicious mismatch; untested.
11. **`softvideo = true`** decodes lobby and killcam video on the CPU. On a box
    where all four cores are in the VM, that is contention at the worst moment.
12. **Disk is healthy now** (D: 276 GB free) but `required_disk_space = 10 GB`;
    below that the engine refuses updates.

---

## 12. Recommended sequence

Ordered by (gain ÷ risk). Stop whenever it is good enough.

| Step | Action | Risk | Expected |
|---|---|---|---|
| 1 | Don't compile during matches | none | Immediate, real |
| 2 | `Stop-Service WSearch` while playing | none | ~9% CPU freed |
| 3 | USB selective suspend → disabled | none | Fewer latency spikes |
| 4 | DNS override at adapter + flush | none | Faster login/matchmaking |
| 5 | **A/B `clarity` 2 → 1**, measure both | none, revertible | Modest, real host-CPU gain |
| 6 | A/B 4 vCPU → 3 | none, registry only | Frees one physical core |
| 7 | **A/B VBS off** (§3) | **security trade-off** | Potentially large |
| 8 | VHD compaction | none, but slow | Disk only, no fps |

Steps 5–7 must each be measured with the same capture, one variable at a time,
GameLoop closed between runs. Otherwise you are collecting anecdotes.

**What not to do:** raise VM RAM, raise vCPU above 4, chase 240 fps, edit device
identity, run "debloat" scripts that disable services wholesale, or trust any
fps number that did not come from the in-emulator counter.

---

## 13. Rollback plan

| Change | Revert |
|---|---|
| Registry (`Settings\*`) | `Restore-GameLoopSettings.ps1 -Path backups\GameLoop-<stamp>.reg` |
| `Configs.db` | Close GameLoop, copy `Configs.db.bak-<stamp>` (+wal/shm) over |
| `smk.conf` | `smk.conf.bak-*`, then re-apply read-only |
| Hypervisor / VBS | `Set-HypervisorAuto.ps1` → reboot |
| `androws.conf` | Restore from backup; it is regenerated on update anyway |
| USB suspend | Same `powercfg` command with index `1` |
| Search service | `Start-Service WSearch` (or reboot) |
| Anything at all | `New-VTxRestorePoint.ps1` before starting |

The invariant: **every change in this document has a named artefact that undoes
it.** If a change does not, it does not belong in the list.

---

*Sources: live probes 2026-12-10 (`VBox.log`, `dumpsys SurfaceFlinger` /
`display` / `activity`, `/proc`, perf counters, `powercfg /q`, DeviceGuard WMI,
registry), plus `docs/17-live-map-2026-12-10.md` and `scripts-ps/`.
Sensitive identifiers omitted.*
