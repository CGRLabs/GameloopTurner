# Self-elevating: no #Requires, so a plain double-click can request UAC itself.
<#
.SYNOPSIS
  Completely disables GameLoop keymap auto-switching and locks the config so
  GameLoop cannot restore it.

.DESCRIPTION
  GameLoop switches your keymap by itself: it matches Tex image templates from
  smk.conf against the screen and jumps between modes. This script applies the
  layers that were verified to hold on a live install:

    1. Flattens every keymap blob of the ACTIVE mode (removes SwitchOperation
       smart rules -> fixed keys).
    2. Installs guard triggers so GameLoop's own rewrites of the official
       keymap rows fail with RAISE(FAIL).
    3. Reads the jump triggers from GameLoop's own jump table, removes those
       Tex templates (and their 30xxx twins) from smk.conf, and marks the file
       read-only - the durable kill-switch.
    4. Moves the local template pack (ano_tmp) into ano_tmp_quarantine.

  Everything is backed up first and is reversible: -Revert removes the guard
  triggers and clears the smk.conf lock; the Configs.db / smk.conf .bak files
  restore the original data.

.PARAMETER DryRun
  Report what would change and write nothing.

.PARAMETER Revert
  Remove the guard triggers and clear the read-only lock on smk.conf.

.PARAMETER Verify
  Read-only: report whether smk.conf is locked, the guard triggers are
  installed and every keymap blob is flat. Runs without elevation and writes
  nothing.

.EXAMPLE
  .\Force-KeymapLock.ps1
.EXAMPLE
  .\Force-KeymapLock.ps1 -DryRun
.EXAMPLE
  .\Force-KeymapLock.ps1 -Revert
.EXAMPLE
  .\Force-KeymapLock.ps1 -Verify
#>
[CmdletBinding()]
param(
    [switch]$DryRun,
    [switch]$Revert,
    [switch]$Verify
)

$ErrorActionPreference = 'Stop'

# Re-launch elevated when needed: the user only has to accept the UAC prompt.
# -Verify is read-only, so it never elevates.
if (-not $Verify -and -not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    $argv = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($DryRun) { $argv += '-DryRun' }
    if ($Revert) { $argv += '-Revert' }
    Start-Process powershell -Verb RunAs -ArgumentList $argv
    exit
}
$Pkg = 'com.activision.callofduty.shooter'
$DbPath = Join-Path $env:APPDATA 'Tencent\GameLoop\db\Configs.db'
$SmkPath = Join-Path $env:APPDATA "Tencent\GameLoop\config\$Pkg\smk.conf"
$Stamp = Get-Date -Format 'yyyyMMdd-HHmmss'

function Write-Step($msg) { Write-Host "== $msg" -ForegroundColor Cyan }
function Write-Info($msg) { Write-Host "   $msg" }
function Write-Warn($msg) { Write-Host "!! $msg" -ForegroundColor Yellow }

# ── sqlite3.exe discovery ────────────────────────────────────────────────────
function Find-Sqlite {
    $cmd = Get-Command sqlite3 -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $cands = @(
        (Join-Path $env:LOCALAPPDATA 'Android\Sdk\platform-tools\sqlite3.exe'),
        'D:\Dev\AndroidLocal\Sdk\platform-tools\sqlite3.exe',
        'C:\platform-tools\sqlite3.exe',
        'C:\adb\sqlite3.exe',
        (Join-Path $env:ProgramFiles 'Git\usr\bin\sqlite3.exe')
    )
    foreach ($c in $cands) { if ($c -and (Test-Path $c)) { return $c } }

    # Last resort: fetch the official SQLite tools once into %TEMP% so an
    # average user never has to install anything.
    $tools = Join-Path $env:TEMP 'glt-sqlite-tools'
    $exe = Get-ChildItem $tools -Recurse -Filter sqlite3.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($exe) { return $exe.FullName }
    Write-Warn 'sqlite3.exe not found - downloading the official SQLite tools...'
    $zip = Join-Path $env:TEMP 'glt-sqlite-tools.zip'
    Invoke-WebRequest 'https://www.sqlite.org/2025/sqlite-tools-win-x64-3500400.zip' -OutFile $zip -UseBasicParsing
    Expand-Archive $zip -DestinationPath $tools -Force
    $exe = Get-ChildItem $tools -Recurse -Filter sqlite3.exe | Select-Object -First 1
    if ($exe) { return $exe.FullName }
    throw 'sqlite3.exe could not be obtained.'
}

