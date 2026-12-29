# Self-elevating: no #Requires, so a plain double-click (or the .bat wrapper)
# can request UAC itself. -Verify and -DryRun never elevate.
<#
.SYNOPSIS
  Stops GameLoop from switching your keyboard layout by itself mid-game.

.DESCRIPTION
  GameLoop runs live scene detection while the game is open: it matches Tex
  image templates from smk.conf against the screen and flips the active keymap
  mode (Multiplayer / Battle Royale / DMZ, or modes 13 / 2220 / 2221 on newer
  builds) when it recognises a lobby or a skill-select box. Your layout then
  changes under your fingers.

  This script applies the same chain as the GameLoop Tuner's recommended
  "Fix Auto-Switching" (native/src/core/fixes.cpp, disable_auto_switch) --
  the version verified in a live session:

    1. FLATTEN   Strip every <SwitchOperation> smart rule from every user
                 layout of the ACTIVE mode (mode discovered from lastmodeid,
                 never hardcoded). Official blobs are never written.
    2. PIN       Point the active mode at a flat layout (lastSolutionId) and
                 set lastmodeid -- any in-memory engine flip lands on fixed
                 keys that cannot change.
    3. LEGACY    On classic builds only: if the official DMZ (531686) /
                 Battle Royale (146) source blobs exist, register flat
                 0-rule user destinations for them and scrub recentlyused.
                 Skipped automatically when those rows are absent.
    4. BLIND     Read the jump-trigger Tex ids from GameLoop's OWN jump table
                 (offcial_config2.<pkg>, including the suffixed keys newer
                 builds use: offcial_config2.<pkg>.<ver>.policy1.<hash>),
                 keep only triggers whose ModeID is NOT the active mode, and
                 remove those <Tex> templates (10000+N and 30000+N series)
                 from the DB mirror (configs androws.<pkg>.smk) AND from the
                 smk.conf FILE. The file is the operative source. If a build
                 has no ModeID jumps, falls back to the known 10004/10046
                 (+30004/30046 twins).
    5. LOCK + QUARANTINE  Move the engine's local template pack (ano_tmp:
                 ob_*.zip, config2.dat.*, cache_crc.dat, cache_md5.dat) into
                 ano_tmp_quarantine, then mark smk.conf READ-ONLY. The lock
                 is the durable kill-switch: the runtime template restore
                 cannot overwrite a read-only file, even though the engine
                 regenerates the pack.

  Discovery is portable -- no usernames, drive letters, versions or mode ids
  are hardcoded:
    * Configs.db / smk.conf from the Roaming AppData known folder (override
      with -DbPath / -SmkPath on exotic layouts).
    * Install root from the GameLoopService image path, the ProgramFiles
      environment variables, a scan of every fixed drive (Tencent\GameLoop,
      GameLoop and bare layouts), then the HKLM registry as a last resort.
    * Newest Application\<version> directory by NUMERIC component compare
      (lexical sorting puts 10.0.0.0 before 7.0.167.0).
    * Active mode, layouts, solution ids and jump Tex ids all read live
      from Configs.db at run time.

  Safety:
    * GameLoop is closed first (it would otherwise overwrite edits on exit);
      the script refuses to write while it is still running.
    * The DB write is ONE transaction preceded by a backup taken with
      VACUUM INTO (a consistent snapshot, WAL-safe -- copying the raw file
      while the WAL is live would tear). Any error rolls the whole batch
      back. smk.conf is backed up before it is touched.
    * After writing, state is re-read fresh and verified. Exit code 1 means
      the verify did not pass -- the script says so out loud.
    * Idempotent: re-running on a fixed install changes nothing and still
      re-asserts the read-only lock. Safe to re-run after GameLoop updates.
    * -Revert restores the timestamped DB + smk.conf backups taken by this
      script, moves the quarantined pack back, and clears the lock.

  sqlite3.exe: used from PATH / common tool locations if present; otherwise
  the official SQLite tools are downloaded ONCE into %TEMP%\glt-sqlite-tools
  and SHA-256-verified against the pinned digest below before anything runs.
  Pass -SqlitePath to use your own copy (offline machines).

.PARAMETER Package
  Android package whose keymaps are fixed. Default: the CODM package the
  tuner targets. Override for a different GameLoop game/profile.

.PARAMETER DbPath
  Explicit Configs.db path. Default: <RoamingAppData>\Tencent\GameLoop\db\Configs.db

.PARAMETER SmkPath
  Explicit smk.conf path. Default: <Configs.db root>\config\<Package>\smk.conf

.PARAMETER InstallRoot
  Explicit GameLoop install root. Default: discovered (see DESCRIPTION).

.PARAMETER SqlitePath
  Explicit sqlite3.exe. Default: discovered / downloaded (verified).

.PARAMETER DryRun
  Report exactly what would change. Writes nothing, closes nothing,
  elevates nothing.

.PARAMETER Verify
  Read-only: report whether the fix is in place (pinned flat layout, active
  mode flat, jump templates gone from smk.conf, file locked read-only).
  Exit 0 = solved, 1 = not fully locked. Writes nothing to GameLoop.

.PARAMETER Revert
  Undo: close GameLoop, restore the newest .bak-fixkeyboard-* backups,
  move the quarantine back, clear the smk.conf lock.

.PARAMETER KeepGameLoopOpen
  Do not close GameLoop. If it is running the script aborts with exit 3
  instead of writing under a live engine.

.PARAMETER PauseAtEnd
  Wait for Enter before closing (used by the .bat double-click wrapper).

.EXAMPLE
  .\Fix-KeyboardAutoSwitch.ps1
.EXAMPLE
  .\Fix-KeyboardAutoSwitch.ps1 -DryRun
.EXAMPLE
  .\Fix-KeyboardAutoSwitch.ps1 -Verify
.EXAMPLE
  .\Fix-KeyboardAutoSwitch.ps1 -Revert
.EXAMPLE
  Fix-KeyboardAutoSwitch.bat
#>
[CmdletBinding()]
param(
    [string]$Package = 'com.activision.callofduty.shooter',
    [string]$DbPath,
    [string]$SmkPath,
    [string]$InstallRoot,
    [string]$SqlitePath,
    [switch]$DryRun,
    [switch]$Verify,
    [switch]$Revert,
    [switch]$KeepGameLoopOpen,
    [switch]$PauseAtEnd,
    [switch]$Elevated
)

$ErrorActionPreference = 'Stop'

# Exit codes: 0 ok (verified) - 1 failed / verify mismatch - 2 bad usage or
# GameLoop not found - 3 GameLoop still running, refused to write.
$script:TranscriptPath = $null
function Finish([int]$code) {
    if ($script:TranscriptPath) {
        try { Stop-Transcript | Out-Null } catch { }
        $script:TranscriptPath = $null
    }
    if ($PauseAtEnd -and -not $Verify) {
        Write-Host ''
        Read-Host 'Finished. Press Enter to close'
    }
    exit $code
}

function Write-Step($msg) { Write-Host "== $msg" -ForegroundColor Cyan }
function Write-Info($msg) { Write-Host "   $msg" }
function Write-Warn($msg) { Write-Host "!! $msg" -ForegroundColor Yellow }
function Write-Err($msg)  { Write-Host "XX $msg" -ForegroundColor Red }

function Test-Admin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    $pr = New-Object Security.Principal.WindowsPrincipal($id)
    return $pr.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

