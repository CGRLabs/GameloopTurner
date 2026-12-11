# 00 — GameLoop + CODM master reference

**One document, everything known as of 2026-12-10.** Supersedes docs 01–09 and
consolidates docs 17 and 18. Where an older doc disagrees, this file wins.

**Machine:** i3-12100 (4C/8T) · 15.7 GB · RX 5700 XT 8 GB · Win 11 Pro 26100 ·
Dell E177FP 1280×1024 @ 60 Hz
**Software:** GameLoop 7.0.176.0 · engine 5.10.7000.128 · CODM 1.0.60 (17150)

---

# Part I — What exists

## 1. The five things that matter

1. **The panel is the ceiling.** Dell E177FP, 1280×1024, 60 Hz. The guest
   composites at 120 Hz. Nothing above 60 reaches your eyes.
2. **The GPU is spoofed.** CODM is told `Adreno 640`; it is really `AMD ANGLE
   2.1.23992` on an RX 5700 XT. The spoof picks the game's graphics preset.
3. **The VM runs on WHPX, not VT-x**, because VBS/HVCI owns the hypervisor. This
   is very likely the dominant cost.
4. **You render 7.8× the pixels you display** — 2560×1440 into a 916×515 window.
5. **Your internet is a tethered phone**, 103–860 ms with 700 ms of spread. That
   jitter, not the emulator, is most of your "lag".

Not on the list: GPU load (22–29%), guest RAM (1.8 GB used of 5.8 GB), and vCPU
count (the guest peaks at 3.56 of 4 cores in fights, so it cannot be reduced
either). **Adding or removing resources won't help; removing overhead will.**

## 2. Inventory

| Thing | Value |
|---|---|
| GameLoop build | `7.0.176.0` (ARP `7.0.19.05`) |
| Engine image | `5.10.7000.128` |
| Install root | `D:\Program Files\Tencent\GameLoop` — 19 GB |
| Data root | `D:\Program Files\Tencent\GameLoopData` — 6.8 GB |
| Live Android disk | `Image\data.vhd` — 15.6 GiB (dynamic) |
| Template images | `Image\5.10.7000.128\` — `system.vhd` 2.35 GB, `data.vhd` 100 MB |
| CODM | `com.activision.callofduty.shooter` 1.0.60, vc 17150, arm64 |
| CODM installer cache | `GameLoopData\app\*.apks` — 2.64 GB |
| Free space | D: 276 GB · C: 58 GB |

**Trap:** the build folder contains a 133 KB decoy `Image\data.vhd`. The real
disk is `GameLoop\Image\data.vhd`. Do not confuse them.

## 3. Process tree

```
GameLoopService   SYSTEM-owned, service "GameLoopServiceX", StartMode = Manual
 ├ GameLoop            UI shell (Qt5 + CEF), ~58 MB
 ├ GameLoopAssistant   overlay / toast host
 ├ GameLoopDldSvr      downloader (32 MB disk cache)
 └ GameLoopEmulator    VMM front end
      └ GLABoxHeadless  VirtualBox backend  ← the expensive one
           └ Android 13 guest → CODM
```

CODM has **no Windows process**. It exists only inside the guest. Anything you
do "to CODM" is (a) a host setting, (b) an ADB command, or (c) a write into the VHD.

`am start` / `monkey` **cannot** launch CODM. GameLoop hooks ActivityManager:

```
TencentMultiDisplay: syncApplicationDisplay: err not find display for com.activision...
ActivityManager: BLOCK com.activision.callofduty.shooter top-activity start
```

The host creates a dedicated virtual display only when you press **Play** in the
GameLoop UI. That gate is part of the anti-tamper design.

## 4. VM definition — `Image\androws.abox`

| Setting | Value | Note |
|---|---|---|
| CPU count | **4** | all 4 physical cores |
| RAM | **6144 MB** | guest sees 5.79 GB |
| Paravirt | KVM | |
| Display | **controller=None, VRAMSize=9** | no emulated framebuffer |
| NIC 0 | virtio + InternalNetwork/HostOnly/NAT | game traffic |
| NIC 1 | Am79C970A | legacy/mock |
| Audio | HDA → DirectSound | |
| Share `tapkdir` | `GameLoopData\app` writable | how APKs enter |
| Share `vfsdir` | **`C:\Users\SKULL` writable** | file manager — note the scope |

`Display controller = None` is the key detail: no virtual GPU. Pixels come from a
custom `AndrowsVideo` device and travel over a shared-memory ring the engine calls
**Wormhole** (`WormholeMapRegion` in `VBox.log`).

## 5. Render pipeline

```
CODM (Unity, IL2CPP, arm64 code)
 → Houdini: ARM → x86 instruction translation          ← layer 1
 → guest x86_64 on WHPX/NEM hypervisor                 ← layer 2
 → GLES 3.2 / Vulkan
 → guest gralloc (kona / adreno props)
 → AndrowsVideo ── Wormhole shared memory ──→ host
 → AMD ANGLE: GLES → D3D                               ← layer 3
 → RX 5700 XT → DWM → Dell E177FP @ 1280×1024 / 60 Hz