# ── Configs.db helpers ──────────────────────────────────────────────────────
function Invoke-Sql([string]$sql) {
    $out = & $Sqlite $DbPath $sql 2>&1
    if ($LASTEXITCODE -ne 0) { throw "sqlite3 failed: $out" }
    return $out
}

function Get-CacheValue([string]$key) {
    $hex = (Invoke-Sql "SELECT hex(value0) FROM key_map_configs_cache_official WHERE key='$($key.Replace("'", "''"))';") -join ''
    if (-not $hex) { return $null }
    return (ConvertFrom-Hex $hex)
}

function ConvertFrom-Hex([string]$hex) {
    $bytes = New-Object byte[] ($hex.Length / 2)
    for ($i = 0; $i -lt $bytes.Length; $i++) {
        $bytes[$i] = [Convert]::ToByte($hex.Substring($i * 2, 2), 16)
    }
    return [Text.Encoding]::UTF8.GetString($bytes)
}

function ConvertTo-Hex([string]$text) {
    return ([BitConverter]::ToString([Text.Encoding]::UTF8.GetBytes($text)) -replace '-', '')
}

# Removing <SwitchOperation> elements: both the self-closing form and the paired
# form. Mirrors the tuner's scanner: quoted attribute values are honoured, and
# <SwitchOperations> (a different element) is never touched.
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

        # tag end, honouring quoted values
        $inQuote = $false; $q = [char]0; $end = -1
        for ($j = $hit; $j -lt $xml.Length; $j++) {
            $ch = $xml[$j]
            if ($inQuote) { if ($ch -eq $q) { $inQuote = $false }; continue }
            if ($ch -eq '"' -or $ch -eq "'") { $inQuote = $true; $q = $ch; continue }
            if ($ch -eq '>') { $end = $j; break }
        }
        if ($end -lt 0) { [void]$sb.Append($xml.Substring($hit)); break }

        $tag = $xml.Substring($hit, $end - $hit + 1)
        if ($tag.TrimEnd('>').TrimEnd().EndsWith('/')) { $i = $end + 1; continue }  # self-closing

        $close = $xml.IndexOf('</SwitchOperation>', $end, [StringComparison]::Ordinal)
        if ($close -lt 0) { [void]$sb.Append($xml.Substring($hit)); break }
        $i = $close + '</SwitchOperation>'.Length
    }
    return $sb.ToString()
}

# Blinds one <Tex id="N" .../> element from a document.
function Remove-Tex([string]$text, [int]$texId) {
    $needle = '<Tex id="' + $texId + '"'
    $pos = 0
    while ($true) {
        $hit = $text.IndexOf($needle, $pos, [StringComparison]::Ordinal)
        if ($hit -lt 0) { return $text }
        $after = $hit + $needle.Length
        $boundary = ($after -ge $text.Length) -or (-not [char]::IsDigit($text[$after]))

        $inQuote = $false; $q = [char]0; $end = -1
        for ($j = $hit; $j -lt $text.Length; $j++) {
            $ch = $text[$j]
            if ($inQuote) { if ($ch -eq $q) { $inQuote = $false }; continue }
            if ($ch -eq '"' -or $ch -eq "'") { $inQuote = $true; $q = $ch; continue }
            if ($ch -eq '>') { $end = $j; break }
        }
        if ($end -lt 0) { return $text }
        if ($boundary) { return $text.Remove($hit, $end - $hit + 1) }
        $pos = $end + 1
    }
}

function Get-GameLoopProcesses {
    return @(Get-Process -ErrorAction SilentlyContinue | Where-Object {
        $_.ProcessName -match '^(GameLoop|CefRenderer|AceKeeper|GLABox)' -and
        $_.ProcessName -notmatch 'GameLoopService|Tuner'
    })
}

