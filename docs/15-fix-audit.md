# 15 — Fix audit: what the tool claims vs what holds (2026-12)

> **Update (same day): the registry was consolidated to 4 fixes.**
> `AutoSwitch` (the hero chain), `Latency`, `NoFrameGen`, `Priority`.
> Pin / FlatDmz / FlatBr / Blind / Scrub / Quarantine / Unquarantine /
> HostsBlock / HostsUnblock were folded into the single auto-switch chain (or
> dropped as redundant), and the chain now derives its jump-trigger Tex ids from
> GameLoop's own jump table instead of a hardcoded list. A Hub→current keymap
> converter was added as `--convert-keymap <hub.txt> <template.txt> <out.txt>`.
> The table below is the audit that led to that decision and is kept as history.

Companion to `14-current-keymap-system.md`. Each fix in the registry
(`fixes::registry()`) with what it really does and how it behaves on the newer
mode-13 keymap generation we investigated live.

## The 13 fixes before consolidation

| Fix | Claim | Reality / verdict |
|---|---|---|
| **FullChain** (hero) | pin + flatten + blind + scrub + quarantine in one transaction | The intent is right and the chain is reversible. On the new generation the engine re-points mode state at launch, so the pin/jump layer is not durable; the flatten writes, official-row guard triggers and the read-only `smk.conf` lock are the parts that held in testing. |
| **Pin** | active solution -> a 0-rule layout, `lastmodeid` -> that mode | Validated on the old generation. On the new one the engine creates its own solutions and re-points `lastSolutionId`; generalized to the active mode, but not provably sticky. |
| **FlatDmz** | flatten mode 531686 / solution 1063553 | Not applicable on installs without that mode. Currently throws "official source not found"; should report not-applicable. |
| **FlatBr** | flatten mode 146 / solution 146 | Same as FlatDmz. |
| **Blind** | remove Tex 10004/10046/30004/30046 from DB mirror + `smk.conf` | Incomplete for the new generation: the BR jump templates observed live were 10012/10020/10022/10046. The list should be derived from the engine's own jump table (`offcial_config2`), not hardcoded. |
| **Scrub** | `recentlyused_mode` -> `{"145": 0}` | Cosmetic; the engine refills it. Should keep the active mode instead of hardcoded 145. |
| **Quarantine** | move `ano_tmp` pack aside, set `smk.conf` read-only | The durable kill-switch. The read-only lock is what actually blocks runtime template restore. |
| **Unquarantine** | move the pack back, clear the lock | Correct undo path. |
| **HostsBlock** | `0.0.0.0 pckeymap.yyb.qq.com` in hosts | Experimental and mostly redundant (its own docs say so); the host may not be referenced by newer builds. Keep as opt-in. |
| **HostsUnblock** | remove the tuner's hosts line | Correct undo path. |
| **Latency** | `low_latency_mode = true` | That key can be ABSENT on newer builds; writing it creates it. Should detect absence and report "not supported". |
| **NoFrameGen** | `default_frame_gen_on = false` | Same absence problem as Latency. |
| **Priority** | set live process priorities | Real and useful. The Beta process list predates the newer images (`GLABox*`, `AceKeeper*`); merge them now that the Hub variant is gone. |

## Supporting surfaces

- **Dashboard** — live read-only status. Now carries the full card set
  (status, allocation, keymap, CODM settings, drive, service, preflight) plus a
  summary strip and a two-column layout.
- **Performance** — VM cores/RAM sliders, clarity tier, low-latency/frame-gen.
  Registry writes are real; DB flags are engine-owned while the game runs.
- **VM & Priority** — live process table and priority plan.
- **Network & Servers** — ADB guest connection capture, role labels, ping,
  DNS flush/override, Wi-Fi warning.
- **Backups / Backup Bundle** — timestamped DB + `smk.conf` backups; `.gltbak`
  full snapshots with SHA-256 integrity.
- **Logs / About / report** — scrubbed log ring and diagnostic export.
- **Drift monitor** — active-mode flatness, lock state, perf flags; pointer
  noise deliberately excluded.
- **Install preflight** — schema/columns/version gate. Version validation now
  compares the HKCU app build (not the HKLM installer version).
- **Self-update, i18n, CLI (`--diagnose`, bundles)**.

## What would make the claims honest on the new generation

1. Derive jump-trigger Tex ids from `offcial_config2` at runtime.
2. Treat absent modes/keys as "not applicable" instead of failing or creating.
3. Merge the newer process images into the Beta priority plan.
4. Keep the read-only `smk.conf` lock as the headline durable fix, and say so.
