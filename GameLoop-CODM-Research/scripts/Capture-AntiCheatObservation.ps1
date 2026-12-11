#Requires -Version 5.1
<#
.SYNOPSIS
  Passive, read-only observation of CODM's anti-cheat environment.

.DESCRIPTION
  Samples the guest's network connections, CODM process state, and the Pandora
  anti-cheat folder over a period of time. Writes timestamped evidence so that
  "what did it touch / where did it connect / when" can be studied offline.

  STRICTLY OBSERVATIONAL:
    - no game files are modified
    - no process is hooked, injected, or patched
    - no packets are injected or intercepted
    - no anti-cheat component is disabled

  Use a throwaway account if you are testing anything at all. This script
  itself only reads.

.PARAMETER Samples
  Number of samples. Default 12.

.PARAMETER IntervalSeconds
  Gap between samples. Default 5 (so ~1 minute total).

.PARAMETER OutDir
  Where evidence is written. Defaults to ..\observations from this script.
#>
[CmdletBinding()]
param(
  [int]$Samples = 12,
  [int]$IntervalSeconds = 5,
  [string]$OutDir
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$Pkg = 'com.activision.callofduty.shooter'
$Pandora = "/sdcard/Android/data/$Pkg/files/Pandora"

function Get-GameLoopRoot {
  $svc = Get-CimInstance Win32_Service -Filter "Name LIKE 'GameLoop%'" -ErrorAction SilentlyContinue |
         Where-Object { $_.PathName -match 'GameLoopService\.exe' } | Select-Object -First 1
  if ($svc -and $svc.PathName -match '"?([A-Za-z]:\\[^"]*?)\\GameLoopService\.exe') { return $Matches[1] }
  foreach ($d in (Get-PSDrive -PSProvider FileSystem).Root) {
    $p = Join-Path $d 'Program Files\Tencent\GameLoop\Application'
    if (Test-Path -LiteralPath $p) { return $p }
  }
  return $null
}

$root = Get-GameLoopRoot
$adb  = if ($root) {
  Get-ChildItem -LiteralPath $root -Filter adb.exe -Recurse -Depth 2 -ErrorAction SilentlyContinue |
    Select-Object -First 1
} else { $null }
if (-not $adb) { throw 'adb.exe not found. Start GameLoop first.' }

$dev = & $adb.FullName devices 2>$null | Select-Object -Skip 1 | Where-Object { $_ -match '\sdevice$' }
$serial = ($dev | Select-Object -First 1) -split '\s+' | Select-Object -First 1
if (-not $serial) { throw 'No authorised ADB device. Start GameLoop and CODM first.' }

function Guest([string]$cmd) {
  # Do NOT use "2>$null": PowerShell 7 throws StandardOutputEncoding errors on
  # native commands that way. Stderr is harmless here; just capture stdout.
  # Also avoid shell pipes with redirects inside the guest - toybox mangles them
  # across repeated ADB calls. Keep commands simple.
  $out = & $adb.FullName -s $serial shell $cmd | Out-String
  return $out.Trim()
}

# /proc/net/tcp addresses are little-endian hex IP:port
function Convert-HexAddr([string]$hex) {
  if ($hex -notmatch '^([0-9A-Fa-f]{8}):([0-9A-Fa-f]{4})$') { return $hex }
  $ipHex = $Matches[1]; $portHex = $Matches[2]
  $octets = @()
  for ($i = 6; $i -ge 0; $i -= 2) { $octets += [Convert]::ToByte($ipHex.Substring($i, 2), 16) }
  return (($octets -join '.') + ':' + [Convert]::ToInt32($portHex, 16))
}

$stateNames = @{ '01'='ESTABLISHED'; '02'='SYN_SENT'; '03'='SYN_RECV'; '04'='FIN_WAIT1';
                 '05'='FIN_WAIT2'; '06'='TIME_WAIT'; '07'='CLOSE'; '08'='CLOSE_WAIT';
                 '09'='LAST_ACK'; '0A'='LISTEN'; '0B'='CLOSING' }

if (-not $OutDir) {
  $here = if ($PSScriptRoot) { $PSScriptRoot } else { (Get-Location).Path }
  $OutDir = Join-Path (Split-Path $here -Parent) 'observations'
}
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$raw   = Join-Path $OutDir "raw-$stamp.txt"
$csv   = Join-Path $OutDir "connections-$stamp.csv"
"# passive anti-cheat observation, started $(Get-Date -Format o)" | Set-Content $raw -Encoding UTF8
"timestamp,local,remote,state" | Set-Content $csv -Encoding UTF8

$pidG = Guest "pidof $Pkg"
Write-Host "CODM pid: $pidG"

for ($i = 1; $i -le $Samples; $i++) {
  $ts = Get-Date -Format 'HH:mm:ss'

  $tcp = Guest "cat /proc/net/tcp /proc/net/tcp6 2>/dev/null | grep -v 'local_address'"
  # toybox find has no -printf; ls -lR gives names, sizes and mtimes reliably.
  # No pipes or redirects inside the guest - they corrupt across repeated calls.
  $pandora = Guest "ls -lR $Pandora"
  $proc = Guest "grep -E 'VmRSS|Threads' /proc/$pidG/status 2>/dev/null"

  @("=== SAMPLE $i @ $ts ===", "--- proc ---", $proc, "--- Pandora ---", $pandora, "--- tcp ---", $tcp, "") |
    Add-Content $raw -Encoding UTF8

  $unique = @{}
  foreach ($line in ($tcp -split "`n")) {
    $f = $line -split '\s+'
    if ($f.Count -lt 10) { continue }
    $local  = Convert-HexAddr $f[1]
    $remote = Convert-HexAddr $f[2]
    $st     = $f[3]
    $key = "$local|$remote|$st"
    if ($unique.ContainsKey($key)) { continue }
    $unique[$key] = $true
    $state = if ($stateNames.ContainsKey($st)) { $stateNames[$st] } else { $st }
    '{0},{1},{2},{3}' -f $ts, $local, $remote, $state | Add-Content $csv -Encoding UTF8
  }
  $pandoraLines = @($pandora -split "`n" | Where-Object { $_ })
  Write-Host ("sample {0}/{1} - {2} unique sockets, {3} Pandora files" -f $i, $Samples, $unique.Count, $pandoraLines.Count)
  if ($i -lt $Samples) { Start-Sleep -Seconds $IntervalSeconds }
}

Write-Host ""
Write-Host "raw evidence : $raw"
Write-Host "endpoints    : $csv"
Write-Host "Nothing was modified. Review the CSV for endpoints and the raw file for Pandora changes."
