# GameLoop / CODM — Problems Discovered & Solutions

**Machine:** Windows 11, GameLoop 7.0.176.0, CEF/Chromium 144, CODM `com.activision.callofduty.shooter` v1.0.60 (17150)
**Log period:** 2026-12-11 → 2026-12-27
**Network:** Phone USB tether (Remote NDIS, Ethernet 3) and phone Wi-Fi hotspot; both observed failing identically.

---

## 1. Keymap sidebar / GameLoop store blank — `ERR_TIMED_OUT` — SOLVED

**Problem:** Opening the keymap switch in the emulator showed a blank page, then `This site can't be reached - yybsidebar.gameloop.com - ERR_TIMED_OUT`. The GameLoop store UI also never loaded and fell back to `offline-page/error_page.html` every launch.

**Discovery (not guess):**
- `GameLoopEmulator.log` shows `CommonWebWindow::onResourceLoadError ... error_code: -7 ... ERR_TIMED_OUT` for `https://yybsidebar.gameloop.com/...` repeatedly.
- `curl`, headless Chrome, and PowerShell all reach `yybsidebar.gameloop.com:443` fine (10/10 TCP connects, HTTP 200).
- hosts file clean; no WinINET/WinHTTP proxy; Windows Firewall default outbound allow; CEF cache cleared; full CEF profile renamed — none fixed it.
- `GameLoopEmulator`'s own Qt network stack successfully reaches Tencent keymap APIs (`http_code: 200`) while its embedded CEF fails.
- **Root cause:** `C:\ProgramData\Locktime\NetLimiter\5\nl_settings.xml` contains an **active bandwidth limit rule of 200 bytes/s on `cefrendererprocess.exe`**, created **2026-12-12 19:00** — exactly when the problems started. CEF inside GameLoop is the `cefrendererprocess.exe` process; at 200 B/s Chromium gives up after ~30 s with `ERR_TIMED_OUT`.
- Other NetLimiter limits existed but were on unrelated apps (Windows Update 1 B/s, svchost 500 B/s, etc.) and were deliberately left alone.

**Solution:** `Desktop\Uncap-CefRenderer.ps1` — stops `nlsvc`, edits `nl_settings.xml` to disable only the `cefrendererprocess.exe` limit rule, restarts the service, verifies. Backed up `nl_settings.xml.bak-<timestamp>`.

**Status:** Fixed. Keymap switch works again. All other NetLimiter rules remain intact.

---

## 2. Activision / Call of Duty account login hangs — NOT SOLVED (server/carrier side)

**Problem:** Wrong Activision password → instant error. Correct password → hangs until verification expires, never passes.

**Discovery:**
- From host: `support.activision.com` → HTTP 200 in 0.6 s; `profile.activision.com` → 307 in 0.4 s; but `www.activision.com`, `www.callofduty.com`, `my.callofduty.com`, `activision.com`, `callofduty.com` → **timeout on both 80 and 443**, 3/3 retries, ~8 s each.
- `sso.activision.com`, `login.activision.com`, `account.activision.com`, `id.activision.com` → **no DNS record at all**.
- Same IP (`184.29.82.5`) answers instantly for `support.activision.com` but drops `www.callofduty.com` — impossible for a local PC setting to do per-hostname.
- Reproduced identically on **both** USB tether and Wi-Fi hotspot.

**Interpretation:** The login flow authenticates (hence wrong-password errors instantly), then redirects to a hostname/IP that is unreachable from your network, so it waits until session/verification expiry.

**Status:** Not fixable from this PC. Workarounds: VPN, retry later, or complete the account link from a browser/network where `www.callofduty.com` loads.

---

## 3. Facebook login inside CODM — "check your connection" — NOT SOLVED (carrier blocking tethered traffic)

**Problem:** CODM connects to its own game servers fine, but Facebook login says check your connection.

**Discovery:**
- Host PC reaches Facebook hosts: `graph.facebook.com` HTTP 400, `connect.facebook.net` 302, `facebook.com` 301 — real server responses.
- Android guest (ADB): **100% packet loss** to `31.13.69.1` (graph.facebook.com) and `157.240.196.35` (facebook.com). `google.com` pings fine (~64 ms).
- Static DNS (`1.1.1.1`, `8.8.8.8`) set on the tether adapter — resolved names but Facebook IPs still unreachable from guest.
- **Conclusion:** phone/carrier blocks Facebook traffic specifically on tethered clients. The host can reach Facebook directly, but traffic passing through the phone's hotspot/tether into the guest is dropped for Facebook IPs.

**Status:** Not fixable locally. Workarounds: PC VPN before launching GameLoop (tunnels guest traffic too), or use Activision/guest login instead of Facebook inside CODM.

---

## 4. CODM crashes on start — ART odex corruption — SOLVED

**Problem:** CODM would not launch; GameLoop logged `OnVmAppFail : com.activision.callofduty.shooter`.

**Discovery (guest logcat):**
- `Loading .../base.odex non-executable as it requires an image which we failed to load`
- Every split APK: `odex_location=error status=io-error-no-oat filter=run-from-apk`
- CODM process never appears in `ps`; ConnectivityService releases its network binders (binderDied) because the app died.

**Root cause:** GameLoop's Android VM suspend/resume corrupted the pre-compiled ART bytecode (odex images) inside the guest. Network was never the problem — the guest had full internet (ping 8.8.8.8 at ~40 ms, DNS validated).

**Solution:** `adb -s emulator-5554 shell pm clear com.activision.callofduty.shooter` — wipes app-private data, forces ART to recompile clean odex on next start. App remains installed; account progress is server-linked.