# Re-launch elevated when needed: the user only has to accept the UAC prompt.
# -Verify / -DryRun are read-only and never elevate.
if (-not $Verify -and -not $DryRun -and -not (Test-Admin)) {
    if ($Elevated) {
        Write-Err 'Still not elevated after the UAC relaunch - refusing to loop. Re-run from an elevated prompt.'
        Finish 2
    }
    $argv = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-Elevated')
    if ($Package)          { $argv += @('-Package', "`"$Package`"") }
    if ($DbPath)           { $argv += @('-DbPath', "`"$DbPath`"") }
    if ($SmkPath)          { $argv += @('-SmkPath', "`"$SmkPath`"") }
    if ($InstallRoot)      { $argv += @('-InstallRoot', "`"$InstallRoot`"") }
    if ($SqlitePath)       { $argv += @('-SqlitePath', "`"$SqlitePath`"") }
    if ($Revert)           { $argv += '-Revert' }
    if ($KeepGameLoopOpen) { $argv += '-KeepGameLoopOpen' }
    if ($PauseAtEnd)       { $argv += '-PauseAtEnd' }
    Write-Info 'Requesting administrator rights (UAC prompt) - GameLoop close + install-dir writes need them...'
    try {
        $child = Start-Process powershell -Verb RunAs -ArgumentList $argv -Wait -PassThru
        $log = Get-ChildItem (Join-Path $env:TEMP 'glt-fixkeyboard-*.log') -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime | Select-Object -Last 1
        if ($log) {
            Write-Info "Elevated run log: $($log.FullName)"
            Write-Host '--- tail of elevated run ---' -ForegroundColor DarkGray
            Get-Content $log.FullName -Tail 20 | ForEach-Object { Write-Host $_ }
            Write-Host '----------------------------' -ForegroundColor DarkGray
        }
        Finish $child.ExitCode
    } catch {
        Write-Err "Elevation failed: $_"
        Finish 2
    }
}

# Apply/Revert runs (the elevated child in the double-click flow) leave a
# transcript in %TEMP% so a failed run is diagnosable after its window closes.
# Read-only modes (-Verify / -DryRun) write nothing, not even a log.
if (-not $Verify -and -not $DryRun) {
    try {
        $script:TranscriptPath = Join-Path $env:TEMP ('glt-fixkeyboard-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
        Start-Transcript -LiteralPath $script:TranscriptPath -Force | Out-Null
    } catch {
        $script:TranscriptPath = $null
    }
}

# ── Small helpers ─────────────────────────────────────────────────────────────

function Join-P([string[]]$parts) {
    $out = ''
    foreach ($p in $parts) {
        if (-not $p) { continue }
        if (-not $out) { $out = $p }
        else { $out = $out.TrimEnd('\') + '\' + $p.TrimStart('\') }
    }
    return $out
}

function Escape-Sql([string]$s) { return $s.Replace("'", "''") }

function Test-SafeId([string]$s) {
    # Mode / solution ids, package fragments interpolated into SQL keys.
    return ($s -match '^[A-Za-z0-9._-]+$')
}

function ConvertFrom-HexStr([string]$hex) {
    if (-not $hex) { return '' }
    $bytes = New-Object byte[] ($hex.Length / 2)
    for ($i = 0; $i -lt $bytes.Length; $i++) {
        $bytes[$i] = [Convert]::ToByte($hex.Substring($i * 2, 2), 16)
    }
    return [Text.Encoding]::UTF8.GetString($bytes)
}

function ConvertTo-HexStr([string]$text) {
    return ([BitConverter]::ToString([Text.Encoding]::UTF8.GetBytes($text)) -replace '-', '')
}

function Count-Substring([string]$hay, [string]$needle) {
    if (-not $hay -or -not $needle) { return 0 }
    $n = 0; $pos = 0
    while ($true) {
        $hit = $hay.IndexOf($needle, $pos, [StringComparison]::Ordinal)
        if ($hit -lt 0) { break }
        $n++; $pos = $hit + $needle.Length
    }
    return $n
}

function New-UniqueBackupPath([string]$forPath, [string]$stamp) {
    $dir = Split-Path -Parent $forPath
    $leaf = Split-Path -Leaf $forPath
    $cand = Join-Path $dir ($leaf + '.bak-fixkeyboard-' + $stamp)
    $n = 2
    while (Test-Path $cand) {
        $cand = Join-Path $dir ($leaf + '.bak-fixkeyboard-' + $stamp + '-' + $n)
        $n++
    }
    return $cand
}

# Mirrors the native strip_switch_operations scanner (keymaps.cpp): honours
# quoted attributes, removes self-closing and paired forms, and never touches
# the similarly named <SwitchOperations> element.
function Remove-SwitchOperations([string]$xml) {
    $sb = [Text.StringBuilder]::new()
    $i = 0
    while ($i -lt $xml.Length) {
        $hit = $xml.IndexOf('<SwitchOperation', $i, [StringComparison]::Ordinal)
        if ($hit -lt 0) { [void]$sb.Append($xml.Substring($i)); break }
        [void]$sb.Append($xml.Substring($i, $hit - $i))

        $after = $hit + '<SwitchOperation'.Length
        if ($after -lt $xml.Length -and ([char]::IsLetterOrDigit($xml[$after]) -or $xml[$after] -eq '_')) {
            [void]$sb.Append('<SwitchOperation'); $i = $after; continue
        }

        $inQuote = $false; $q = [char]0; $end = -1
        for ($j = $hit; $j -lt $xml.Length; $j++) {
            $ch = $xml[$j]
            if ($inQuote) { if ($ch -eq $q) { $inQuote = $false }; continue }
            if ($ch -eq '"' -or $ch -eq "'") { $inQuote = $true; $q = $ch; continue }
            if ($ch -eq '>') { $end = $j; break }
        }
        if ($end -lt 0) { [void]$sb.Append($xml.Substring($hit)); break }

        $tag = $xml.Substring($hit, $end - $hit + 1)
        if ($tag.TrimEnd('>').TrimEnd().EndsWith('/')) { $i = $end + 1; continue }

        $close = $xml.IndexOf('</SwitchOperation>', $end, [StringComparison]::Ordinal)
        if ($close -lt 0) { [void]$sb.Append($xml.Substring($hit)); break }
        $i = $close + '</SwitchOperation>'.Length
    }
    return $sb.ToString()
}

# Removes ONE <Tex id="N" .../> element. Digit-boundary checked, so blinding
# 10004 can never eat a prefix of 100046. Returns $null when absent.
function Remove-TexOnce([string]$text, [int]$texId) {
    $needle = '<Tex id="' + $texId + '"'
    $pos = 0
    while ($true) {
        $hit = $text.IndexOf($needle, $pos, [StringComparison]::Ordinal)
        if ($hit -lt 0) { return $null }
        $after = $hit + $needle.Length
        $boundary = ($after -ge $text.Length) -or (-not [char]::IsDigit($text[$after]))

        $inQuote = $false; $q = [char]0; $end = -1
        for ($j = $hit; $j -lt $text.Length; $j++) {
            $ch = $text[$j]
            if ($inQuote) { if ($ch -eq $q) { $inQuote = $false }; continue }
            if ($ch -eq '"' -or $ch -eq "'") { $inQuote = $true; $q = $ch; continue }
            if ($ch -eq '>') { $end = $j; break }
        }
        if ($end -lt 0) { return $null }
        if ($boundary) { return $text.Remove($hit, $end - $hit + 1) }
        $pos = $end + 1
    }
}

# The native blind removes the first occurrence per id; this script removes
# every occurrence (a duplicated template would otherwise stay live).
function Remove-TexAll([string]$text, [int]$texId, [ref]$removedCount) {
    $removedCount.Value = 0
    while ($true) {
        $next = Remove-TexOnce $text $texId
        if ($null -eq $next) { return $text }
        $text = $next
        $removedCount.Value++
    }
}

function Get-TexIdsInText([string]$text) {
    $ids = @()
    foreach ($m in [regex]::Matches($text, '<Tex id="(\d+)"')) { $ids += [int]$m.Groups[1].Value }
    return ,@($ids | Sort-Object -Unique)
}

function Xml-Escape([string]$s) {
    return $s.Replace('&', '&amp;').Replace('<', '&lt;').Replace('>', '&gt;').Replace('"', '&quot;').Replace("'", '&apos;')
}

# ── sqlite3.exe discovery ─────────────────────────────────────────────────────
# Pinned official tools (3.50.4). The SHA-256 was taken from the file served
# by sqlite.org at pin time; a mismatch aborts instead of executing whatever
# arrived.
$script:SqlitePinnedUrl  = 'https://www.sqlite.org/2025/sqlite-tools-win-x64-3500400.zip'
$script:SqlitePinnedSha  = '8CE18347EA86A1CE65F33B533D2F144D8D1237140529FBF818574CA11FA13AD5'
$script:SqlitePinnedSize = 6430656

function Find-Sqlite {
    if ($SqlitePath) {
        if (Test-Path $SqlitePath) { return $SqlitePath }
        throw "sqlite3 not found at -SqlitePath: $SqlitePath"
    }
    $cmd = Get-Command sqlite3 -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $cands = @()
    if ($env:LOCALAPPDATA) { $cands += (Join-P @($env:LOCALAPPDATA, 'Android\Sdk\platform-tools\sqlite3.exe')) }
    if ($env:ProgramFiles) { $cands += (Join-P @($env:ProgramFiles, 'Git\usr\bin\sqlite3.exe')) }
    $cands += 'C:\platform-tools\sqlite3.exe'
    foreach ($c in $cands) { if ($c -and (Test-Path $c)) { return $c } }

    $tools = Join-Path $env:TEMP 'glt-sqlite-tools'
    $cached = Get-ChildItem $tools -Recurse -Filter sqlite3.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($cached) { return $cached.FullName }

    Write-Warn 'sqlite3.exe not found - downloading the official SQLite tools (SHA-256 verified)...'
    $zip = Join-Path $env:TEMP 'glt-sqlite-tools.zip'
    $oldProgress = $ProgressPreference
    $ProgressPreference = 'SilentlyContinue'
    try {
        Invoke-WebRequest $script:SqlitePinnedUrl -OutFile $zip -UseBasicParsing -TimeoutSec 120
    } finally {
        $ProgressPreference = $oldProgress
    }
    $item = Get-Item $zip
    $hash = (Get-FileHash $zip -Algorithm SHA256).Hash
    if ($item.Length -ne $script:SqlitePinnedSize -or $hash -ne $script:SqlitePinnedSha) {
        Remove-Item $zip -Force -ErrorAction SilentlyContinue
        throw "SQLite tools download failed verification (size $($item.Length), SHA-256 $hash). Refusing to run it; pass -SqlitePath with a trusted sqlite3.exe."
    }
    Expand-Archive $zip -DestinationPath $tools -Force
    $exe = Get-ChildItem $tools -Recurse -Filter sqlite3.exe | Select-Object -First 1
    if (-not $exe) { throw 'sqlite3.exe could not be obtained from the verified download.' }
    return $exe.FullName
}

# ── Path discovery (no hardcoded user / drive / version) ──────────────────────

function Get-RoamingAppData {
    $known = [Environment]::GetFolderPath([Environment+SpecialFolder]::ApplicationData)
    if ($known) { return $known }
    return $env:APPDATA
}

function Test-InstallRootShape([string]$root) {
    return ($root -and (Test-Path $root -PathType Container) -and
            (Test-Path (Join-Path $root 'Application') -PathType Container))
}

function Get-RegistryInstallRoot {
    $names = @('InstallPath', 'InstallDir', 'Path')
    $hives = @(
        [Microsoft.Win32.Registry]::LocalMachine,
        [Microsoft.Win32.Registry]::CurrentUser
    )
    $subs = @('SOFTWARE\Tencent\GameLoop', 'SOFTWARE\WOW6432Node\Tencent\GameLoop')
    foreach ($hive in $hives) {
        foreach ($sub in $subs) {
            try {
                $k = $hive.OpenSubKey($sub)
                if (-not $k) { continue }
                foreach ($n in $names) {
                    $v = $k.GetValue($n)
                    if ($v -and (Test-InstallRootShape ([string]$v))) { $k.Close(); return [string]$v }
                }
                $k.Close()
            } catch { }
        }
    }
    return $null
}

function Find-InstallRoot {
    if ($InstallRoot) {
        if (Test-InstallRootShape $InstallRoot) { return [pscustomobject]@{ Path = $InstallRoot; Source = '-InstallRoot' } }
        throw "Install root passed via -InstallRoot has no Application subfolder: $InstallRoot"
    }

    # 1. The running service's own image path -- the most authoritative source.
    try {
        $svc = Get-CimInstance Win32_Service -Filter "Name='GameLoopService'" -ErrorAction Stop
        if ($svc -and $svc.PathName) {
            $exePath = $svc.PathName.Trim().Trim('"')
            if ($exePath -match '^(.+?\.exe)') { $exePath = $Matches[1] }
            $exeDir = Split-Path -Parent $exePath                     # <root>\Application\<ver>
            $root = Split-Path -Parent (Split-Path -Parent $exeDir)   # <root>
            if (Test-InstallRootShape $root) {
                return [pscustomobject]@{ Path = $root; Source = 'GameLoopService image path' }
            }
        }
    } catch { }

    # 2. ProgramFiles family, both Tencent and bare layouts.
    foreach ($var in @('ProgramFiles', 'ProgramFiles(x86)', 'ProgramW6432')) {
        $base = [Environment]::GetEnvironmentVariable($var)
        if (-not $base) { continue }
        foreach ($tail in @('Tencent\GameLoop', 'GameLoop')) {
            $c = Join-P @($base, $tail)
            if (Test-InstallRootShape $c) {
                return [pscustomobject]@{ Path = $c; Source = "$var scan" }
            }
        }
    }

    # 3. Every fixed drive, both layouts (native preference order, bare added).
    foreach ($drive in [IO.DriveInfo]::GetDrives()) {
        if ($drive.DriveType -ne [IO.DriveType]::Fixed) { continue }
        foreach ($rel in @('Program Files\Tencent\GameLoop', 'Tencent\GameLoop', 'Program Files\GameLoop', 'GameLoop')) {
            $c = Join-P @($drive.RootDirectory.FullName, $rel)
            if (Test-InstallRootShape $c) {
                return [pscustomobject]@{ Path = $c; Source = 'fixed-drive scan' }
            }
        }
    }

    # 4. Registry (last resort: a stale entry must not shadow a live install).
    $reg = Get-RegistryInstallRoot
    if ($reg) { return [pscustomobject]@{ Path = $reg; Source = 'registry' } }
    return $null
}

function Compare-VersionPart([string]$a, [string]$b) {
    # Numeric component-wise compare: 10.0.0.0 must beat 7.0.167.0.
    $pa = @($a -split '\.' | ForEach-Object { [int]$_ })
    $pb = @($b -split '\.' | ForEach-Object { [int]$_ })
    $len = [Math]::Max($pa.Count, $pb.Count)
    for ($i = 0; $i -lt $len; $i++) {
        $va = 0; $vb = 0
        if ($i -lt $pa.Count) { $va = $pa[$i] }
        if ($i -lt $pb.Count) { $vb = $pb[$i] }
        if ($va -lt $vb) { return -1 }
        if ($va -gt $vb) { return 1 }
    }
    return 0
}

function Get-AppVersionDir([string]$root) {
    if (-not $root) { return $null }
    $appDir = Join-Path $root 'Application'
    if (-not (Test-Path $appDir -PathType Container)) { return $null }
    $best = $null
    foreach ($d in Get-ChildItem $appDir -Directory -ErrorAction SilentlyContinue) {
        if ($d.Name -notmatch '^\d+(\.\d+)+$') { continue }
        if (-not $best) { $best = $d; continue }
        if ((Compare-VersionPart $d.Name $best.Name) -gt 0) { $best = $d }
    }
    if ($best) { return $best.FullName }
    return $null
}

function Resolve-Paths {
    $roaming = Get-RoamingAppData
    $db = $DbPath
    if (-not $db) {
        $db = Join-P @($roaming, 'Tencent\GameLoop\db\Configs.db')
    }
    if (-not (Test-Path $db -PathType Leaf)) {
        throw "Configs.db not found: $db`nLaunch GameLoop once for this account first, or pass -DbPath."
    }
    $smk = $SmkPath
    if (-not $smk) {
        $glRoot = Split-Path -Parent (Split-Path -Parent $db)
        $smk = Join-P @($glRoot, 'config', $Package, 'smk.conf')
    }
    return [pscustomobject]@{ Db = $db; Smk = $smk }
}

# ── Process handling (mirrors the native close ladder's kill list) ────────────

$script:KillOrder = @(
    'gameloopvm.exe', 'gameloopemulator.exe', 'gameloopassistant.exe',
    'gameloopassistanttoast.exe', 'gameloopdldsvr.exe', 'gameloopvfs.exe',
    'gameloopupdate.exe', 'gameloopinstaller.exe', 'cefrendererprocess.exe',
    'gameloop.exe', 'gameloplauncher.exe', 'appmarket.exe',
    'androidprocess.exe', 'aow_exe.exe', 'qmemsimulatorservice.exe',
    'txgameassistant.exe', 'tsettingcenter.exe', 'sysrestart.exe'
)

function Get-GameLoopProcesses {
    $known = @('cefrendererprocess', 'appmarket', 'androidprocess', 'aow_exe',
               'qmemsimulatorservice', 'sysrestart', 'txgameassistant', 'tsettingcenter')
    $out = @()
    foreach ($p in Get-Process -ErrorAction SilentlyContinue) {
        $n = $p.ProcessName.ToLowerInvariant()
        if ($n -match 'tuner' -or $n -match 'glt') { continue }
        if ($n -eq 'gameloopservice') { continue }   # service is never killed here
        if (($n.StartsWith('gameloop')) -or ($known -contains $n)) { $out += $p }
    }
    return ,$out
}

function Close-GameLoop {
    # taskkill reports "process not found" on stderr for every name that is
    # not running (the normal case); under $ErrorActionPreference='Stop' a
    # redirected native stderr becomes a TERMINATING NativeCommandError in
    # Windows PowerShell 5.1, which would abort the close on the first miss.
    $ErrorActionPreference = 'Continue'
    $live = Get-GameLoopProcesses
    if ($live.Count -eq 0) { Write-Info 'GameLoop already closed'; return $true }
    Write-Step "Closing GameLoop ($($live.Count) process(es)) - if you are in a match, it will be closed"
    for ($round = 1; $round -le 3; $round++) {
        foreach ($name in $script:KillOrder) {
            & taskkill.exe /F /T /IM $name 2>$null | Out-Null
        }
        foreach ($p in (Get-GameLoopProcesses)) {
            try { Stop-Process -Id $p.Id -Force -ErrorAction Stop } catch { }
        }
        $deadline = (Get-Date).AddSeconds(5)
        while ((Get-Date) -lt $deadline) {
            if ((Get-GameLoopProcesses).Count -eq 0) { break }
            Start-Sleep -Milliseconds 500
        }
        if ((Get-GameLoopProcesses).Count -eq 0) { return $true }
        Write-Warn "close round $round left $((Get-GameLoopProcesses).Count) process(es) - retrying"
    }
    return $false
}

# ── Configs.db access via sqlite3.exe ─────────────────────────────────────────

$script:Sqlite = $null
$script:Db = $null

function Invoke-SqliteRows([string]$sql) {
    # Same NativeCommandError trap as Close-GameLoop: a failing sqlite3 must
    # reach the $LASTEXITCODE check below, not throw past the retry logic.
    $ErrorActionPreference = 'Continue'
    $lastErr = $null
    for ($try = 1; $try -le 3; $try++) {
        $out = & $script:Sqlite -batch -list -noheader $script:Db $sql 2>&1
        if ($LASTEXITCODE -eq 0) {
            return ,@($out | Where-Object { $_ -ne $null } | ForEach-Object { [string]$_ })
        }
        $lastErr = ($out -join ' ')
        if ($lastErr -notmatch 'locked') { break }
        Start-Sleep -Milliseconds 600
    }
    throw "sqlite3 failed: $lastErr`n  SQL: $sql"
}

function Invoke-SqliteScalar([string]$sql) {
    $rows = Invoke-SqliteRows $sql
    if ($rows.Count -eq 0) { return $null }
    return [string]$rows[0]
}

# Reads one cache value as text. Missing row -> $null; NULL value -> '~NULL~'
# is normalised to $null too (callers treat both as "no source row").
function Get-CacheValue([string]$key) {
    $hex = Invoke-SqliteScalar ("SELECT coalesce(hex(value0),'~NULL~') FROM key_map_configs_cache_official WHERE key='" + (Escape-Sql $key) + "';")
    if ($null -eq $hex -or $hex -eq '~NULL~') { return $null }
    return (ConvertFrom-HexStr $hex)
}

function Get-ConfigValue([string]$key) {
    $hex = Invoke-SqliteScalar ("SELECT coalesce(hex(value),'~NULL~') FROM configs WHERE key='" + (Escape-Sql $key) + "';")
    if ($null -eq $hex -or $hex -eq '~NULL~') { return $null }
    return (ConvertFrom-HexStr $hex)
}

function Get-TableColumns([string]$table) {
    $rows = Invoke-SqliteRows ("PRAGMA table_info($table);")
    $cols = @()
    foreach ($r in $rows) {
        $parts = $r -split '\|'
        if ($parts.Count -ge 2) { $cols += $parts[1] }
    }
    return ,$cols
}

function Test-Preflight {
    # Loud FAIL instead of a quiet no-op when a GameLoop update changed the
    # schema this fix was reverse-engineered against (mirrors preflight.cpp).
    $fail = $false
    foreach ($t in @('key_map_configs_cache_official', 'configs')) {
        $exists = Invoke-SqliteScalar ("SELECT 1 FROM sqlite_master WHERE type='table' AND name='$t';")
        if ($exists -ne '1') {
            Write-Err "preflight FAIL: expected table '$t' is missing - the GameLoop schema changed; nothing was written."
            $fail = $true
        }
    }
    if (-not $fail) {
        $needCache = Get-TableColumns 'key_map_configs_cache_official'
        if (-not ($needCache -contains 'key') -or -not ($needCache -contains 'value0') -or -not ($needCache -contains 'value1')) {
            Write-Err 'preflight FAIL: key_map_configs_cache_official no longer has (key, value0, value1) - nothing was written.'
            $fail = $true
        }
        $needCfg = Get-TableColumns 'configs'
        if (-not ($needCfg -contains 'key') -or -not ($needCfg -contains 'value')) {
            Write-Err 'preflight FAIL: configs no longer has (key, value) - nothing was written.'
            $fail = $true
        }
    }
    return -not $fail
}

# Jump-trigger Tex ids from the engine's own jump table. Newer builds suffix
# the key (offcial_config2.<pkg>.<ver>.policy1.<hash>), so every matching row
# is read and unioned -- the exact-key read the old script did returns
# nothing there and silently falls back to stale ids. Keeps only triggers
# whose ModeID differs from the active mode; TextureId N maps to Tex
# 10000+N (primary) and 30000+N (twin series), as in keymaps.cpp.
function Get-JumpTexIds([string]$activeMode) {
    $prefix = "offcial_config2.$Package"
    $rows = Invoke-SqliteRows ('SELECT key||''|''||coalesce(hex(value1),'''') FROM key_map_configs_cache_official WHERE key LIKE ''' + (Escape-Sql $prefix) + '%'';')
    $ids = @()
    $foundRow = $false
    foreach ($r in $rows) {
        $sep = $r.IndexOf('|')
        if ($sep -lt 0) { continue }
        $key = $r.Substring(0, $sep)
        if ($key -ne $prefix -and -not $key.StartsWith($prefix + '.')) { continue }
        $hex = $r.Substring($sep + 1)
        if (-not $hex) { continue }
        $foundRow = $true
        $xml = ConvertFrom-HexStr $hex
        foreach ($m in [regex]::Matches($xml, '<Switch\b[^>]*>')) {
            $tag = $m.Value
            $modeM = [regex]::Match($tag, 'ModeID="([^"]*)"')
            $tidM  = [regex]::Match($tag, 'TextureId="(\d+)"')
            if (-not $modeM.Success -or -not $tidM.Success) { continue }
            if ($modeM.Groups[1].Value -eq $activeMode) { continue }
            $n = [int]$tidM.Groups[1].Value
            if ($n -gt 0) { $ids += (10000 + $n); $ids += (30000 + $n) }
        }
    }
    if (-not $foundRow -or $ids.Count -eq 0) {
        Write-Warn 'jump table carries no usable ModeID entries - falling back to the known ids (10004, 10046 + 30xxx twins)'
        return ,@(10004, 10046, 30004, 30046)
    }
    return ,@($ids | Sort-Object -Unique)
}

function Get-ModeRows {
    # keymap_mode.unlogin.<pkg>.<mode> -> value0 rows as @{Key; Mode; Json}
    $prefix = "keymap_mode.unlogin.$Package."
    $rows = Invoke-SqliteRows ('SELECT key||''|''||coalesce(hex(value0),'''') FROM key_map_configs_cache_official WHERE key LIKE ''' + (Escape-Sql $prefix) + '%'' ORDER BY key;')
    $out = @()
    foreach ($r in $rows) {
        $sep = $r.IndexOf('|')
        if ($sep -lt 0) { continue }
        $key = $r.Substring(0, $sep)
        $mode = $key.Substring($prefix.Length)
        if ($mode -match '\.') { continue }   # suffix is not a bare mode id
        $text = ConvertFrom-HexStr $r.Substring($sep + 1)
        $out += [pscustomobject]@{ Key = $key; Mode = $mode; Text = $text }
    }
    return ,$out
}

function Get-ActiveSolutions([string]$activeMode, $modeRows) {
    # Solutions of one mode from its JSON, joined with live user-blob rules.
    $sols = @()
    foreach ($mr in $modeRows) {
        if ($mr.Mode -ne $activeMode) { continue }
        try { $j = $mr.Text | ConvertFrom-Json } catch { continue }
        if (-not $j.solutions) { continue }
        foreach ($prop in $j.solutions.PSObject.Properties) {
            $solId = [string]$prop.Name
            if (-not (Test-SafeId $solId)) { continue }
            $name = ''
            if ($prop.Value -and $prop.Value.solutionName) { $name = [string]$prop.Value.solutionName }
            $blobKey = "keymap_data.unlogin.$Package.$activeMode.$solId"
            $blob = Get-CacheValue $blobKey
            if ($null -eq $blob) { continue }
            $sols += [pscustomobject]@{
                Mode = $activeMode; Sol = $solId; Name = $name; BlobKey = $blobKey
                Blob = $blob; RuleCount = (Count-Substring $blob 'SwitchOperation')
            }
        }
    }
    return ,$sols
}

# ── Lock state (shared by -Verify and the post-write check) ──────────────────

$script:Paths = $null

function Get-LockState {
    $state = [pscustomobject]@{
        SmkExists    = (Test-Path $script:Paths.Smk -PathType Leaf)
        SmkReadOnly  = $false
        TexInFile    = @()
        JumpIds      = @()
        JumpPresent  = @()
        ActiveMode   = ''
        ActiveSolId  = ''
        ActiveSols   = @()
        RuleRows     = 0
        DbOk         = $false
        DbSmkClean   = $false
    }
    if ($state.SmkExists) {
        $state.SmkReadOnly = [bool]((Get-Item $script:Paths.Smk).Attributes -band [IO.FileAttributes]::ReadOnly)
        $text = [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($script:Paths.Smk))
        $state.TexInFile = Get-TexIdsInText $text
    }
    try {
        $state.DbOk = $true
        $last = Get-CacheValue "lastmodeid.unlogin.$Package"
        if ($null -ne $last) { $state.ActiveMode = ([string]$last).Trim() }
        if (-not $state.ActiveMode) { $state.ActiveMode = '145' }

        $modeRows = Get-ModeRows
        $state.ActiveSols = Get-ActiveSolutions $state.ActiveMode $modeRows
        foreach ($s in $state.ActiveSols) { $state.RuleRows += $s.RuleCount }
        foreach ($mr in $modeRows) {
            if ($mr.Mode -ne $state.ActiveMode) { continue }
            try {
                $j = $mr.Text | ConvertFrom-Json
                if ($j.lastSolutionId) { $state.ActiveSolId = [string]$j.lastSolutionId }
            } catch { }
        }
        $state.JumpIds = Get-JumpTexIds $state.ActiveMode
        if ($state.SmkExists) {
            $state.JumpPresent = @($state.JumpIds | Where-Object { $state.TexInFile -contains $_ })
        }
        $dbSmk = Get-ConfigValue "androws.$Package.smk"
        if ($null -ne $dbSmk) {
            $dbIds = Get-TexIdsInText $dbSmk
            $state.DbSmkClean = (@($state.JumpIds | Where-Object { $dbIds -contains $_ }).Count -eq 0)
        }
    } catch {
        Write-Warn "state check failed: $_"
        $state.DbOk = $false
    }
    return $state
}

function Test-Solved($state) {
    # Same gate as the tuner's detect_applied: pinned flat layout, active
    # mode fully flat, jump templates gone from the FILE, smk.conf locked.
    # The DB mirror is dormant (engine refills it harmlessly) -- reported,
    # never gated on. Pointer noise (recentlyused / lastSolutionId flips by
    # the running engine) is likewise ignored once every landing is flat.
    if (-not $state.DbOk -or -not $state.SmkExists) { return $false }
    if (-not $state.SmkReadOnly) { return $false }
    if ($state.JumpPresent.Count -gt 0) { return $false }
    if ($state.ActiveSols.Count -eq 0) { return $false }
    if ($state.RuleRows -ne 0) { return $false }
    $pinOk = $false
    foreach ($s in $state.ActiveSols) {
        if ($s.RuleCount -eq 0 -and $state.ActiveSolId -eq $s.Sol) { $pinOk = $true }
    }
    return $pinOk
}

function Write-LockState($state) {
    if ($state.SmkExists) {
        $lock = if ($state.SmkReadOnly) { 'READ-ONLY (locked)' } else { 'writable (NOT locked)' }
        Write-Info ("smk.conf: {0} Tex templates, {1}" -f $state.TexInFile.Count, $lock)
    } else {
        Write-Warn "smk.conf MISSING: $($script:Paths.Smk)"
    }
    if (-not $state.DbOk) {
        Write-Warn 'Configs.db could not be read - keymap checks skipped'
        return
    }
    $mode = if ($state.ActiveMode) { $state.ActiveMode } else { '?' }
    $pinned = if ($state.ActiveSolId) { $state.ActiveSolId } else { '?' }
    Write-Info ("active mode: {0}   pinned solution: {1}" -f $mode, $pinned)
    Write-Info ("active-mode layouts with smart rules: {0} across {1} layout(s)" -f $state.RuleRows, $state.ActiveSols.Count)
    Write-Info ("jump templates for other modes: {0} referenced, {1} still in smk.conf" -f $state.JumpIds.Count, $state.JumpPresent.Count)
    if ($state.JumpPresent.Count) { Write-Info ("  still present: " + ($state.JumpPresent -join ', ')) }
    Write-Info ("DB smk mirror: " + $(if ($state.DbSmkClean) { 'clean (dormant mirror)' } else { 'still carries jump templates (dormant, harmless)' }))
}

# ── The fix ───────────────────────────────────────────────────────────────────

function Build-Plan {
    # Returns @{ Ops = @(@{Sql; Describe}); Notes = @(...); TexIds; ActiveMode }
    # Pure read/compute -- executes nothing.
    $ops = @()
    $notes = @()

    $last = Get-CacheValue "lastmodeid.unlogin.$Package"
    $activeMode = '145'
    if ($null -ne $last -and ([string]$last).Trim()) { $activeMode = ([string]$last).Trim() }
    if (-not (Test-SafeId $activeMode)) { throw "active mode id from lastmodeid is not a safe id: $activeMode" }
    $notes += "active mode: $activeMode"

    $texIds = Get-JumpTexIds $activeMode
    $notes += ("jump-trigger Tex ids: " + ($texIds -join ', '))

    $modeRows = Get-ModeRows
    if ($modeRows.Count -eq 0) {
        $found = Invoke-SqliteRows "SELECT key FROM key_map_configs_cache_official WHERE key LIKE 'keymap_mode.unlogin.%' LIMIT 20;"
        throw "no keymap_mode.unlogin rows for package '$Package'. Launch GameLoop once for this account, or pass the right -Package. Rows present:`n  " + ($found -join "`n  ")
    }
    $activeRow = $modeRows | Where-Object { $_.Mode -eq $activeMode } | Select-Object -First 1
    if (-not $activeRow) {
        throw "no keymap_mode row for active mode $activeMode (package $Package) - launch GameLoop once, then re-run."
    }
    $activeSols = Get-ActiveSolutions $activeMode $modeRows
    if ($activeSols.Count -eq 0) {
        throw "active mode $activeMode has no user layouts with blobs - launch GameLoop once so the engine creates one, then re-run."
    }

    # 1. Flatten every active-mode user layout (in place, wrapper kept).
    foreach ($s in $activeSols) {
        if ($s.RuleCount -eq 0) {
            $notes += "flatten '$($s.Name)' ($($s.Sol)): already 0 rules"
            continue
        }
        $flat = Remove-SwitchOperations $s.Blob
        $ops += @{
            Sql = "UPDATE key_map_configs_cache_official SET value0=CAST(X'$(ConvertTo-HexStr $flat)' AS TEXT) WHERE key='$(Escape-Sql $s.BlobKey)';"
            Describe = "flatten user blob $activeMode/$($s.Sol) ($($s.RuleCount) -> 0 rules)"
        }
        $s.RuleCount = 0
        $notes += "flatten '$($s.Name)': stripped to 0 rules (in this transaction)"
    }

    # 2. Pin a flat layout. Preference: a layout that was already flat, then
    #    name ladder mp > multi > br (native pick_flat_for_mode); otherwise
    #    the fewest-rules layout, which the flatten above lands flat anyway.
    $pool = @($activeSols | Where-Object { $_.RuleCount -eq 0 })
    $alreadyFlat = $pool.Count -gt 0
    if (-not $alreadyFlat) { $pool = $activeSols }
    $pick = $null
    foreach ($want in @('mp', 'multi', 'br')) {
        foreach ($s in $pool) {
            if ($s.Name -like "*$want*") { $pick = $s; break }
        }
        if ($pick) { break }
    }
    if (-not $pick) {
        if ($alreadyFlat) { $pick = $pool[0] }
        else { $pick = $activeSols | Sort-Object RuleCount | Select-Object -First 1 }
    }

    try { $modeJson = $activeRow.Text | ConvertFrom-Json } catch { throw "active mode JSON does not parse: $_" }
    $modeJson.lastSolutionId = [string]$pick.Sol
    $modeJson.lastSolutionIdType = [pscustomobject][ordered]@{ id = [string]$pick.Sol; type = 0 }
    $modeJsonText = $modeJson | ConvertTo-Json -Compress -Depth 10
    $checkBack = $modeJsonText | ConvertFrom-Json
    if ([string]$checkBack.lastSolutionId -ne [string]$pick.Sol) {
        throw 'pin JSON round-trip lost lastSolutionId - refusing to write.'
    }
    $ops += @{
        Sql = "UPDATE key_map_configs_cache_official SET value0=CAST(X'$(ConvertTo-HexStr $modeJsonText)' AS TEXT) WHERE key='$(Escape-Sql $activeRow.Key)';"
        Describe = "pin mode $activeMode -> solution $($pick.Sol) ($($pick.Name))"
    }
    $ops += @{
        Sql = "UPDATE key_map_configs_cache_official SET value0=CAST(X'$(ConvertTo-HexStr $activeMode)' AS TEXT) WHERE key='$(Escape-Sql "lastmodeid.unlogin.$Package")';"
        Describe = "lastmodeid -> $activeMode"
    }
    $notes += "pin: $($pick.Name) ($($pick.Sol))"

    # 3. Legacy DMZ / BR destination flattening (classic builds only).
    $legacyApplied = $false
    foreach ($legacy in @(
        @{ Mode = '531686'; Sol = '1063553'; Name = 'DMZ' },
        @{ Mode = '146';    Sol = '146';     Name = 'Battle Royale' }
    )) {
        $officialKey = "offcial_keymap_data2.$Package.$($legacy.Mode).$($legacy.Sol)"
        $official = Get-CacheValue $officialKey
        if (-not $official) {
            $notes += "flatten $($legacy.Name): official source missing, skipped"
            continue
        }
        $modeIdVal = $null
        if ($legacy.Mode -match '^\d+$') { $modeIdVal = [int]$legacy.Mode } else { $modeIdVal = $legacy.Mode }
        $regJson = [pscustomobject][ordered]@{
            lastSolutionId     = [string]$legacy.Sol
            lastSolutionIdType = [pscustomobject][ordered]@{ id = [string]$legacy.Sol; type = 1 }
            modeId             = $modeIdVal
            solutions          = [pscustomobject][ordered]@{
                ([string]$legacy.Sol) = [pscustomobject][ordered]@{
                    inputType   = 1
                    level       = 1
                    solutionId  = [string]$legacy.Sol
                    solutionName = [string]$legacy.Name
                    sourceDesc  = [pscustomobject][ordered]@{ solutionId = [string]$legacy.Sol; sourceType = 1 }
                }
            }
        }
        $regText = $regJson | ConvertTo-Json -Compress -Depth 10
        $ops += @{
            Sql = "INSERT OR REPLACE INTO key_map_configs_cache_official (key, value0) VALUES ('$(Escape-Sql "keymap_mode.unlogin.$Package.$($legacy.Mode)")', CAST(X'$(ConvertTo-HexStr $regText)' AS TEXT));"
            Describe = "register mode $($legacy.Mode) ($($legacy.Name))"
        }
        $body = Remove-SwitchOperations $official
        $blobText = '<KeyMapSolution SolutionID="&quot;id&quot;:&quot;' + (Xml-Escape $legacy.Sol) +
                    '&quot;,&quot;type&quot;:1}" SolutionName="' + (Xml-Escape $legacy.Name) +
                    '" InputType="1" SilentUpdate="0">' + $body + '</KeyMapSolution>'
        $ops += @{
            Sql = "INSERT OR REPLACE INTO key_map_configs_cache_official (key, value0) VALUES ('$(Escape-Sql "keymap_data.unlogin.$Package.$($legacy.Mode).$($legacy.Sol)")', CAST(X'$(ConvertTo-HexStr $blobText)' AS TEXT));"
            Describe = "flat user blob $($legacy.Mode)/$($legacy.Sol) (0 rules)"
        }
        $notes += "flatten $($legacy.Name): registered + 0-rule blob"
        $legacyApplied = $true
    }
    if ($legacyApplied) {
        $recentKey = "recentlyused_mode.$Package"
        $recent = Get-CacheValue $recentKey
        if ($null -ne $recent) {
            if ($activeMode -eq '145') {
                $ops += @{
                    Sql = "UPDATE key_map_configs_cache_official SET value0=CAST(X'$(ConvertTo-HexStr '{"145":0}')' AS TEXT) WHERE key='$(Escape-Sql $recentKey)';"
                    Describe = 'scrub recentlyused -> 145-only'
                }
                $notes += 'scrub recentlyused: 145-only'
            } else {
                $notes += 'scrub recentlyused: pointer noise on this build, skipped'
            }
        }
    }

    # 4. Blind the DB smk mirror in the same transaction.
    $dbSmk = Get-ConfigValue "androws.$Package.smk"
    if ($null -ne $dbSmk) {
        $text = $dbSmk
        $blinded = @()
        foreach ($id in $texIds) {
            $n = 0
            $text = Remove-TexAll $text $id ([ref]$n)
            if ($n -gt 0) { $blinded += "Tex $id x$n" }
        }
        if ($blinded.Count -gt 0) {
            $ops += @{
                Sql = "UPDATE configs SET value=CAST(X'$(ConvertTo-HexStr $text)' AS TEXT) WHERE key='$(Escape-Sql "androws.$Package.smk")';"
                Describe = "blind DB smk mirror: $($blinded -join ', ')"
            }
            $notes += "blind DB mirror: $($blinded -join ', ')"
        } else {
            $notes += 'blind DB mirror: already clean'
        }
    } else {
        $notes += 'blind DB mirror: no androws smk row on this build, skipped'
    }

    return [pscustomobject]@{ Ops = $ops; Notes = $notes; TexIds = $texIds; ActiveMode = $activeMode }
}

function Do-FileBlind([int[]]$texIds, [string]$stamp) {
    # Best-effort half that runs after the DB commit, exactly as in the
    # native build. Returns notes; throws on hard failure.
    $notes = @()
    $smk = $script:Paths.Smk
    if (-not (Test-Path $smk -PathType Leaf)) {
        $notes += 'smk.conf: not found, file blinding skipped'
        return ,$notes
    }
    $bytes = [IO.File]::ReadAllBytes($smk)
    $hasBom = ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF)
    $text = [Text.Encoding]::UTF8.GetString($bytes)
    $changed = $false
    foreach ($id in $texIds) {
        $n = 0
        $text = Remove-TexAll $text $id ([ref]$n)
        if ($n -gt 0) {
            $changed = $true
            $notes += "smk.conf: blind Tex $id (x$n)"
        }
    }
    if (-not $changed) {
        $notes += 'smk.conf: jump templates already absent'
        return ,$notes
    }
    if ($DryRun) {
        $notes = @('DRYRUN: smk.conf templates would be removed') + $notes
        return ,$notes
    }
    $bak = New-UniqueBackupPath $smk $stamp
    Copy-Item $smk $bak -Force
    $notes += "smk.conf backup: $bak"

    # MUST clear the read-only lock before overwriting -- that attribute is
    # the kill-switch, and re-running on a locked file must still work.
    (Get-Item $smk).IsReadOnly = $false
    $outBytes = [Text.Encoding]::UTF8.GetBytes($text)
    if ($hasBom -and -not ($outBytes.Length -ge 3 -and $outBytes[0] -eq 0xEF -and $outBytes[1] -eq 0xBB -and $outBytes[2] -eq 0xBF)) {
        $outBytes = [byte[]]@(0xEF, 0xBB, 0xBF) + $outBytes
    }
    [IO.File]::WriteAllBytes($smk, $outBytes)
    $notes += 'smk.conf: written (binary mode, LF endings preserved)'
    return ,$notes
}

function Do-Quarantine([string]$verDir) {
    $notes = @()
    if (-not $verDir) {
        $notes += 'quarantine: no GameLoop version dir found, pack not moved (lock still applied)'
        return ,$notes
    }
    $ano = Join-Path $verDir 'ano_tmp'
    $quar = Join-Path $verDir 'ano_tmp_quarantine'
    $found = 0
    if (Test-Path $ano -PathType Container) {
        foreach ($pattern in @('ob_*.zip', 'config2.dat.*', 'cache_crc.dat', 'cache_md5.dat')) {
            foreach ($f in Get-ChildItem $ano -Filter $pattern -File -ErrorAction SilentlyContinue) {
                $found++
                if ($DryRun) {
                    $notes += "DRYRUN: would quarantine $($f.Name)"
                } else {
                    New-Item -ItemType Directory -Force $quar | Out-Null
                    Move-Item $f.FullName (Join-Path $quar $f.Name) -Force
                    $notes += "quarantined: $($f.Name)"
                }
            }
        }
    }
    if ($DryRun) {
        return ,(@("DRYRUN: $found ano_tmp item(s) to quarantine") + $notes)
    }
    # The read-only lock is the part that actually holds. The pack
    # regenerates at will; the lock does not, because the runtime restore
    # cannot overwrite a read-only file.
    $smk = $script:Paths.Smk
    if (Test-Path $smk -PathType Leaf) {
        (Get-Item $smk).IsReadOnly = $true
        $notes += 'smk.conf -> read-only (engine re-burn blocked)'
    } else {
        $notes += 'smk.conf read-only NOT set (file missing)'
    }
    if ($found -eq 0) { $notes += 'ano_tmp template pack already quarantined' }
    return ,$notes
}

# ── Main ──────────────────────────────────────────────────────────────────────

try {
    if ($Package -notmatch '^[A-Za-z0-9._-]+$') { throw "unsafe -Package value: $Package" }
    $script:Paths = Resolve-Paths
    $script:Db = $script:Paths.Db
    Write-Info "Configs.db: $($script:Paths.Db)"
    Write-Info "smk.conf:   $($script:Paths.Smk)"
    if ($DryRun) { Write-Warn 'DRY RUN - nothing will be written or closed' }

    $script:Sqlite = Find-Sqlite
    Write-Info "sqlite3:    $script:Sqlite"
    if (-not (Test-Preflight)) { Finish 2 }

    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'

    if ($Verify) {
        Write-Step 'Verify (read-only - nothing is written to GameLoop)'
        $state = Get-LockState
        Write-LockState $state
        Write-Host ''
        if (Test-Solved $state) {
            Write-Host 'VERDICT: SOLVED - flat layout pinned, jump templates gone, smk.conf locked read-only.' -ForegroundColor Green
            Finish 0
        } else {
            Write-Host 'VERDICT: NOT FULLY LOCKED' -ForegroundColor Yellow
            if (-not $state.SmkExists)       { Write-Info '  - smk.conf is missing' }
            if (-not $state.SmkReadOnly)     { Write-Info '  - smk.conf is not read-only' }
            if ($state.RuleRows -ne 0)       { Write-Info '  - active-mode layouts still contain SwitchOperation smart rules' }
            if ($state.JumpPresent.Count)    { Write-Info '  - jump templates for other modes remain in smk.conf' }
            if ($state.ActiveSols.Count -eq 0) { Write-Info '  - no active-mode layouts found (launch GameLoop once)' }
            Write-Info 'Run without -Verify to apply the fix.'
            Finish 1
        }
    }

    if ($Revert) {
        Write-Step 'Reverting (restore this script''s backups, move pack back, clear lock)'
        if ($KeepGameLoopOpen -and (Get-GameLoopProcesses).Count -gt 0) {
            Write-Err 'GameLoop is running and -KeepGameLoopOpen was given - refusing to revert under a live engine.'
            Finish 3
        }
        if (-not $DryRun -and -not (Close-GameLoop)) {
            Write-Err 'GameLoop could not be closed - refusing to revert while it runs.'
            Finish 3
        }
        $dbDir = Split-Path -Parent $script:Db
        $dbBaks = @(Get-ChildItem $dbDir -Filter 'Configs.db.bak-fixkeyboard-*' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime)
        $dbBak = $null
        if ($dbBaks.Count) { $dbBak = $dbBaks[-1].FullName }
        $smkDir = Split-Path -Parent $script:Paths.Smk
        $smkBaks = @(Get-ChildItem $smkDir -Filter 'smk.conf.bak-fixkeyboard-*' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime)
        $smkBak = $null
        if ($smkBaks.Count) { $smkBak = $smkBaks[-1].FullName }
        if (-not $dbBak -and -not $smkBak) {
            Write-Err 'No .bak-fixkeyboard-* backups found next to Configs.db / smk.conf - nothing to revert to.'
            Finish 2
        }
        if ($DryRun) {
            Write-Info "would restore DB from: $dbBak"
            Write-Info "would restore smk.conf from: $smkBak"
            Write-Warn 'DRY RUN - no changes were made'
            Finish 0
        }
        if (Test-Path $script:Paths.Smk -PathType Leaf) { (Get-Item $script:Paths.Smk).IsReadOnly = $false }
        if ($smkBak) {
            Copy-Item $smkBak $script:Paths.Smk -Force
            Write-Info "smk.conf restored from $smkBak (left writable, templates back)"
        }
        if ($dbBak) {
            foreach ($side in @('-wal', '-shm')) {
                $sidePath = $script:Db + $side
                if (Test-Path $sidePath) { Remove-Item $sidePath -Force }
            }
            Copy-Item $dbBak $script:Db -Force
            $integrity = Invoke-SqliteScalar 'PRAGMA integrity_check;'
            Write-Info "Configs.db restored from $dbBak (integrity_check: $integrity)"
            if ($integrity -ne 'ok') { Write-Warn 'integrity_check did not return ok - inspect the restored DB before launching.' }
        }
        $rootInfo = Find-InstallRoot
        if ($rootInfo) {
            $verDir = Get-AppVersionDir $rootInfo.Path
            if ($verDir) {
                $ano = Join-Path $verDir 'ano_tmp'
                $quar = Join-Path $verDir 'ano_tmp_quarantine'
                if (Test-Path $quar -PathType Container) {
                    New-Item -ItemType Directory -Force $ano | Out-Null
                    foreach ($f in Get-ChildItem $quar -File -ErrorAction SilentlyContinue) {
                        Move-Item $f.FullName (Join-Path $ano $f.Name) -Force
                        Write-Info "pack restored: $($f.Name)"
                    }
                }
            }
        }
        Write-Step 'Reverted. Backups are kept on disk; relaunch GameLoop to use the original layout.'
        Finish 0
    }

    # Apply.
    $install = Find-InstallRoot
    if (-not $install -and -not $DryRun) {
        Write-Warn 'GameLoop install root not found (no service path, drive scan or registry hit) - DB + smk.conf fix will still run; quarantine will be skipped. Pass -InstallRoot to enable it.'
    }
    $verDir = $null
    if ($install) {
        $verDir = Get-AppVersionDir $install.Path
        Write-Info ("install root: {0} ({1})" -f $install.Path, $install.Source)
        Write-Info "version dir:  $(if ($verDir) { $verDir } else { '(none found)' })"
    }

    if ($KeepGameLoopOpen -and (Get-GameLoopProcesses).Count -gt 0) {
        Write-Err 'GameLoop is running and -KeepGameLoopOpen was given - refusing to write under a live engine.'
        Finish 3
    }
    if (-not $DryRun -and -not (Close-GameLoop)) {
        Write-Err 'GameLoop could not be closed - refusing to write while it runs. Close it from the tray and re-run.'
        Finish 3
    }
    if ($DryRun -and (Get-GameLoopProcesses).Count -gt 0) {
        Write-Info "(dry run: GameLoop is running with $((Get-GameLoopProcesses).Count) process(es); a real run would close it first)"
    }

    $plan = Build-Plan
    Write-Step 'Plan'
    foreach ($n in $plan.Notes) { Write-Info $n }
    foreach ($op in $plan.Ops) { Write-Info ("DB: " + $op.Describe) }

    if ($DryRun) {
        foreach ($n in (Do-FileBlind $plan.TexIds $stamp)) { Write-Info $n }
        foreach ($n in (Do-Quarantine $verDir)) { Write-Info $n }
        Write-Warn 'DRY RUN - no changes were made'
        Finish 0
    }

    # Backup first (consistent snapshot). Refuse to write without one.
    $dbBak = New-UniqueBackupPath $script:Db $stamp
    Invoke-SqliteRows ("VACUUM INTO '" + (Escape-Sql $dbBak) + "';") | Out-Null
    if (-not (Test-Path $dbBak -PathType Leaf)) { throw 'DB backup failed - refusing to write.' }
    Write-Step "DB backup: $dbBak"

    # One transaction, one rollback.
    if ($plan.Ops.Count -gt 0) {
        $lines = @('.bail on', '.timeout 5000', 'BEGIN IMMEDIATE;')
        foreach ($op in $plan.Ops) { $lines += $op.Sql }
        $lines += 'COMMIT;'
        $oldEAP = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        $out = $lines | & $script:Sqlite $script:Db 2>&1
        $ErrorActionPreference = $oldEAP
        if ($LASTEXITCODE -ne 0) {
            Write-Err "DB transaction failed and was rolled back: $out"
            Write-Info "Backup kept at $dbBak"
            Finish 1
        }
        Write-Step 'DB transaction committed'
    } else {
        Write-Step 'DB already in the fixed state - no DB writes needed'
    }

    # File half + quarantine (best-effort in the native build; here a failure
    # is loud because the verify below gates the exit code on it).
    foreach ($n in (Do-FileBlind $plan.TexIds $stamp)) { Write-Info $n }
    foreach ($n in (Do-Quarantine $verDir)) { Write-Info $n }

    Write-Step 'Verifying the result (fresh re-read)'
    $state = Get-LockState
    Write-LockState $state
    Write-Host ''
    if (Test-Solved $state) {
        Write-Host 'VERIFIED: keyboard auto-switch is locked out. Relaunch GameLoop.' -ForegroundColor Green
        Write-Info "Undo anytime: -Revert, or copy $dbBak and the smk.conf .bak-fixkeyboard-* backup back."
        Finish 0
    } else {
        Write-Warn 'The fix is INCOMPLETE - see the lines above. Re-run the script (it is idempotent).'
        Finish 1
    }
} catch {
    Write-Err $_.Exception.Message
    Finish 1
}