# Read-only snapshot of the lock: used by -Verify and by the post-write check.
function Get-LockState {
    $state = [pscustomobject]@{
        SmkExists   = (Test-Path $SmkPath)
        SmkReadOnly = $false
        TexCount    = 0
        JumpIds     = @()
        JumpPresent = @()
        Triggers    = @()
        ActiveMode  = ''
        RuleRows    = 0
        DbOk        = $false
    }

    if ($state.SmkExists) {
        $state.SmkReadOnly = [bool]((Get-Item $SmkPath).Attributes -band [IO.FileAttributes]::ReadOnly)
        $text = [IO.File]::ReadAllText($SmkPath)
        $state.TexCount = ([regex]::Matches($text, '<Tex\b')).Count
    }

    try {
        $sqlite = Find-Sqlite
        if (-not $sqlite) { return $state }
        $state.DbOk = $true

        $last = & $sqlite $DbPath "SELECT value0 FROM key_map_configs_cache_official WHERE key='lastmodeid.unlogin.$Pkg';"
        if ($last) { $state.ActiveMode = ($last | Select-Object -First 1).ToString().Trim() }

        $state.Triggers = @(& $sqlite $DbPath "SELECT name FROM sqlite_master WHERE type='trigger' ORDER BY name;" |
            Where-Object { $_ })

        $ruleRows = & $sqlite $DbPath "SELECT count(*) FROM key_map_configs_cache_official WHERE (key LIKE 'keymap_data.unlogin.%' OR key LIKE 'offcial_keymap_data2.%') AND value0 LIKE '%SwitchOperation%';"
        if ($ruleRows) { $state.RuleRows = [int](($ruleRows | Select-Object -First 1).ToString().Trim()) }

        $jumpHex = (& $sqlite $DbPath "SELECT hex(value1) FROM key_map_configs_cache_official WHERE key='offcial_config2.$Pkg';") -join ''
        if ($jumpHex) {
            $jumpXml = ConvertFrom-Hex $jumpHex
            $ids = @()
            foreach ($m in [regex]::Matches($jumpXml, '<Switch\b[^>]*>')) {
                $tag = $m.Value
                $mode = [regex]::Match($tag, 'ModeID="(\d+)"').Groups[1].Value
                $tid = [regex]::Match($tag, 'TextureId="(\d+)"').Groups[1].Value
                if ($mode -and $tid -and $mode -ne $state.ActiveMode) {
                    $ids += (10000 + [int]$tid)
                    $ids += (30000 + [int]$tid)
                }
            }
            $state.JumpIds = @($ids | Sort-Object -Unique)
        }

        if ($state.SmkExists) {
            $state.JumpPresent = @($state.JumpIds | Where-Object {
                $text.Contains('<Tex id="' + $_ + '"')
            })
        }
    } catch {
        Write-Warn "state check failed: $_"
    }
    return $state
}

function Write-LockState($state) {
    if ($state.SmkExists) {
        $lock = if ($state.SmkReadOnly) { 'READ-ONLY (locked)' } else { 'writable (NOT locked)' }
        Write-Info ("smk.conf: {0} Tex templates, {1}" -f $state.TexCount, $lock)
    } else {
        Write-Warn "smk.conf MISSING: $SmkPath"
    }
    if (-not $state.DbOk) {
        Write-Warn 'Configs.db could not be read - keymap checks skipped'
        return
    }
    $mode = if ($state.ActiveMode) { $state.ActiveMode } else { '?' }
    $trig = if ($state.Triggers.Count) { $state.Triggers -join ', ' } else { 'none' }
    Write-Info ("active mode: {0}" -f $mode)
    Write-Info ("rows with smart rules: {0}" -f $state.RuleRows)
    Write-Info ("guard triggers: {0}" -f $trig)
    Write-Info ("jump templates for other modes: {0} referenced, {1} still in smk.conf" -f `
        $state.JumpIds.Count, $state.JumpPresent.Count)
    if ($state.JumpPresent.Count) {
        Write-Info ("  still present: " + ($state.JumpPresent -join ', '))
    }
}

# ── main ────────────────────────────────────────────────────────────────────
if (-not (Test-Path $DbPath)) { throw "Configs.db not found: $DbPath" }
$Sqlite = Find-Sqlite
Write-Info "sqlite3: $Sqlite"
Write-Info "Configs.db: $DbPath"
if ($DryRun) { Write-Warn 'DRY RUN - nothing will be written' }

if ($Revert) {
    Write-Step 'Reverting'
    $sql = @'
DROP TRIGGER IF EXISTS _cache_upd;
DROP TRIGGER IF EXISTS _cache_ins;
DROP TRIGGER IF EXISTS _cache_del;
'@
    if (-not $DryRun) {
        $tmp = Join-Path $env:TEMP 'glt-revert.sql'
        Set-Content -Path $tmp -Value $sql -Encoding ASCII
        Invoke-Sql ".read `"$tmp`"" | Out-Null
        Remove-Item $tmp -Force
        if (Test-Path $SmkPath) { attrib -R $SmkPath | Out-Null }
    }
    Write-Info 'guard triggers dropped, smk.conf lock cleared (restore .bak files for the templates)'
    exit 0
}

