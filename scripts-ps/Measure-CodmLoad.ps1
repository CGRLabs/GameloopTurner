#Requires -Version 5.1
<#
.SYNOPSIS
  Read-only load snapshot for GameLoop + CODM. Writes one CSV row per run.

.DESCRIPTION
  Captures the host side (CPU per process, GPU 3D, memory, commit) and the guest
  side (free RAM, CODM RSS/CPU, render buffer size, vsync period) so that any
  change can be A/B'd against a number instead of a feeling.

  Writes NOTHING to the registry, the database or the game. Safe to run while
  playing. Run it before a change, apply one change, run it again, compare.

  Auto-discovers the install via the GameLoopService image path, so it works on
  machines with a different drive letter or GameLoop version.

.PARAMETER SampleSeconds
  Window used to compute per-process CPU deltas. Default 3.

.PARAMETER OutDir
  Where the CSV lives. Defaults to .\measurements next to this script.

.PARAMETER NoCsv
  Print the table only; do not append a row.

.EXAMPLE
  .\Measure-CodmLoad.ps1
  .\Measure-CodmLoad.ps1 -SampleSeconds 10
#>
[CmdletBinding()]
param(
  [int]$SampleSeconds = 3,
  [string]$OutDir,
  [switch]$NoCsv
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$Pkg = 'com.activision.callofduty.shooter'

# ---------------------------------------------------------------- discovery

function Get-GameLoopRoot {
  $svc = Get-CimInstance Win32_Service -Filter "Name LIKE 'GameLoop%'" -ErrorAction SilentlyContinue |
         Where-Object { $_.PathName -match 'GameLoopService\.exe' } |
         Select-Object -First 1
  if ($svc -and $svc.PathName -match '"?([A-Za-z]:\\[^"]*?)\\GameLoopService\.exe') {
    return $Matches[1]
  }
  foreach ($d in (Get-PSDrive -PSProvider FileSystem).Root) {
    $p = Join-Path $d 'Program Files\Tencent\GameLoop\Application'
    if (Test-Path -LiteralPath $p) { return $p }
  }
  return $null
}

function Get-AdbPath {
  param([string]$Root)
  if ($Root) {
    $adb = Get-ChildItem -LiteralPath $Root -Filter adb.exe -Recurse -Depth 2 -ErrorAction SilentlyContinue |
           Select-Object -First 1
    if ($adb) { return $adb.FullName }
  }
  $cmd = Get-Command adb.exe -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  return $null
}

$root = Get-GameLoopRoot
$adb  = Get-AdbPath -Root $root
if (-not $adb) { throw 'adb.exe not found. Pass the GameLoop install path or add adb to PATH.' }

# first non-"unauthorized" device
$devices = & $adb devices 2>$null | Select-Object -Skip 1 | Where-Object { $_ -match '\sdevice$' }
$serial  = ($devices | Select-Object -First 1) -split '\s+' | Select-Object -First 1
if (-not $serial) { throw 'No authorised ADB device. Start GameLoop and launch CODM first.' }

function Invoke-Guest {
  param([string]$Command)
  $out = & $adb -s $serial shell $Command 2>$null
  return ($out -join "`n").Trim()
}

# ------------------------------------------------------------------ host

function Get-HostCpuTotal {
  try {
    (Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -ErrorAction Stop |
      Where-Object Name -eq '_Total').PercentProcessorTime
  } catch { $null }
}

function Get-Gpu3D {
  try {
    $s = (Get-Counter '\GPU Engine(*)\Utilization Percentage' -ErrorAction Stop).CounterSamples |
         Where-Object { $_.InstanceName -like '*engtype_3d*' }
    if (-not $s) { return $null }
    [math]::Round(($s | Measure-Object CookedValue -Sum).Sum, 1)
  } catch { $null }
}

function Get-ProcCpuDelta {
  param([int]$Seconds)
  $names = @('glaboxheadless','gameloopemulator','dwm')
  $before = @{}
  foreach ($p in Get-Process -ErrorAction SilentlyContinue) {
    if (-not ($names -contains $p.Name.ToLower())) { continue }
    try {
      $t = $p.TotalProcessorTime
      if ($null -ne $t) { $before[$p.Id] = $t.TotalSeconds }
    } catch { }
  }
  Start-Sleep -Seconds $Seconds
  $cores = [Environment]::ProcessorCount
  $res = @{}
  foreach ($p in Get-Process -ErrorAction SilentlyContinue) {
    $key = $p.Name.ToLower()
    if (-not ($names -contains $key)) { continue }
    if (-not $before.ContainsKey($p.Id)) { continue }
    try {
      $t = $p.TotalProcessorTime
      if ($null -eq $t) { continue }
      $delta = $t.TotalSeconds - $before[$p.Id]
    } catch { continue }
    $pct = [math]::Round(($delta / $Seconds / $cores) * 100, 1)
    if (-not $res.ContainsKey($key)) { $res[$key] = 0 }
    $res[$key] = [math]::Round($res[$key] + $pct, 1)
  }
  return $res
}

$os  = Get-CimInstance Win32_OperatingSystem
$mem = Get-CimInstance Win32_PerfFormattedData_PerfOS_Memory -ErrorAction SilentlyContinue

$procDelta = Get-ProcCpuDelta -Seconds $SampleSeconds

# dwm's TotalProcessorTime is not readable on some builds; fall back to perf data.
if (-not $procDelta.ContainsKey('dwm')) {
  try {
    $d = Get-CimInstance Win32_PerfFormattedData_PerfProc_Process -Filter "Name='dwm'" -ErrorAction Stop |
         Select-Object -First 1
    if ($d) { $procDelta['dwm'] = [math]::Round($d.PercentProcessorTime / [Environment]::ProcessorCount, 1) }
  } catch { }
}
$hostCpu   = Get-HostCpuTotal
$gpu       = Get-Gpu3D
$freeGb    = [math]::Round($os.FreePhysicalMemory / 1MB, 2)
$commitGb  = if ($mem) { [math]::Round(($mem.CommittedBytes) / 1GB, 2) } else { $null }
$commitLim = [math]::Round($os.TotalVirtualMemorySize / 1MB, 2)

$reg = Get-ItemProperty 'HKCU:\Software\Tencent\GameLoop\Settings\Common' -ErrorAction SilentlyContinue
$coresCfg = if ($reg) { $reg.PerformanceCpuCoreNum } else { $null }
$ramCfg   = if ($reg) { $reg.PerformanceMemoryGb }  else { $null }

# ----------------------------------------------------------------- guest

$pidGuest = Invoke-Guest "pidof $Pkg"
$running  = [bool]($pidGuest -match '^\d+$')

$gTotal = $gAvail = $gSwap = $codmRss = $codmCpu = $renderW = $renderH = $vsync = $null

if ($running) {
  $mi = Invoke-Guest "grep -E 'MemTotal|MemAvailable' /proc/meminfo"
  foreach ($line in ($mi -split "`n")) {
    if ($line -match 'MemTotal:\s+(\d+)')     { $gTotal = [int]$Matches[1] }
    if ($line -match 'MemAvailable:\s+(\d+)') { $gAvail = [int]$Matches[1] }
  }
  $rss = Invoke-Guest "grep VmRSS /proc/$pidGuest/status"
  if ($rss -match 'VmRSS:\s+(\d+)') { $codmRss = [int]$Matches[1] }

  # top columns: PID USER PR NI VIRT RES SHR S %CPU ...  -> %CPU is the 9th
  $cpuLine = Invoke-Guest "top -n 1 -b -p $pidGuest | grep -E '^ *$pidGuest '"
  if ($cpuLine -match '^\s*\d+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+([\d.]+)') { $codmCpu = [double]$Matches[1] }

  # Scope to the CODM layer: the generic first match would return the launcher's
  # surface, and some layers report geomBufferSize=[0 0 -1 -1].
  $sf = Invoke-Guest "dumpsys SurfaceFlinger | grep -A6 'activision' | grep -m1 -E 'geomBufferSize=\[0 0 [0-9]+ [0-9]+\]'"
  if ($sf -notmatch 'geomBufferSize') {
    $sf = Invoke-Guest "dumpsys SurfaceFlinger | grep -m1 -E 'geomBufferSize=\[0 0 [0-9]+ [0-9]+\]'"
  }
  if ($sf -match 'geomBufferSize=\[0 0 (\d+) (\d+)\]') { $renderW = [int]$Matches[1]; $renderH = [int]$Matches[2] }

  $vs = Invoke-Guest "dumpsys SurfaceFlinger | grep -m1 'VSYNC period'"
  if ($vs -match 'VSYNC period:\s+(\d+)') { $vsync = [int]$Matches[1] }
}

$row = [ordered]@{
  Timestamp      = (Get-Date -Format 'yyyy-MM-dd HH:mm:ss')
  HostCpuPct     = $hostCpu
  VmProcPct      = $procDelta['glaboxheadless']
  EmuProcPct     = $procDelta['gameloopemulator']
  DwmPct         = $procDelta['dwm']
  Gpu3DPct       = $gpu
  HostFreeGB     = $freeGb
  CommitGB       = $commitGb
  CommitLimitGB  = $commitLim
  VmCoresCfg     = $coresCfg
  VmRamGbCfg     = $ramCfg
  CodmRunning    = $running
  GuestTotalKB   = $gTotal
  GuestAvailKB   = $gAvail
  CodmRssKB      = $codmRss
  CodmCpuPct     = $codmCpu
  RenderW        = $renderW
  RenderH        = $renderH
  VsyncNs        = $vsync
}

# ----------------------------------------------------------------- output

$row.GetEnumerator() | ForEach-Object {
  $v = $_.Value
  if ($null -eq $v -or "$v" -eq '') { $v = '-' }
  "{0,-14} {1}" -f $_.Key, $v
}

if (-not $NoCsv) {
  if (-not $OutDir) {
    $here = if ($PSScriptRoot) { $PSScriptRoot } else { (Get-Location).Path }
    $OutDir = Join-Path $here 'measurements'
  }
  New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
  $csv = Join-Path $OutDir 'codm-load.csv'
  [pscustomobject]$row | Export-Csv -Path $csv -Append -NoTypeInformation -Encoding UTF8
  Write-Host "`nappended to $csv"
}
