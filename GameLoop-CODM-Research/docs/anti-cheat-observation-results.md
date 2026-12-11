# Anti-cheat observation — results (2026-12-11)

Passive capture with CODM running (pid 1541). Nothing was modified, injected,
hooked or disabled. All commands were read-only file and socket listings.

## What was measured

| Observation | Result |
|---|---|
| Pandora files at t0 | **78** regular files |
| Pandora files at t0+20s | **78** |
| Pandora file diff over 20 s | **empty** — no file added, removed or touched |
| Guest sockets at t0 / t0+20s | 13 / 13 |
| Socket diff over 20 s | **empty** |
| CODM process | VmRSS ~1.87–1.92 GB, 194 threads, stable |
| Game session state | active gameplay during capture |

Pandora's newest files are `program/android_tierrebate.assetbundle` and its
`_lua64` pair, dated **2026-12-10 21:23** — from the previous session, not this
one. `logs/`, `settings/` and `cookies/` are all empty.

## What that means — and what it doesn't

**It does mean:** during 20 seconds of ordinary play, the in-guest anti-cheat
module did not write to any file it exposes under `/sdcard`, and did not open or
close any new guest-visible socket. There is no observable "scan event" on that
timescale, at least not one that leaves an artefact we can see.

**It does not mean:** nothing was checked. The actual checks and any reporting
happen inside `/data/data` (inaccessible — no root), over TLS, or in memory.
Absence of visible writes is not evidence of absence of inspection.

## Host-side endpoints (captured separately, same session)

Connections owned by `GameLoopEmulator` while in game:

| Destination | Port | Likely role |
|---|---|---|
| `142.251.x`, `172.217.x`, `64.233.x` | 443, 5228 | Google services / push / telemetry |
| `49.51.65.219`, `49.51.67.28`, `49.51.190.228` | 443, 5692 | Tencent Cloud — game / matchmaking |
| `43.130.19.227`, `43.130.54.208` | 65010, 65050 | unattributed, Tencent-range |
| `43.174.144.124`, `13.33.243.90`, `65.8.202.19` | 443 | CloudFront / CDN |

**We cannot separate game traffic from anti-cheat traffic here.** All of it is
TLS, and there is no distinct endpoint that identifies itself as ACE or
TenProtect. Claiming otherwise would be guesswork.

## Tooling note — be aware

`Capture-AntiCheatObservation.ps1` as written is **not reliable**. Repeated ADB
calls from PowerShell mangled the guest command strings (`ls -lR` arguments were
split and `/proc` got listed instead), and one run failed with a path-length
error. The evidence above was captured with direct Bash ADB calls instead, which
were stable.

The script is kept for reference but the raw files it produced were corrupted
and have been removed. If this research is continued, rewrite the capture as a
small Bash script, not PowerShell — or reduce it to the two exact commands that
worked:

```bash
adb -s emulator-5554 shell "ls -lR <pandora>" | grep '^-rw' | sort
adb -s emulator-5554 shell "cat /proc/net/tcp /proc/net/tcp6"
```

## Bottom line

We learned what we could passively observe, and it is genuinely **not much**:
stable files, stable sockets, no visible event. The interesting part of the
anti-cheat is behind TLS and inside an unreadable directory. Continuing further
would require either rooting the guest or intercepting TLS — both of which are
modifications, and both of which would invalidate the "passive" guarantee that
makes this research safe. I stopped there.

The earlier conclusion still stands: error 15035 is an automated environment
flag, not a report-driven ban, and the practical triggers are overlays, modified
game files, and device identity — not host-side registry or database changes.
