#Requires -Version 5.1
<#
.SYNOPSIS
  Read-only diagnosis of GameLoop/CODM performance limiters. Changes nothing.

.DESCRIPTION
  Answers "what is actually holding this machine back?" instead of guessing:

    1. Virtualisation mode  - is the VM on VT-x, or on WHPX/NEM (slower)?
    2. VBS / Memory Integrity - the usual reason VT-x is unavailable
    3. Resource balance     - host saturated vs guest idle
    4. Memory pressure      - is there room to give the VM more?
    5. USB selective suspend - matters for USB-tethered networking
    6. Oversampling         - render buffer vs display window, if CODM runs

  Portable: discovers the install from the service path, no hardcoded drive
  letters or versions. Safe on other people's machines.

.PARAMETER SkipGuest
  Host-only checks. Use when the emulator is not running.

.EXAMPLE
  .\Get-EmulatorDiagnosis.ps1
#>
[CmdletBinding()]
param([switch]$SkipGuest)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$Pkg = 'com.activision.callofduty.shooter'
$findings = New-Object System.Collections.Generic.List[object]

function Add-Finding {
  param([string]$Area, [string]$State, [string]$Detail, [string]$Advice)
  $findings.Add([pscustomobject]@{ Area = $Area; State = $State; Detail = $Detail; Advice = $Advice })
}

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

# --------------------------------------------------- 1 & 2: virtualisation

$vbs = $null
try {
  $vbs = Get-CimInstance -Namespace root\Microsoft\Windows\DeviceGuard -ClassName Win32_DeviceGuard -ErrorAction Stop
} catch { }

$hvci = $false
if ($vbs -and $vbs.SecurityServicesRunning -contains 2) { $hvci = $true }

$bcd = $null
try {
  $bcdOut = & "$env:SystemRoot\System32\bcdedit.exe" /enum '{current}' 2>$null
  if ($bcdOut -match 'hypervisorlaunchtype\s+(\w+)') { $bcd = $Matches[1] }
} catch { }

# newest VBox log tells us which engine the VM actually used
$nem = $null; $vtx = $null; $logPath = $null
if ($root) {
  # $root is ...\GameLoop\Application\<version>; logs live in ...\GameLoop\Image\Logs
  $logDir = Join-Path $root '..\..\Image\Logs'
  $logs = Get-ChildItem -LiteralPath $logDir -Filter 'VBox*.log' -ErrorAction SilentlyContinue |
          Sort-Object LastWriteTime -Descending | Select-Object -First 1
  if ($logs) {
    $logPath = $logs.FullName
    $txt = Get-Content -LiteralPath $logPath -TotalCount 4000 -ErrorAction SilentlyContinue
    $nem = [bool]($txt -match 'UseNEMInstead\s+<integer> = 0x0000000000000001')
    $vtx = [bool]($txt -match 'HM: Using (VT-x|AMD-V)')
  }
}

if ($vbs -and $vbs.VirtualizationBasedSecurityStatus -eq 2) {
  $engine = if ($nem) { 'WHPX / NEM' } elseif ($vtx) { 'native VT-x' } else { 'unknown' }
  Add-Finding 'Virtualisation' 'NOTICE' `
    "VBS running (HVCI=$hvci); VM engine = $engine" `
    'If engine is WHPX, disabling VBS would let VirtualBox use VT-x. Security trade-off; your call.'
} else {
  Add-Finding 'Virtualisation' 'OK' 'VBS not running' 'Nothing to do.'
}

# ------------------------------------------------------- 3 & 4: resources

$os   = Get-CimInstance Win32_OperatingSystem
$cores = [Environment]::ProcessorCount
$phys  = (Get-CimInstance Win32_Processor).NumberOfCores
$freeGb = [math]::Round($os.FreePhysicalMemory / 1MB, 2)
$totalGb = [math]::Round($os.TotalVisibleMemorySize / 1MB, 2)
$commitGb = [math]::Round((Get-Counter '\Memory\Committed Bytes').CounterSamples[0].CookedValue / 1GB, 2)
$commitLim = [math]::Round($os.TotalVirtualMemorySize / 1MB, 2)

$reg = Get-ItemProperty 'HKCU:\Software\Tencent\GameLoop\Settings\Common' -ErrorAction SilentlyContinue
$vmCores = if ($reg) { $reg.PerformanceCpuCoreNum } else { $null }
$vmRam   = if ($reg) { $reg.PerformanceMemoryGb } else { $null }

Add-Finding 'Resources' 'INFO' `
  ("Host {0:N1} GB total, {1:N1} GB free; committed {2:N1}/{3:N1} GB; {4} physical cores / {5} threads" -f $totalGb,$freeGb,$commitGb,$commitLim,$phys,$cores) `
  ("VM allocated {0} vCPU / {1} GB" -f $vmCores, $vmRam)

