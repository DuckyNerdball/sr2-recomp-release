# Saints Row 2 recomp: one test run. Rebuilds if sources changed, launches the
# game, waits, screenshots the window, stops it, and summarises the log.
#
#   .\Run-SR2.ps1                 90-second run
#   .\Run-SR2.ps1 -Secs 300       longer run
#   .\Run-SR2.ps1 -AddMissing     also append newly seen unregistered functions
#                                 to the manifest (rerun to rebuild with them)
#   .\Run-SR2.ps1 -Keep           leave the game running afterwards
#   .\Run-SR2.ps1 -NoBuild        skip the rebuild
#   .\Run-SR2.ps1 -Sdk            rebuild the ReXGlue SDK first (after editing tools\rexglue-sdk)
# Output: logs\run_<time>.log, logs\shot_<time>.png, logs\last_summary.txt

param([int]$Secs = 90, [switch]$AddMissing, [switch]$Keep, [switch]$NoBuild, [switch]$Sdk, [int]$Scale = 0, [int]$ScaleX = 2, [int]$ScaleY = 2, [string[]]$GameArgs = @())

$ErrorActionPreference = 'Stop'
$Root = $PSScriptRoot
$Proj = Join-Path $Root 'sr2-recomp'
$Bld  = Join-Path $Proj 'out\build\win-amd64-release'
$Exe  = Join-Path $Bld 'sr2.exe'
$Logs = Join-Path $Root 'logs'
$Manifest = Join-Path $Proj 'sr2_manifest.toml'
$Llvm = 'C:\Program Files\LLVM\bin'
if (Test-Path $Llvm) { $env:PATH = "$Llvm;$env:PATH" }
. (Join-Path $Root 'SR2-BuildGuard.ps1')
New-Item -ItemType Directory -Force $Logs | Out-Null

Get-Process sr2 -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500

if ($Sdk) {
    Write-Host 'Rebuilding the SDK...' -ForegroundColor Cyan
    $sdkDir = Join-Path $Root 'tools\rexglue-sdk'
    $sLog = Join-Path $Logs 'sdk_build.log'
    $ErrorActionPreference = 'Continue'
    Push-Location $sdkDir
    & cmake --build out/build/win-amd64 --config Release 2>&1 | ForEach-Object { "$_" } | Out-File $sLog -Encoding utf8
    $code = $LASTEXITCODE
    if ($code -eq 0) {
        & cmake --install out/build/win-amd64 --config Release --prefix out/install/win-amd64 2>&1 | ForEach-Object { "$_" } | Out-File $sLog -Append -Encoding utf8
        $code = $LASTEXITCODE
    }
    Pop-Location
    $ErrorActionPreference = 'Stop'
    if ($code -ne 0) {
        Write-Host "SDK build failed (exit $code). From $sLog :" -ForegroundColor Red
        Get-Content $sLog | Where-Object { $_ -match 'error|FAILED' } | Select-Object -First 25
        exit 1
    }
    # The game copies the SDK DLLs only when it relinks, so copy them here too.
    Copy-Item (Join-Path $sdkDir 'out\install\win-amd64\bin\*.dll') $Bld -Force
}
if (-not $NoBuild) {
    Write-Host 'Building...' -ForegroundColor Cyan
    $bLog = Join-Path $Logs 'build.log'
    if (-not (Test-SR2Toolchain $Root)) { exit 1 }
    $ErrorActionPreference = 'Continue'
    & cmake --build $Bld 2>&1 | ForEach-Object { "$_" } | Out-File $bLog -Encoding utf8
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code -ne 0) {
        Write-Host "Build failed (exit $code). Last lines of $bLog :" -ForegroundColor Red
        Get-Content $bLog | Where-Object { $_ -match 'error|FAILED|Unresolved' } | Select-Object -First 25
        exit 1
    }
    if (-not (Test-SR2Toolchain $Root)) { exit 1 }   # a reconfigure during the build can switch it
}
if (-not (Test-Path $Exe)) { Write-Host "No sr2.exe. Run Setup-SR2Recomp.ps1 first." -ForegroundColor Red; exit 1 }