if ($Verify) {
    Write-Step 'Verify (read-only - nothing is written)'
    $state = Get-LockState
    Write-LockState $state
    $guards = @(@('_cache_upd', '_cache_ins', '_cache_del') | Where-Object { $state.Triggers -contains $_ })
    $solved = $state.SmkReadOnly -and ($guards.Count -eq 3) -and ($state.RuleRows -eq 0) -and
              ($state.JumpPresent.Count -eq 0)
    Write-Host ''
    if ($solved) {
        Write-Host 'VERDICT: SOLVED - smk.conf locked, guard triggers installed, every layout flat,' -ForegroundColor Green
        Write-Host '         and the jump templates for other modes are gone.' -ForegroundColor Green
    } else {
        Write-Host 'VERDICT: NOT FULLY LOCKED' -ForegroundColor Yellow
        if (-not $state.SmkReadOnly) { Write-Info '  - smk.conf is not read-only' }
        if ($guards.Count -ne 3) { Write-Info '  - guard triggers missing (run without -Verify to install them)' }
        if ($state.RuleRows -ne 0) { Write-Info '  - some layouts still contain SwitchOperation smart rules' }
        if ($state.JumpPresent.Count) { Write-Info '  - jump templates for other modes remain in smk.conf' }
    }
    exit 0
}

# 1. GameLoop is closed automatically - one run, nothing to prepare.
$procs = Get-GameLoopProcesses
if ($procs.Count -gt 0) {
    Write-Step "Closing GameLoop ($($procs.Count) process(es))"
    Write-Info 'If you are in a match, it will be closed.'
    foreach ($name in @('GameLoopEmulator', 'GameLoopVm', 'GameLoop', 'GameLoopAssistant', 'GameLoopDldSvr', 'GameLoopLauncher')) {
        if (-not $DryRun) { taskkill /F /T /IM "$name.exe" 2>$null | Out-Null }
    }
    if (-not $DryRun) { Start-Sleep -Seconds 3 }
}