```

Guest reports (`dumpsys SurfaceFlinger`):

```
GLES: Qualcomm, Adreno (TM) 640, OpenGL ES 3.2 (AMD ANGLE 2.1.23992)
extensions: ANDROID_EMU_vulkan, ANDROID_EMU_GL_VENDOR_AMD, ANDROID_EMU_ANGLE
```

Identity faked, capability real. The parenthetical `AMD ANGLE` is itself a tell —
a real Adreno never says that.

## 6. Guest identity (the patchwork)

```
ro.product.brand          SAMSUNG
ro.product.manufacturer   Tencent
ro.product.model          ONE GameLoop
ro.product.device         caas_gameloop
ro.board.platform         celadon          (Intel Android-on-x86)
ro.hardware.gralloc       kona             ← Snapdragon 855 codename
ro.hardware.vulkan        adreno
ro.soc.manufacturer       Tencent
ro.soc.model              i3-12100         ← host CPU leaked
ro.build.fingerprint      gameloop/caas_gameloop/caas_gameloop:13/...user/release-keys
```

`kona` = SM8150 = Snapdragon 855 (2019 Galaxy S10 class). That is what CODM's
device table matches, so the game runs a mid-tier preset on strong hardware.

The identity is **internally inconsistent** — a SAMSUNG-branded device reporting
an i3-12100 SOC with a `caas_gameloop` fingerprint. That inconsistency is exactly
what device-integrity checks look for. See §24.

The props live in the guest system image inside `system.vhd`. There is **no
plaintext knob**: `deviceConfig.json` is empty defaults (`deviceName: ""`).

## 7. Display — four numbers, one reality

| Layer | Value |
|---|---|
| Physical base display | 320×480, density 240, modes 30–300 fps, `activeModeId=2` → **120 Hz** |
| Override (what apps see) | **1440×2560 @ 410 dpi** |
| **Actual CODM render buffer** | **2560×1440** (measured) |
| Host window | 916×515 |
| Host panel | 1280×1024 @ 60 Hz (5:4) |

Measured layer geometry:

```
Layer SurfaceView[...CODMainActivity](BLAST)
  geomBufferSize   = [0 0 2560 1440]
  geomLayerBounds  = [0 0 2560 1440]
VSYNC period       = 8333333 ns → 120 Hz
```

2560×1440 = 3.69 MP. Window = 0.47 MP. **~7.8× oversampling**, ~14.7 MB copied
per frame, ~1.8 GB/s at 120 fps, to feed a 60 Hz screen.

`clarity = 2` selects this. The tier→resolution table is inside `GameLoop.exe`;
tiers 1 and 3 must be **measured, not assumed**.

## 8. Storage

`data.vhd` is dynamic and **only grows**. It never shrinks when Android deletes
files — every CODM patch you have ever installed still costs disk. Compaction
requires a full emulator shutdown.

---

# Part II — CODM

## 9. Package facts

```
package    com.activision.callofduty.shooter
version    1.0.60  (versionCode 17150)
ABI        arm64 — on an x86_64 guest, translated by Houdini
engine     Unity + IL2CPP
installed  2026-12-09 00:59
```

**The ABI detail matters (verified 2026-12-11).** The guest reports
`ro.product.cpu.abi = x86_64` and ships `/system/bin/houdini{,64}` — Intel's
ARM-to-x86 binary translator. CODM's native libraries are arm64, so **every
ARM instruction in the game is translated at runtime**. Combined with WHPX
virtualisation and ANGLE's GLES translation, the CPU cost stack is
**three layers of translation**: Houdini (instructions) → WHPX (CPU
virtualisation) → ANGLE (graphics API). This is a better explanation for
"CPU-bound with idle GPU" than any single cause.

ADB works on `emulator-5554`, but the build is `ro.secure=1`, `ro.debuggable=0`,
`ro.build.type=user`, and there is **no `su`**. `/data/data` is closed.
`/sdcard` is readable.

## 10. Where CODM's files are

Under `/sdcard/Android/data/com.activision.callofduty.shooter/files/`:

| Path | Size | What | Readable |
|---|---|---|---|
| `PufferQts/` | **4.2 GB** | the game: 90 × `AssetBundle_N.pak` + `_Merge`, `Audio/`, `Videos/`, `QtcLocalFile.pak`, `puffer_res.eifs` | opaque bundles |
| `ExtractQts/` | 252 MB | hot-update payloads | yes |
| `Pandora/` | 113 MB | **anti-cheat** module data | yes |
| `il2cpp/` | 62 MB | `Metadata/global-metadata.dat` **64,039,632 B**, `Resources/`, `unity.ver` | yes — modding surface |
| `Config/` | 1.9 MB | **encrypted** HUD + joystick layouts | names only |
| `RecordFiles/` | 20 MB | in-game recordings | yes |
| `centauri/` | 3.6 MB | logs | yes |
| `TGPA/` | 32 KB | performance-analyzer hooks (empty) | yes |
| `HomeAvatarInfo/`, `ChatCache/`, `VoiceCache/`, `Cache/` | small | caches | yes |

`disable_smart.dat` is 4 bytes: `&31u`. Name suggests a "smart layout" opt-out,
but the value is not a plain boolean — do not assume `1`/`0` semantics.

## 11. The important negative result

CODM's own HUD and joystick files are **encrypted blobs despite `.json` names**:

```
Config/.W6JBf0B                     1,274,560 B
Config/GJmkJwm0gBq0fJ.rDfVJw               16 B
Config/joystick/JoySticksConfig_*.json     ciphertext
Config/hud/HUDLayoutConfig_*.json          ciphertext
```

Two profiles exist by user id × MP/BR/DMZ.

**Consequence: you cannot hand-edit the in-game touch layout on disk.** The
editable layout layer is GameLoop's, which sits outside the game and is plaintext
(§12). Anything claiming to "edit CODM HUD files" is patching the APK.

---

# Part III — The keymap layer

## 12. Structure

```
lastmodeid.unlogin.<pkg>                  → "13"
recentlyused_mode.<pkg>                   → {"13":<ts>,"2220":<ts>,"2221":<ts>}
keymap_mode.unlogin.<pkg>.13              → JSON: lastSolutionId + solutions{}
keymap_data.unlogin.<pkg>.13.<solId>      → XML blob (the layout)  ← editable
offcial_keymap_data2.<pkg>.<mode>.<sol>   → official, trigger-guarded
offcial_config2.<pkg>                     → Switch → TextureId jump dictionary
smk.conf (file) + androws.<pkg>.smk (row) → <Tex> templates for scene detection
```

## 13. Mode 13 and its six solutions

| Solution id | Name | Switch rules |
|---|---|---|
| `1796750563333` | Smart key layout (official) | — |
| `1796753779183` | venz keymap | — |
| `1796760886058` | mpkeymap | 0 |
| **`1796761089239`** | **brkeymap** ← active | **0** |
| `1796853237407` | brkeymapsquare | — |
| `1796854718412` | mpkeymapsquare | — |

`2220` / `2221` are empty shells with a joy-solution pointer only.

**Note the drift:** docs 01–09 say modes are 145 (MP), 146 (BR), 531686 (DMZ).
Live is **13 / 2220 / 2221** — the three-way split collapsed into one general
mode holding several solutions. The tuner already handles this
(`fixes.cpp`: "ship a single mode (13); the classic one uses 145").

## 14. XML blob format

```xml
<KeyMapSolution SolutionID='{"id":"1796761089239","type":0}'
                SolutionName="brkeymap" InputType="1" SilentUpdate="0">
  <KeyMapping ItemName="Space" Point_X="0.6" Point_Y="0.9"
              Description="Jump" KeyName="Custom" AsciiCode="-2"/>
  <KeyMappingEx ItemName="Arrow Key" Type="CrossKey"
                UP_AsciiCode="87" DOWN_AsciiCode="83"
                LEFT_AsciiCode="65" RIGHT_AsciiCode="68"
                MoveRange="57.97" Speed="100"/>
  <KeyMappingEx ItemName="Left Mouse Button" Type="LClick"
                LOCK_AsciiCode="17" AsciiCode="17"/>
  <KeyMappingEx ItemName="Ctrl" Type="RClick"
                Sensi_X="1.0" Sensi_Y="1.0" MouseResetTime="1000"/>
