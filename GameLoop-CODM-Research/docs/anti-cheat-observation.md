# Anti-cheat observation — research plan and current findings

## Purpose

Understand, **passively**, what CODM's anti-cheat watches and where it sends data,
so that we can tell whether a flag is caused by something we control. This is
observation, not evasion. Nothing here disables, patches, hooks or spoofs
anything.

## The question in dispute

> "Abnormal bans seem report-related, and even clean PC players get them in MP."

Both parts deserve a careful answer.

**Reports and environment flags are separate mechanisms.** Player reports feed a
review process, generally associated with behaviour — chat, toxicity, suspected
cheating. They do not produce error 15035 at load-in.

**Error 15035 ("game data / environment is abnormal") is an automated client-side
environment scan.** Chinese-language sources — the most relevant, since TiMi
develops the game — are consistent about it:

* using an emulator other than Tencent's official one is the most commonly cited
  trigger, usually with short bans (~1 day);
* a documented case shows a **Samsung quick-reply popup** appearing over the game
  and an immediate 10-year ban — an overlay, not a report;
* clean accounts are flagged right after updates when the anti-cheat rescans;
* the usual suspects are overlays / "display over other apps", modified game
  files, hooking tools, root, cloned app instances, and sometimes VPN.

So "clean PC players get flagged in MP" is **not** evidence for reports. It is
evidence that an automated emulator-hostile scanner produces false positives,
and that MP runs stricter checks than other playlists. That is a more troubling
conclusion than "someone reported me", because there is no human decision to
appeal against.

**Evidence quality caveat:** these are community reports (Baidu Zhidao, TapTap,
Zhihu), not an official Activision specification. The pattern is consistent,
but the complete trigger list is not published.

## What is actually on this machine

| Component | Location | Role |
|---|---|---|
| `ACE-Trace.dll` | GameLoop build folder | host-side Anti-Cheat Expert module |
| `TP3Helper.exe` | GameLoop build folder | TenProtect helper |
| `Pandora/` | guest CODM data, 113 MB | in-guest anti-cheat module data |
| `TGPA/` | guest CODM data | Tencent performance analysis hooks |

`Pandora/` subfolders: `assets`, `cookies`, `logs`, `program`, `settings`, `temp`.
Of these, `program` was last modified during a game session (2026-12-10 21:23),
so it is the active one.

## Static inspection — result

Both host binaries were searched for embedded endpoints. The only URLs found
were DigiCert certificate / CRL / OCSP addresses:

```
http://cacerts.digicert.com/DigiCertAssuredIDRootCA.crt
http://crl3.digicert.com/...
http://ocsp.digicert.com
```

These are **code-signing metadata**, not anti-cheat infrastructure. The binaries
appear packed or encrypted, so static string analysis is a dead end here. Live
observation is where the useful information is.

## Observation method (script provided)

`scripts/Capture-AntiCheatObservation.ps1` takes N timestamped samples (default
12 × 5 s = 1 minute) and records:

1. **Guest sockets** — `/proc/net/tcp` and `/proc/net/tcp6`, converted from the
   kernel's little-endian hex to readable `ip:port`, deduplicated into
   `observations/connections-<stamp>.csv`.
2. **Pandora tree** — file names, sizes and mtimes, so we can see which files the
   anti-cheat writes during a session.
3. **CODM process state** — RSS and thread count from `/proc/<pid>/status`.

Everything goes to `observations/raw-<stamp>.txt` for offline study.

### Running it

Start CODM, then:

```powershell
cd "D:\CGRLabs\github access\GameloopTurner\GameLoop-CODM-Research\scripts"
.\Capture-AntiCheatObservation.ps1 -Samples 12 -IntervalSeconds 5
```

Use a throwaway account if you are doing anything beyond plain play. The script
itself only reads.

## Limits — be honest about these

* **No root in the guest** (`ro.secure=1`, no `su`): we cannot see what it reads
  inside `/data`, or observe it at syscall level.
* **TLS, likely certificate pinning**: we can see *which endpoints* are contacted
  and *when*, not *what is said*. Reading payloads would require installing a MITM
  certificate inside the guest — itself a modification, which defeats the point.
* **Correlation is not causation**: seeing a connection at load-in does not prove
  it caused a flag. We would need repeated observations across sessions.

## Boundaries

Will do: passive capture, endpoint mapping, file-change snapshots, offline
analysis of the collected evidence.

Will not do: patching the anti-cheat, bypassing detection, injecting into the
game, spoofing device identity, or modifying game assets. Those are the things
that actually produce environment flags, and helping with them would also make
the research meaningless.

## What would count as a finding

* A specific host process or file change that consistently precedes a flag.
* An endpoint contacted only during MP, or only after an update.
* A Pandora file that changes at exactly the moment of a scan.

Anything less is a list of endpoints, which is interesting but not conclusive.