if ($freeGb -lt 4) {
  Add-Finding 'Memory' 'WARNING' "$freeGb GB free on host" 'Do NOT raise VM RAM; the host would start paging. Close background apps instead.'
} else {
  Add-Finding 'Memory' 'OK' "$freeGb GB free on host" 'Headroom exists, but raising VM RAM rarely helps — check guest free RAM first.'
}

if ($vmCores -ge $phys) {
  Add-Finding 'CPU' 'NOTICE' "$vmCores vCPU on $phys physical cores" 'Every physical core is a vCPU, so host-side work (ANGLE, DWM) shares SMT siblings. Try one fewer as an A/B.'
} else {
  Add-Finding 'CPU' 'OK' "$vmCores vCPU on $phys physical cores" 'A core is left for the host.'
}

# ------------------------------------------------- 5: USB selective suspend

$usb = $null
try {
  $q = powercfg /q SCHEME_CURRENT 2>$null
  $idx = $q | Select-String -Pattern 'USB selective suspend setting' -Context 0,8
  if ($idx -and $idx.ToString() -match 'Current AC Power Setting Index:\s+0x([0-9a-fA-F]+)') {
    $usb = [Convert]::ToInt32($Matches[1], 16)
  }
} catch { }

if ($usb -eq 1) {
  Add-Finding 'USB suspend' 'NOTICE' 'Enabled on AC' 'If you tether over USB, disabling it removes a cause of latency spikes.'
} elseif ($usb -eq 0) {
  Add-Finding 'USB suspend' 'OK' 'Disabled on AC' 'Nothing to do.'
}

# --------------------------------------------------------- 6: oversampling

if (-not $SkipGuest -and $root) {
  $adb = Get-ChildItem -LiteralPath $root -Filter adb.exe -Recurse -Depth 2 -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($adb) {
    $dev = & $adb.FullName devices 2>$null | Select-Object -Skip 1 | Where-Object { $_ -match '\sdevice$' }
    $serial = ($dev | Select-Object -First 1) -split '\s+' | Select-Object -First 1
    if ($serial) {
      $pidG = (& $adb.FullName -s $serial shell "pidof $Pkg" 2>$null) -join ''
      if ($pidG -match '^\d+') {
        $mi = (& $adb.FullName -s $serial shell "grep -E 'MemTotal|MemAvailable' /proc/meminfo" 2>$null) -join "`n"
        $gt = $null; $ga = $null
        if ($mi -match 'MemTotal:\s+(\d+)')     { $gt = [int]$Matches[1] }
        if ($mi -match 'MemAvailable:\s+(\d+)') { $ga = [int]$Matches[1] }
        if ($gt -and $ga) {
          $usedPct = [math]::Round((($gt - $ga) / $gt) * 100, 0)
          Add-Finding 'Guest RAM' 'INFO' ("{0:N0} MB of {1:N0} MB in use ({2}%)" -f (($gt-$ga)/1KB), ($gt/1KB), $usedPct) `
            'If this is well under 100%, the guest does not need more RAM.'
        }
        $sf = (& $adb.FullName -s $serial shell "dumpsys SurfaceFlinger | grep -A6 'activision' | grep -m1 -E 'geomBufferSize=\[0 0 [0-9]+ [0-9]+\]'" 2>$null) -join ''
        if ($sf -match 'geomBufferSize=\[0 0 (\d+) (\d+)\]') {
          $rw = [int]$Matches[1]; $rh = [int]$Matches[2]
          $ratio = [math]::Round(($rw * $rh) / (916 * 515), 1)
          Add-Finding 'Oversampling' $(if ($ratio -gt 4) { 'NOTICE' } else { 'OK' }) `
            "renders ${rw}x${rh} into a 916x515 window (~${ratio}x)" `
            'Higher tiers cost host CPU in the copy/blit path. A/B one tier down and measure.'
        }
      } else {
        Add-Finding 'Guest' 'INFO' 'CODM not running' 'Launch it to include guest and oversampling checks.'
      }
    }
  }
}

# ---------------------------------------------------------------- output

$order = @{ 'WARNING' = 0; 'NOTICE' = 1; 'OK' = 2; 'INFO' = 3 }
foreach ($f in ($findings | Sort-Object { $order[$_.State] })) {
  Write-Host ("[{0}] {1}" -f $f.State, $f.Area)
  Write-Host ("        {0}" -f $f.Detail)
  if ($f.Advice) { Write-Host ("        -> {0}" -f $f.Advice) }
}

$warn   = ($findings | Where-Object State -eq 'WARNING').Count
$notice = ($findings | Where-Object State -eq 'NOTICE').Count
Write-Host ""
Write-Host ("{0} warning(s), {1} notice(s). Read-only: nothing was changed." -f $warn, $notice)
if ($logPath) { Write-Host "Engine evidence: $logPath" }