</KeyMapSolution>
```

* `Point_X` / `Point_Y` are **normalised 0–1**, so they survive resolution changes.
* `KeyMapping` = one touch point on one key.
* `KeyMappingEx` = a gesture: `CrossKey` (WASD stick), `LClick` (fire),
  `RClick` (ADS with sensitivity + recentre timer).
* `AsciiCode="-2"` means mouse button.

Active `brkeymap`: **31 mappings, 0 `SwitchOperation`** — already flat.

## 15. `smk.conf` — the scene detector

`%APPDATA%\Tencent\GameLoop\config\com.activision.callofduty.shooter\smk.conf`
— **32,035 B, mode `-r--r--r--`**.

189 `<Tex id=...>` templates, each an image fingerprint (`c1`, `c2` hashes +
crop) with a Chinese `comm=` label: 开关门 (door), 上车驾驶 (enter vehicle),
跳伞 (parachute), 疾跑 (sprint), and so on.

The four auto-switch trigger IDs **10004, 10046, 30004, 30046 are all absent**,
and the file cannot be rewritten. **The fix is intact.**

---

# Part IV — Control surfaces

## 16. Registry — `HKCU\Software\Tencent\GameLoop`

`Settings\Common`

| Key | Value |
|---|---|
| `PerformanceCpuCoreNum` | **4** |
| `PerformanceMemoryGb` | **6** |
| `PerformanceMode` | 0 |
| `DisableFullscreenOptimization` | 0 |
| `RenderMode` / `RenderUserType` | 0 / 0 |
| `OutputDeviceGuid` / `InputDeviceGuid` | empty |

`Settings\GameLoop`

| Key | Value |
|---|---|
| `ShowFps` | 0 |
| `GameMode` | 0 |
| `AndroidSystemVolume` | 50 |
| `RecordAudioSwitch` | **1** (mic into recordings) |
| `KeyMapInputType` | 1 |
| `AndroidAdbMode` | 0 |
| `InstalledPkgAutoClearSwitch` | 1 |
| `ScreenRecordFilePath` | `C:\Users\SKULL\Videos\GameLoop` |

`HKLM\SOFTWARE\WOW6432Node\Tencent\GameLoop`: `HyperVState=1`, `VtState=1`,
`VDIImageDiscType=1`.

## 17. `Configs.db` — `%APPDATA%\Tencent\GameLoop\db\`

SQLite in **WAL mode**. The `-wal` was 4.1 MB against a 1.3 MB main file.

| Table | Role |
|---|---|
| `configs` | `androws.<pkg>.<section>` rows |
| `key_map_configs_cache_official` | modes, solutions, blobs, `lastmodeid` |
| `key_map_aux_setting` | overlay opacity / visibility |
| `key_map_screenshot` | preview thumbnails |
| `global_config`, `migrate_status_tb` | housekeeping |

Three triggers guard `offcial_*` rows, raising
`'Resmi yapilandirma degerleri degistirilemez.'` on UPDATE/INSERT/DELETE.
Installed by the tuner, not by GameLoop.

Live CODM values:

```
local_user_config   clarity=2  frame_rate=120  aspect_ratio=5
                    landscape_render_wnd_size=[916,515]  monitor_size=[1280,976]