**Caution:** `/data/data/com.activision.callofduty.shooter/` settings/cache are gone; `/sdcard/Android/data/...` assets are untouched by `pm clear`. Relaunch via GameLoop Play button; first start may be slow while ART rebuilds.

---

## 5. Random disconnects under load on phone tether — IDENTIFIED, not fully fixable

**Problem:** Net works, then after a few tabs/taps it disconnects completely until toggling phone data or reconnecting Wi-Fi.

**Discovery:**
- Host adapter `Ethernet 3` shows **no RX/TX errors or discards**; link stays `Up`.
- USB selective suspend already disabled (AC = 0x0, DC = 0x0).
- Static DNS `1.1.1.1` / `8.8.8.8` set on `Ethernet 3` (removed dependence on phone's `10.100.230.240`).
- 3 MB HTTPS download completes at ~480 KB/s — path is healthy when stable.
- Drops happen under **concurrent** load (several tabs/taps at once), not single downloads.

**Interpretation:** Phone's USB tethering stack or carrier throttles/drops tethered traffic under concurrent connection load. Phone limitation, not PC config.

**Mitigations (nothing deleted):**
- Stay on USB tether (better than Wi-Fi hotspot).
- Turn phone **Wi-Fi off** while on USB tether (both radios active worsens drops).
- Load one thing at a time; avoid opening many tabs simultaneously.
- When dropped: toggle **Airplane Mode on the phone 5 s**, then back on — faster than full data reset.

---

## 6. TCP / MMCSS "optimizer" tweaks reverted — SOLVED

**Discovery:** Non-default values were present (origin unknown, likely from an earlier optimizer script):
- Registry: `TcpTimedWaitDelay=30`, `StrictTimeWaitSeqCheck=1`, `PortTrackerEnabledMode=2`
- `netsh`: `Initial RTO=1000`, `Max SYN Retransmissions=4`, `Fast Open=enabled`
- MMCSS: `NetworkThrottlingIndex=0xFFFFFFFF`, `SystemResponsiveness=0`

**Solution:** `Desktop\Revert-TcpAndMmcss.ps1` — restored Windows defaults:
- Removed the three `Tcpip\Parameters` overrides
- `Initial RTO=3000`, `Max SYN Retransmissions=2`, `Fast Open=disabled`
- `NetworkThrottlingIndex=10`, `SystemResponsiveness=20`
- Backed up to `%LOCALAPPDATA%\GameLoopTuner\net-revert-backup-*.json`

---

## 7. WinRust / Rust shell uninstalled — SOLVED

**Discovery:** WinRust 0.8.1 installed with:
- `\rtaskmgr` scheduled task (runs `rtaskmgr-win32.exe` elevated, no triggers)
- `HKLM\SOFTWARE\WinRust` + Photo Viewer registration
- `HKCU\SOFTWARE\rs-shell` with `ReplaceExplorer=1`
- `rust-explorer` running as shell instead of `explorer.exe`
- Folders: `C:\Program Files\WinRust`, `winrust-files`, `rtaskmgr`, `rust-explorer`, `%LOCALAPPDATA%\WinRust`, `ProgramData\WinRust`, `winrust-debloat`, `winrust-purge`

**Solution:** `Desktop\Uninstall-WinRust.ps1` — restored Windows Explorer first, stopped helpers, ran vendor `rollback --yes`, unregistered `\rtaskmgr`, removed registry entries, quarantined folders to `Desktop\winrust-quarantine-<timestamp>`. Backups in `%LOCALAPPDATA%\GameLoopTuner\winrust-uninstall-backups\<timestamp>/`.

**Shell usage measured** (`Desktop\Measure-ShellUsage.ps1`, JSON in `Desktop\shell-stats/`):
- Rust shell stack: ~44 MB RAM, ~0.5% CPU at idle
- Windows Explorer stack: ~160-190 MB explorer.exe + ~200 MB shell hosts

---

## 8. GameLoop CEF cannot load any remote page — INVESTIGATED, unresolved

**Problem:** Even after fixing the NetLimiter cap, CEF inside GameLoop fails to load remote pages (`webclient.gameloop.com`, `theve.beacon.qq.com`, etc.) with `ERR_TIMED_OUT` / `error_code: -3/-7`, falling back to `offline-page/error_page.html`. The main GameLoop window itself shows this offline page.

**Discovery:**
- curl/Chrome reach those pages fine from the same machine.
- Fresh CEF profile (renamed `%APPDATA%\Tencent\GameLoop\cef`) did not fix it.
- No proxy, no firewall block, clean hosts.
- GameLoop runs with a higher token; its exact CEF launch command line was dumped but showed no proxy flags.
- Suspected: CEF's own network stack/WSS proxy inside GameLoop (`wss_proxy` logs seen), but not confirmed.

**Status:** Unresolved. Workaround: use the keymap switch scripts + restart GameLoop (or just CODM via Play) instead of the in-emulator sidebar.

---

## Scripts on Desktop

| Script | Purpose |
|---|---|
| `Uncap-CefRenderer.ps1` | Remove only the CEF bandwidth cap in NetLimiter |
| `Switch-Keymap-BR.ps1` / `Switch-Keymap-MP.ps1` | Switch keymap in `Configs.db` (needs restart) |
| `Revert-TcpAndMmcss.ps1` | Restore Windows TCP/MMCSS defaults |
| `Uninstall-WinRust.ps1` | Full WinRust / Rust shell uninstall |
| `Measure-ShellUsage.ps1` | CPU/RAM/GPU snapshot of shell |
| `Shell-Toggle.ps1` | Switch between Rust shell and Explorer |
| `Clear-GameLoopCefCache.ps1` | Clear CEF caches (GameLoop closed) |

---

## Files in repo

`docs/GameLoop-Connectivity-Findings.md` — this document, mirrored from Desktop.