# 2. Backups (SQLite online backup API via the .backup command).
if (-not $DryRun) {
    $dbBak = "$DbPath.bak-forcelock-$Stamp"
    & $Sqlite $DbPath ".backup `"$dbBak`"" | Out-Null
    Write-Step "DB backup: $dbBak"
    if (Test-Path $SmkPath) {
        $smkBak = "$SmkPath.bak-forcelock-$Stamp"
        Copy-Item $SmkPath $smkBak -Force
        Write-Step "smk backup: $smkBak"
    }
}

# 3. Active mode + jump-trigger Tex ids from the engine's own jump table.
$activeMode = '145'
$last = Invoke-Sql "SELECT value0 FROM key_map_configs_cache_official WHERE key='lastmodeid.unlogin.$Pkg';"
if ($last) { $activeMode = ($last | Select-Object -First 1).ToString().Trim() }
Write-Step "Active mode: $activeMode"

$texIds = @()
$jumpHex = (Invoke-Sql "SELECT hex(value1) FROM key_map_configs_cache_official WHERE key='offcial_config2.$Pkg';") -join ''
if ($jumpHex) {
    $jumpXml = ConvertFrom-Hex $jumpHex
    foreach ($m in [regex]::Matches($jumpXml, '<Switch\b[^>]*>')) {
        $tag = $m.Value
        $mode = [regex]::Match($tag, 'ModeID="(\d+)"').Groups[1].Value
        $tid = [regex]::Match($tag, 'TextureId="(\d+)"').Groups[1].Value
        if ($mode -and $tid -and $mode -ne $activeMode) {
            $texIds += (10000 + [int]$tid)
            $texIds += (30000 + [int]$tid)
        }
    }
}
$texIds = @($texIds | Sort-Object -Unique)
if ($texIds.Count -eq 0) {
    Write-Warn 'jump table has no ModeID entries - falling back to the known ids'
    $texIds = @(10004, 10046, 30004, 30046)
}
Write-Step ("Jump-trigger Tex ids: " + ($texIds -join ', '))

# 4. Flatten the active mode's blobs.
Write-Step 'Flattening active-mode layouts'
$keys = Invoke-Sql "SELECT key FROM key_map_configs_cache_official WHERE key LIKE 'keymap_data.unlogin.%';"
$sqlUpdates = @()
foreach ($k in $keys) {
    $k = $k.ToString()
    if (-not $k.StartsWith("keymap_data.unlogin.$Pkg.$activeMode.")) { continue }
    $blob = Get-CacheValue $k
    if (-not $blob -or $blob.IndexOf('SwitchOperation') -lt 0) { Write-Info "$k : already flat"; continue }
    $before = ([regex]::Matches($blob, 'SwitchOperation')).Count
    $flat = Remove-SwitchOperations $blob
    $after = ([regex]::Matches($flat, 'SwitchOperation')).Count
    Write-Info ("{0} : {1} -> {2} rules" -f $k, $before, $after)
    $esc = $k.Replace("'", "''")
    $sqlUpdates += "UPDATE key_map_configs_cache_official SET value0 = CAST(X'$(ConvertTo-Hex $flat)' AS TEXT) WHERE key = '$esc';"
}

# Official blobs of the active mode, too (the engine restores from them).
$offKeys = Invoke-Sql "SELECT key FROM key_map_configs_cache_official WHERE key LIKE 'offcial_keymap_data2.$Pkg.$activeMode.%';"
foreach ($k in $offKeys) {
    $k = $k.ToString()
    $blob = Get-CacheValue $k
    if (-not $blob -or $blob.IndexOf('SwitchOperation') -lt 0) { Write-Info "$k : already flat"; continue }
    $before = ([regex]::Matches($blob, 'SwitchOperation')).Count
    $flat = Remove-SwitchOperations $blob
    Write-Info ("{0} : {1} -> {2} rules" -f $k, $before, ([regex]::Matches($flat, 'SwitchOperation')).Count)
    $esc = $k.Replace("'", "''")
    $sqlUpdates += "UPDATE key_map_configs_cache_official SET value0 = CAST(X'$(ConvertTo-Hex $flat)' AS TEXT) WHERE key = '$esc';"
}

# 5. Guard triggers: the engine's own rewrites of official rows now fail.
$sqlUpdates += @'
DROP TRIGGER IF EXISTS _cache_upd;
DROP TRIGGER IF EXISTS _cache_ins;
DROP TRIGGER IF EXISTS _cache_del;
CREATE TRIGGER _cache_upd
BEFORE UPDATE ON key_map_configs_cache_official
FOR EACH ROW
WHEN (NEW.key LIKE 'offcial_%') AND (NEW.value0 IS NOT OLD.value0 OR NEW.value1 IS NOT OLD.value1 OR NEW.value2 IS NOT OLD.value2)
BEGIN
  SELECT RAISE(FAIL, 'Resmi yapilandirma degerleri degistirilemez.');
END;
CREATE TRIGGER _cache_ins
BEFORE INSERT ON key_map_configs_cache_official
FOR EACH ROW
WHEN NEW.key LIKE 'offcial_%' AND EXISTS (SELECT 1 FROM key_map_configs_cache_official WHERE key = NEW.key)
BEGIN
  SELECT RAISE(FAIL, 'Resmi yapilandirma uzerine yazilamaz.');
END;
CREATE TRIGGER _cache_del
BEFORE DELETE ON key_map_configs_cache_official
FOR EACH ROW
WHEN OLD.key LIKE 'offcial_%'
BEGIN
  SELECT RAISE(FAIL, 'Bu kritik anahtar silinemez.');
END;
'@
Write-Step 'Installing official-row guard triggers'

if (-not $DryRun) {
    $tmp = Join-Path $env:TEMP 'glt-forcelock.sql'
    Set-Content -Path $tmp -Value ($sqlUpdates -join "`r`n") -Encoding ASCII
    Invoke-Sql ".read `"$tmp`"" | Out-Null
    Remove-Item $tmp -Force
}