$stamp  = Get-Date -Format 'yyyyMMdd_HHmmss'
$runLog = Join-Path $Logs "run_$stamp.log"
$shot   = Join-Path $Logs "shot_$stamp.png"
$argList = @("--game_data_root=`"$(Join-Path $Root 'extracted')`"", '--fullscreen=false', '--log_flush_interval=1', "--log_file=`"$runLog`"") + $GameArgs
# Same fast path as Play.cmd (2026-12-04): RTV with the stencil-clear workaround, and no
# per-frame page-state refresh. Set $env:SR2_PATH='rov' for the slow, accurate path.
if (-not ($GameArgs -match 'render_target_path_d3d12')) {
    $rtPath = if ($env:SR2_PATH) { $env:SR2_PATH } else { 'rtv' }
    if ($rtPath -eq 'rtv' -and -not $env:SR2_SKIP_STCLEAR -and -not $env:SR2_STCLEAR_1X) { $env:SR2_STCLEAR_1X = '1' }
    $argList += "--render_target_path_d3d12=$rtPath"
}
if (-not ($GameArgs -match 'clear_memory_page_state')) { $argList += '--clear_memory_page_state=false' }
# Picture: 2x horizontal, 1x vertical internal resolution by default (-ScaleX / -ScaleY), or
# -Scale N for both. FXAA, 16x anisotropic filtering. Measured in the open city on an RTX 4070,
# ROV path, V-Sync off in the game options (2026-11-29): 3x3 = 20 fps, 2x2 = 41 fps.
if (-not ($GameArgs -match 'resolution_scale')) {
    if ($Scale -gt 0) { $argList += "--resolution_scale=$Scale" }
    else { $argList += "--draw_resolution_scale_x=$ScaleX"; $argList += "--draw_resolution_scale_y=$ScaleY" }
}
# Anti-aliasing: $env:SR2_AA = none (default), fxaa or fxaa_extreme, as in Play.cmd.
if (-not ($GameArgs -match 'swap_post_effect')) { $argList += '--swap_post_effect=' + $(if ($env:SR2_AA) { $env:SR2_AA } else { 'none' }) }
if (-not $env:SR2_GRADING) { $env:SR2_GRADING = '3' }
if (-not ($GameArgs -match 'anisotropic_override')) { $argList += '--anisotropic_override=5' }
Write-Host "Running for $Secs s..." -ForegroundColor Cyan
$p = Start-Process $Exe -ArgumentList $argList -WorkingDirectory $Bld -PassThru

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class SrWin {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
}
'@
[void][SrWin]::SetProcessDPIAware()
function Shot($path) {
    try {
        $p.Refresh(); $h = $p.MainWindowHandle
        if ($h -eq [IntPtr]::Zero) { return $false }
        $r = New-Object SrWin+RECT
        if (-not [SrWin]::GetWindowRect($h, [ref]$r)) { return $false }
        $w = $r.R - $r.L; $hh = $r.B - $r.T
        if ($w -le 0 -or $hh -le 0) { return $false }
        $bmp = New-Object System.Drawing.Bitmap $w, $hh
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        # PrintWindow asks the game window for its own contents (2 = include the D3D
        # surface). A screen copy would capture whatever window is in front of it.
        $hdc = $g.GetHdc()
        $ok = [SrWin]::PrintWindow($h, $hdc, 2)
        $g.ReleaseHdc($hdc)
        if ($ok) { $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png) }
        $g.Dispose(); $bmp.Dispose(); return $ok
    } catch { return $false }
}

$sw = [Diagnostics.Stopwatch]::StartNew()
while ($sw.Elapsed.TotalSeconds -lt $Secs -and -not $p.HasExited) { Start-Sleep -Seconds 1 }
$exited = $p.HasExited
$exitCode = if ($exited) { $p.ExitCode } else { $null }
$gotShot = if (-not $exited) { Shot $shot } else { $false }
if (-not $exited -and -not $Keep) { Stop-Process -Id $p.Id -Force }

# --- Summary -----------------------------------------------------------------
$lines = if (Test-Path $runLog) { Get-Content $runLog } else { @() }
$known = @{}
foreach ($m in [regex]::Matches((Get-Content $Manifest -Raw), '(?m)^\s*(0x[0-9A-Fa-f]{8})\s*=')) { $known[$m.Groups[1].Value.ToUpper()] = 1 }
$missing = [ordered]@{}
foreach ($l in $lines) {
    $m = [regex]::Match($l, 'unregistered function at guest address (0x[0-9A-Fa-f]{8}) \(from lr (0x[0-9A-Fa-f]{8})\)')
    if ($m.Success) {
        $a = '0x' + $m.Groups[1].Value.Substring(2).ToUpper()
        if (-not $missing.Contains($a)) { $missing[$a] = $m.Groups[2].Value }
    }
}
$new = @($missing.Keys | Where-Object { -not $known.ContainsKey($_.ToUpper()) })
$errs = $lines | Where-Object { $_ -match '\[(error|critical)\]' } | ForEach-Object { ($_ -replace '^\[[^\]]+\] ', '') -replace '\[t\d+\] ', '' } | Group-Object | Sort-Object Count -Descending

$out = @()
$out += "Run $stamp  ($([int]$sw.Elapsed.TotalSeconds) s)"
$out += "Args: $($argList -join ' ')"
$out += if ($exited) { "Process EXITED on its own, exit code $exitCode" } else { "Process still running at the end (no crash)" }
$out += "Log lines: $($lines.Count)   Screenshot: $(if ($gotShot) { $shot } else { 'none' })"
$out += "Unregistered functions: $($missing.Count) seen, $($new.Count) not yet in the manifest"
foreach ($a in $new) { $out += "   $a  (from lr $($missing[$a]))" }
$out += "Distinct error lines: $(@($errs).Count)"
foreach ($e in ($errs | Select-Object -First 15)) { $out += ("   x{0,-5} {1}" -f $e.Count, $e.Name) }
$out += '--- last 25 log lines ---'
$out += ($lines | Select-Object -Last 25)
$out | Set-Content (Join-Path $Logs 'last_summary.txt') -Encoding utf8
$out | Select-Object -First (8 + $new.Count + [Math]::Min(15, @($errs).Count)) | ForEach-Object { Write-Host $_ }

if ($AddMissing -and $new.Count -gt 0) {
    $raw = Get-Content $Manifest -Raw
    $lastTable = [regex]::Matches($raw, '(?m)^\[+([^\]]+)\]+\s*$') | Select-Object -Last 1
    if (-not $lastTable -or $lastTable.Groups[1].Value -ne 'entrypoint.functions') {
        Write-Host 'Manifest does not end with [entrypoint.functions]; not adding automatically.' -ForegroundColor Yellow
    } else {
        $add = "`n# Unregistered indirect-call targets from run $stamp (added by Run-SR2.ps1 -AddMissing).`n"
        foreach ($a in $new) { $add += "$a = { name = `"sub_$($a.Substring(2))`" }`n" }
        [IO.File]::AppendAllText($Manifest, $add)
        Write-Host "Added $($new.Count) function(s) to the manifest. Run again to rebuild with them." -ForegroundColor Green
    }
}