host_config         default_frame_rate=120  maximum_frame_rate=240  tp=true
                    is_use_automatic_resolution=1  auto_fullscreen=false
guest_config        softvideo=true  GPU_PSS=[ETC,ASTC]  multipane=false
scenes_config       {"scenes":[]}
```

`low_latency_mode` and `default_frame_gen_on` are **absent** — the newer build
drops the keys rather than setting them false.

## 18. Engine configs — `GameLoopData\app\config\`

`com.tencent.androws.conf` (11 KB, ~180 keys). Performance-relevant:

| Key | Value | Effect |
|---|---|---|
| `default_render_type` | 9 | renderer selection |
| `enable_vulkan_async` | True | async Vulkan submit |
| `enable_texturecompression` | True | |
| `forceOpenGL` | False | Vulkan allowed |
| `forcesoftvideo` / `softvideo` | True / True | **CPU** decode of flat video |
| `disable_fast_post_v3` | True | disables a fast present path |
| `disable_direct_sharegroup(_v3)` | True | |
| `sf_enable_vrr` | False | no variable refresh |
| `low_system_memory_threshold_gb` | **23** | 15.7 GB host → "low memory" |
| `low_discrete_vram_threshold_gb` | 4 | 8 GB GPU → fine |
| `required_disk_space` / `minimum_required_space` | 10 / 5 GB | |
| `dns` | `114.114.114.114`, `119.29.29.29` | **Chinese resolvers** |
| `named_filter`, `vattr_list` | populated | anti-detection — do not touch |
| `dpiPatch`, `isMockTelephony`, `isMockHardwareDeviceInfo` | True | spoofing |

`com.activision.callofduty.shooter.conf` forwards `softvideo`, `GPU_PSS`, `multipane`.

---

# Part V — Performance

## 19. Measured baseline (CODM in foreground, 2026-12-10)

| Metric | Value |
|---|---|
| Host CPU total | 53–75% of 8 threads (6 samples) |
| `GLABoxHeadless` | **42–47%** ≈ 3.4–3.8 threads |
| `GameLoopEmulator` | 1.7–3.9% |
| `dwm` | 0.6–3.0% |
| GPU 3D | **21.8–28.6%** |
| CODM | **164–356%** (1.6–3.6 of 4 vCPU; mean ≈ 227%) |
| CODM VmRSS | 1.83–1.93 GB |
| Guest RAM available | 3.6 GB of 5.79 GB |
| Guest swap | 8.0 GB allocated, **0 used** |
| Host memory | 4.3 GB free, 19.5 / 23.6 GB committed |
| Render buffer | **2560 × 1440** |
| Vsync | 8,333,333 ns → 120 Hz |

**Load is scene-dependent, not constant.** CODM ranged 164% in menus to 356%
in heavy match moments — i.e. from 41% to **89% of the 4 vCPU**. Single samples
are therefore meaningless for A/B work; take at least five per condition, or
hold the scene constant.

### The paradox

```
guest:  400% cpu,  peaks at 356%   ← near-saturated in fights, idle in menus
host:   53–75% total CPU           ← high throughout
```

The guest is not permanently starved, but it **does hit its ceiling during
fights**. That matters: it rules out *reducing* vCPU (a 3-vCPU config would be
overrun at 356%), and it means host-side overhead is stealing CPU exactly when
the guest needs it most.

### What the data rules out

* **Raising VM RAM** — the guest has 3.6 GB spare while playing.
* **Reducing vCPU to 3** — peaks need 3.56 cores. (This was my earlier
  suggestion; the data kills it.)
* **Raising vCPU above 4** — impossible, only 4 physical cores exist.
* **Lowering resolution for fps** — when the guest is CPU-bound, resolution cuts
  GPU cost (22–29%) that is not the limit. It reduces host overhead, not guest
  frame time.

What remains is the emulation tax itself: **§20, WHPX.**

## 20. Limiter #1 — WHPX instead of VT-x

`Image\Logs\VBox.log` at boot:

```
fHMForced=true - No raw-mode support in this build!
UseNEMInstead       <integer> = 0x0000000000000001 (1)
HM: Setting fHMEnabled to false because fUseNEMInstead is set.
NEM: info: Found optional import WinHvPlatform.dll!WHvSetVirtualProcessorState
```

VirtualBox **cannot take VT-x** because the Windows hypervisor owns it. It falls
back to **NEM** — the Windows Hypervisor Platform API. Every guest operation goes
through the Windows hypervisor instead of straight to the CPU.

Cause:

```
VirtualizationBasedSecurityStatus : 2      (running)
SecurityServicesRunning           : {2}    (HVCI / Memory Integrity)
SecurityServicesConfigured        : {2}
```

**This is very likely the dominant cost**, and it explains the paradox better than
anything else.

**Trade-off — read before touching.** Disabling VBS/HVCI would let GameLoop use
VT-x directly. Published figures for VirtualBox running under Hyper-V/NEM put the
cost at roughly **10–30%** (some sources 10–20%), with the largest penalty in
disk I/O and nested workloads — not a universal 2× slowdown. **"Dominant cost"
was my overstatement**; it is one of three translation layers. Memory Integrity
is real protection against kernel-level malware; WSL2, Docker, Windows Sandbox
and Hyper-V stop working until you revert; it needs two reboots. GameLoop's
registry says `HyperVState=1`, so test after changing and revert if the VM fails
to boot.

**Externally confirmed (2026-12-11):** VT-x/AMD-V registers have a single owner;
when Hyper-V claims them, VirtualBox 6.0+ silently falls back to NEM ("green
turtle") at the quoted penalty. WSL2, Docker Desktop, Virtual Machine Platform
and Windows Sandbox all activate the hypervisor implicitly — you never have to
enable Hyper-V yourself. Crucially, **Memory Integrity loads the hypervisor even
when the Hyper-V feature is unchecked**, which is exactly what happened here.
One source also notes that Windows Fast Startup can leave stale hypervisor state
across a shutdown; use Shift+Restart when toggling.

**Important correction (measured 2026-12-10):** `hypervisorlaunchtype` was
already **Off** on this machine, and the hypervisor was still running
(`HypervisorPresent=True`, VBS status 2). Turning off the Hyper-V *feature* — or
setting `bcdedit hypervisorlaunchtype off` — is **not sufficient while VBS is
enabled**, because VBS/HVCI starts the hypervisor for itself. The values that
actually matter are:

```
HKLM\SYSTEM\CurrentControlSet\Control\DeviceGuard
  EnableVirtualizationBasedSecurity = 1     ← set to 0