# 6. Blind smk.conf and lock it read-only.
Write-Step 'Blinding smk.conf'
if (Test-Path $SmkPath) {
    $bytes = [IO.File]::ReadAllBytes($SmkPath)
    $text = [Text.Encoding]::UTF8.GetString($bytes)
    $removed = 0
    foreach ($id in $texIds) {
        $new = Remove-Tex $text $id
        if ($new -ne $text) { $removed++; $text = $new }
    }
    Write-Info "$removed of $($texIds.Count) Tex templates removed"
    if (-not $DryRun) {
        attrib -R $SmkPath 2>$null | Out-Null
        [IO.File]::WriteAllBytes($SmkPath, [Text.Encoding]::UTF8.GetBytes($text))
        attrib +R $SmkPath | Out-Null
        Write-Info 'smk.conf written and marked read-only'
    }
} else {
    Write-Warn "smk.conf not found: $SmkPath"
}

# 7. Quarantine the local template pack.
Write-Step 'Quarantining ano_tmp pack'
$verDir = Get-ChildItem 'D:\Program Files\Tencent\GameLoop\Application' -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -match '^\d+(\.\d+)+$' } | Sort-Object Name | Select-Object -Last 1
if (-not $verDir) {
    $root = (Get-ItemProperty 'HKLM:\SOFTWARE\Tencent\GameLoop' -ErrorAction SilentlyContinue).InstallPath
    if ($root) {
        $verDir = Get-ChildItem (Join-Path $root 'Application') -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match '^\d+(\.\d+)+$' } | Sort-Object Name | Select-Object -Last 1
    }
}
if ($verDir) {
    $ano = Join-Path $verDir.FullName 'ano_tmp'
    $quar = Join-Path $verDir.FullName 'ano_tmp_quarantine'
    if (Test-Path $ano) {
        foreach ($pattern in @('ob_*.zip', 'config2.dat.*', 'cache_crc.dat', 'cache_md5.dat')) {
            foreach ($f in Get-ChildItem $ano -Filter $pattern -ErrorAction SilentlyContinue) {
                Write-Info "quarantine $($f.Name)"
                if (-not $DryRun) {
                    New-Item -ItemType Directory -Force $quar | Out-Null
                    Move-Item $f.FullName (Join-Path $quar $f.Name) -Force
                }
            }
        }
    }
} else {
    Write-Warn 'GameLoop version directory not found - pack not quarantined'
}

if (-not $DryRun) {
    Write-Step 'Verifying the result'
    $state = Get-LockState
    Write-LockState $state
    $guards = @(@('_cache_upd', '_cache_ins', '_cache_del') | Where-Object { $state.Triggers -contains $_ })
    if ($state.SmkReadOnly -and ($guards.Count -eq 3) -and ($state.RuleRows -eq 0) -and
        ($state.JumpPresent.Count -eq 0)) {
        Write-Host 'VERIFIED: the lock is in place.' -ForegroundColor Green
    } else {
        Write-Warn 'The lock is incomplete - see the lines above. Re-run the script.'
    }
}

Write-Step 'Done'
Write-Info 'Restore: copy the .bak-forcelock-* files back, or run with -Revert to drop the triggers.'
if ($DryRun) {
    Write-Warn 'DRY RUN - no changes were made'
} else {
    Write-Host ''
    Read-Host 'Finished. Press Enter to close'
}