HKLM\SYSTEM\CurrentControlSet\Control\DeviceGuard\Scenarios\HypervisorEnforcedCodeIntegrity
  Enabled = 1                               ← set to 0
```

`Set-HypervisorOff.ps1` writes only the `bcdedit` value, so on a VBS-enabled
machine it is a **no-op for this purpose**. Use the Windows Security toggle
(Device security → Core isolation → Memory integrity → Off) or set both values
above, then reboot. Verify with `(Get-CimInstance Win32_ComputerSystem).HypervisorPresent`
— it must read `False`, and `VBox.log` must stop showing `UseNEMInstead`.

## 21. Limiter #2 — oversampling

| Target | Pixels | vs window | Copy @120 fps |
|---|---|---|---|
| 2560×1440 (now) | 3.69 MP | 7.8× | ~1.8 GB/s |
| 1920×1080 | 2.07 MP | 4.4× | ~1.0 GB/s |
| 1280×720 | 0.92 MP | 2.0× | ~0.44 GB/s |

Even 720p supersamples a 916×515 window. On a 17-inch 1280×1024 panel, **tier 1
will look essentially identical**.

Because the GPU is at 19.9%, most of this cost is copy/blit — host CPU, which is
exactly where you are constrained. Right place to win. Expect **modest real
gains**, not a transformation: the pixel-independent draw-call half of ANGLE's
work remains.

## 22. Limiter #3 — host contention

| Process | % of machine | Note |
|---|---|---|
| `searchindexer` | 9.4% | Windows Search |
| `msmpeng` | 5.0% | Defender real-time |
| `dwm` | 3.0% | compositor, unavoidable |
| your builds (`rustc`, `makensis`) | varies | was 30% at one point |

Search + Defender alone cost more than the emulator UI.

Mitigations: don't compile during matches (free); `Stop-Service WSearch` while
playing (free, reverts on reboot); Defender folder exclusion (security-relevant);
**don't add VM RAM** (host has 3.1 GB free — you'd cause paging, which is worse
than any fps gain).

## 23. Windows factors — complete

| Item | Current | Effect | Recommendation | Risk |
|---|---|---|---|---|
| **VBS / HVCI** | **Running** | Forces WHPX; biggest cost | Test off (§20) | **Security** |
| **USB selective suspend** | **Enabled (AC+DC)** | Micro-stalls on RNDIS | Disable on AC | None |
| Power plan | High performance | Already correct | Leave | — |
| Windows Search | Automatic, running | 9.4% during play | Stop while playing | None |
| Defender real-time | On | 5%; scans VHDs | Optional exclusion | Security |
| Game Mode | Not configured | Minor | Leave | — |
| HAGS | Not configured (off) | Little effect; GPU idle | Leave off | — |
| `DisableFullscreenOptimization` | 0 | Can add a frame in fullscreen | Try 1 only if laggy | Low |
| Pagefile | 8 GB, 450 MB used | Headroom exists | Leave | — |
| Committed memory | 22.5 / 23.6 GB | Tight; paging risk | Reduce background apps | None |
| MMCSS throttling | Default (10/ms) | Throttles packet processing | `NetworkThrottlingIndex=0xFFFFFFFF`, `SystemResponsiveness=0` | Low |
| DNS | Engine hardcodes Chinese resolvers | Slow from here | Override at adapter only | None |
| Default routes | 2 (tether 25, Wi-Fi 55) | Metrics break tie; no flapping | Disable Wi-Fi during play | None |
| Thermals | i3-12100 stock | Sustained 79% CPU | Monitor; tower cooler is the real fix | None |

USB selective suspend is currently **Enabled** on both AC and DC:

```powershell
powercfg /setacvalueindex SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 0
powercfg /setactive SCHEME_CURRENT
# revert: same command with 1
```

---

# Part VI — Network

## 24. What helps, what is myth

| Fact | Value |
|---|---|
| Egress | Ethernet 4, "Remote NDIS Internet Sharing", metric 25 |
| Gateway | `10.100.230.240` |
| Secondary | Wi-Fi 802.11n USB, 81 Mbps, metric 55 (unused) |
| Ping 1.1.1.1 | 103 / 765 / 860 ms — avg 576 |
| DNS | 526 ms via 8.8.8.8, 824 ms via router |
| ADB | `0.0.0.0:5555`, LAN-reachable while running |

**Myths for your case:** Nagle / `TcpAckFrequency` / `TCPNoDelay` are TCP-only —
CODM match traffic is UDP. LSO / interrupt moderation / RSS knobs don't exist on
RNDIS (one tunable: "Network Address"). `netsh winsock reset` is a reboot and a
wiped stack for a problem it doesn't address.

**Real, ranked:** wired ethernet (the only fix for carrier jitter) → USB
selective suspend off → DNS override at adapter + `ipconfig /flushdns` → keep the
link clear → MMCSS throttling off.

**Honest framing:** 576 ms average with 700 ms spread is a mobile link. Tuning
cannot make it good; it can only stop making it worse.

---

# Part VII — Safety

## 25. The anti-cheat boundary

Protection present: `ACE-Trace.dll` and `TP3Helper.exe` on the host, a `Pandora`
module (113 MB) in the guest. ACE watches process integrity, memory writes,
loaded modules, and **device environment consistency**.

**Correcting a premise (2026-12-11):** the "game data is abnormal" message
(error 15035) is an **automated anti-cheat environment flag**, not a report-driven
ban. It appears when the client scans the device at load-in and finds something
it does not trust. Sources consistently list modified game files, overlays /
"display over other apps", emulator detection, root, and third-party hooking
tools as triggers. Player reports *can* trigger a separate review, but that is a
different mechanism. So "abnormal bans only come from reports" is **not correct** —
it just means the practical risk is concentrated in a few specific things rather
than in everything.

Practical consequence for us: host-side registry, `Configs.db`, WHPX toggles and
keymap XML remain low-risk because the game never sees them. Repacked `.pak`
files, injected overlays and device-identity changes remain the real triggers.

### Three tiers

**Tier A — safe, invisible to the game.** The game cannot observe these:
clarity, window size, VM cores/RAM, host priorities, power plan, DNS, USB
suspend, background services, keymap XML, `smk.conf`.

**Tier B — grey, changes the environment.** Disabling VBS (invisible to the
guest), Defender exclusions, forcing a renderer. Low risk, alters how the guest runs.

**Tier C — never.** Anything that changes what the game believes it is running on,
or what it is running:

* Editing guest props (`ro.product.*`, `ro.hardware.gralloc`, GPU strings) to
  impersonate another device. **This is the "abnormal data" trigger.** An
  inconsistent fingerprint — SAMSUNG brand reporting an `i3-12100`, or a GPU
  string that changes between sessions — is precisely the pattern checks look for.
* Patching `global-metadata.dat`, `.pak` bundles, or the APK.
* Memory editing, injection, overlays that draw into the game.
* Modifying `Pandora/` or `ACE-*` in any way.

> **The one rule:** if a change alters what the game can observe about its own
> device, don't make it. Everything in Tier A is invisible by construction.

An earlier suggestion in this project to change the Adreno 640 spoof is
**withdrawn** — it buys a graphics preset and risks the account.

### If something goes wrong

1. Stop. Do not relaunch repeatedly — repeated failed checks look worse than one.
2. Restore from `.reg` / `Configs.db.bak-*` / `smk.conf.bak-*`.
3. `Set-HypervisorAuto.ps1` + reboot if virtualisation was touched.
4. If flagged, contact support with a timeline; make no further changes.

## 26. Changeable — back these up first

```
HKCU\Software\Tencent\GameLoop\Settings\Common
  PerformanceCpuCoreNum 4 · PerformanceMemoryGb 6 · PerformanceMode 0
  DisableFullscreenOptimization 0 · RenderMode 0 · RenderUserType 0

HKCU\Software\Tencent\GameLoop\Settings\GameLoop
  ShowFps 0 · GameMode 0 · AndroidSystemVolume 50 · RecordAudioSwitch 1
  KeyMapInputType 1 · AndroidAdbMode 0 · InstalledPkgAutoClearSwitch 1
```

```
%APPDATA%\Tencent\GameLoop\db\Configs.db  (+ -wal, -shm — all three)
%APPDATA%\Tencent\GameLoop\config\com.activision.callofduty.shooter\smk.conf
D:\Program Files\Tencent\GameLoopData\app\config\com.tencent.androws.conf
```

Correct backup (WAL-safe, **GameLoop closed**):

```powershell
$src = "$env:APPDATA\Tencent\GameLoop\db"
$dst = "D:\GameLoopBackups\db-$(Get-Date -f yyyyMMdd-HHmmss)"
New-Item -ItemType Directory $dst -Force | Out-Null
Copy-Item "$src\Configs.db*" $dst
```

**Never** copy `Configs.db` alone while GameLoop runs — the WAL was 4.1 MB against
a 1.3 MB main file; you'd capture a torn state.

## 27. Rollback

| Change | Revert |
|---|---|
| Registry | `Restore-GameLoopSettings.ps1 -Path backups\GameLoop-<stamp>.reg` |
| `Configs.db` | Close GameLoop, copy `Configs.db.bak-<stamp>` (+wal/shm) over |
| `smk.conf` | `smk.conf.bak-*`, re-apply read-only |
| Hypervisor / VBS | `Set-HypervisorAuto.ps1` → reboot |
| `androws.conf` | Restore from backup (regenerated on update anyway) |
| USB suspend | Same `powercfg` command with index `1` |
| Search service | `Start-Service WSearch` (or reboot) |
| Anything | `New-VTxRestorePoint.ps1` first |

Invariant: **every change has a named artefact that undoes it.** If it doesn't, it
doesn't belong in the list.

---

# Part VIII — Operating notes

## 28. Scripts

### In the repo (`scripts-ps/`)

| Script | Purpose | Safe |
|---|---|---|
| `Backup-GameLoopSettings.ps1` | Export GameLoop reg key | read-only |
| `Restore-GameLoopSettings.ps1` | Import `.reg`, backing up first | reversible |
| `Set-GameLoopRender.ps1` | `RenderMode`/`RenderUserType`/`ShowFps` only | yes |
| `New-VTxRestorePoint.ps1` | System Restore point | read-only |
| `Set-HypervisorOff/Auto.ps1` | VT-x experiment + revert | reversible, **security cost** |
| `Monitor-Jitter.ps1` | Ping/jitter sampling | read-only |
| `Get-CodmConnections.ps1` | Guest sockets via ADB | read-only |
| `Force-KeymapLock.ps1` | Re-assert `smk.conf` read-only | yes |
| `Monitor-Connection.ps1` | Connection log | read-only |

### Worth writing

1. **`Measure-CodmLoad.ps1`** — captures §19 into timestamped CSV. Makes A/B real.
2. **`Set-CodmClarity.ps1`** — backup via SQLite online backup API, write, verify,
   refuse if GameLoop is running.
3. **`Invoke-PlayMode.ps1` / `Exit-PlayMode.ps1`** — stop WSearch, drop
   background apps, restore after.
4. **`Test-VhdGrowth.ps1`** — high-water mark vs actual usage.

### Rules for any script

Backup before write · re-read and verify · refuse to run while GameLoop is running
if it touches `Configs.db` · never write `offcial_*`, identity blobs,
`named_filter`, `vattr_list` · one concern per script, with a matching revert.

## 29. Things you didn't ask about

1. **The VHD only grows** — 15.6 GiB, never shrinks; every past patch still costs disk.
2. **ADB listens on `0.0.0.0:5555`** — anyone on your LAN can reach the guest's
   debug bridge while it runs. Fine at home, not on public Wi-Fi.
3. **`vfsdir` exposes `C:\Users\SKULL` writable to the guest** — by design, but
   anything in the guest can read/write your whole profile.
4. **`GameLoopService` is now Manual** (was Automatic) — the emulator won't
   auto-start.
5. **A GameLoop update resets the keymap fix** — `smk.conf` ships writable with
   templates restored. Re-run the chain after every update.
6. **The build folder has a 133 KB decoy `Image\data.vhd`.**
7. **Screenshots are blocked** — `FLAG_SECURE`; `screencap` returns a 1.3 KB blank.
8. **`dumpsys gfxinfo` doesn't exist on this build** — presented fps cannot be
   measured over ADB. `ShowFps=1` is the only trustworthy source.
9. **The guest has 8 GB of swap, unused** — the guest is not your memory problem;
   the host is.
10. **`low_system_memory_threshold_gb = 23`** classifies a 15.7 GB host as
    low-memory. Suspicious mismatch, untested.
11. **`softvideo = true`** decodes lobby/killcam video on the CPU — contention at
    the worst moment on a fully-allocated 4-core box.
12. **Disk is healthy now** (276 GB) but `required_disk_space = 10 GB`.

## 30. Recommended sequence

| Step | Action | Risk | Expected |
|---|---|---|---|
| 1 | Don't compile during matches | none | Immediate, real |
| 2 | Pause Search indexing while playing | none | Small |
| 3 | USB selective suspend → disabled | none | Fewer latency spikes |
| 4 | DNS override at adapter + flush | none | Faster login/matchmaking |
| 5 | Test `softvideo` off (CPU video decode) | low | Fewer CPU spikes at killcams |
| 6 | **A/B VBS off** (§20) | **security trade-off** | Potentially large |
| 7 | VHD compaction | none, slow | Disk only |

**Ruled out by measurement** (do not spend time on these): raising VM RAM,
reducing vCPU to 3, raising vCPU above 4, lowering clarity for fps while the
guest is CPU-bound, and chasing 240 fps.

Steps 5–6: at least five samples per condition — CODM's own load swings from
164% to 356% depending on the scene, so a single reading proves nothing.

**Don't:** edit device identity, run wholesale "debloat" scripts, or trust an fps
number not from the in-emulator counter.

---

# Part IX — Drift and unknowns

## 31. What changed vs docs 01–09

| Item | Docs said | Live now |
|---|---|---|
| Build | 7.0.167.0 | **7.0.176.0** |
| Engine | 5.10.7000.123 | **5.10.7000.128** |
| Modes | 145 / 146 / 531686 | **13 / 2220 / 2221** |
| VM RAM | 10 GB | **6 GB** (tuner journal says 7) |
| VM cores | 4 | 4 |
| Service start | Automatic | **Manual** |
| Volume / mic | 80 / 0 | **50 / 1** |
| CODM | — | **1.0.60 (17150)** |
| `low_latency_mode`, `default_frame_gen_on` | present | **absent** |
| `D:\CODM-Assets`, `D:\CODVIDS` | keymaps, recordings | **gone**; only `D:\codmvids` (85 MB) |
| `ano_tmp\ob_x_ver_86.zip` | present | **absent** — only `config2.dat.*`, `cache_*.dat` |

**Unresolved drift:** the tuner journal records `cores 6, mem_gb 7` applied at
00:19; the registry says `4 / 6`. GameLoop reverted it or it was changed in the UI.
Treat the registry as truth, but resolve this before tuning — otherwise every
measurement is against a moving baseline.

## 32. What cannot be measured (yet)

* **Presented fps** — `gfxinfo` missing, `FLAG_SECURE` blocks capture. Proxy:
  `ShowFps=1` read visually, or OCR a host-side window capture (the counter is
  drawn by GameLoop on the host, not by the game — this is the viable path).
* **Clarity tiers 1 and 3** — the table lives in `GameLoop.exe`; measure, don't assume.
* **CODM's in-game graphics preset** — stored in encrypted config.
* **Guest `/data/data`** — no root (`ro.secure=1`, no `su`).

## 33. If this becomes a tool (v2 direction)

The current tuner applies fixes but never measures whether they worked. That is
the gap. The better shape is **diagnose → measure → recommend → apply → verify**:

* **Diagnose page** — six read-only checks: virtualisation mode (WHPX vs VT-x +
  why), render buffer vs window ratio, guest-idle vs host-load balance, memory
  commit vs limit, egress interface + jitter, top background consumers.
* **Verdict line** — "host-bound, not GPU-bound; oversampling 7.8×".
* **Ranked fixes** — each with expected effect, risk tier, revert command.
* **A/B harness** — capture, apply one change, capture, show delta.
* **Hard refusal** — no Tier C edits, with the reason shown.

Two cautions. **Measurement is the hard part**: without fps you need proxies, and
the honest ones are CPU/GPU/frame-time, not fps. **VBS is a decision, not a
feature** — a button that silently disables Memory Integrity is how tools earn a
reputation for breaking machines.

The measurement parts don't rot; the schema facts (mode 13, paths, triggers) will,
exactly as docs 01–09 rotted. That argues for centring the tool on runtime
measurement rather than stored knowledge.

---

*Sources: live probes 2026-12-10 — `VBox.log`, `androws.abox`, `dumpsys
package/display/SurfaceFlinger/activity`, `/proc`, `top`, perf counters,
`powercfg /q`, DeviceGuard WMI, registry, `Configs.db` (+wal), `smk.conf`,
`androws.conf`, ADB `/sdcard` tree. Sensitive identifiers (sdid, oaid, cert hash,
user ids) intentionally omitted.*

---

# Part X — External verification (2026-12-11)

Checked the load-bearing claims against outside sources. Local probes held up;
the corrections were in the *interpretation*, as follows.

| Claim | Verdict | Note |
|---|---|---|
| WHPX/NEM is slower than native VT-x | **Confirmed** | Published range 10–30%; I called it "dominant", which was too strong |
| Memory Integrity loads the hypervisor with Hyper-V unchecked | **Confirmed** | Exactly our situation; explains `HypervisorPresent=True` with `hypervisorlaunchtype Off` |
| WSL2 / Docker / Virtual Machine Platform silently enable the hypervisor | **Confirmed** | These were the likely original cause |
| GameLoop translates ARM code to x86 at runtime | **Confirmed** | Described explicitly in CODM-on-PC write-ups; our `houdini{,64}` + x86_64 guest agrees |
| Binary translation adds CPU cost / frame drops | **Confirmed** | Standard property of Houdini-class translators |
| `hypervisorlaunchtype off` alone would fix it | **Wrong — corrected** | VBS/HVCI must be disabled; the script was a no-op |
| `RenderMode` / `RenderUserType` manual override | **Not supported** | Guides warn it can destabilise shaders; left at Auto |
| `low_latency_mode` in GameLoop | **No external evidence found** | Keep it, but treat as an experiment only — it may be ignored by this build |
| "Abnormal data" bans come from reports | **Wrong — corrected** | It is an automated environment flag (error 15035), not a report-driven review |
| 120 fps on a 60 Hz panel reduces input lag | **Partly supported** | Higher render fps lets the compositor pick a fresher frame; it cannot add displayed frames. The user's own experience agrees |

**Fast Startup note:** Windows hybrid shutdown can leave hypervisor state stale.
Use Shift+Restart (full restart) when toggling VBS/HVCI, not a normal shutdown.

Sources consulted: VirtualBox/Hyper-V conflict guides (errorcodereference.com,
softguides.blog, astutepicks.com), Windows VBS/Core Isolation guidance, Android
ARM-to-x86 translation references (androidmobiles.org), CODM-on-PC technical
retrospective (steammoz.com), and CODM error 15035 / anti-cheat explanations
(hypackell.com, gameslearningsociety.org). These are secondary sources; the
local measurements in Parts I–IX are primary and remain the authority for this
machine.
