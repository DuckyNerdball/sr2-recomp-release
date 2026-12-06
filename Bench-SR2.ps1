# Saints Row 2 recomp: A/B frame-rate benchmark. Each candidate boots hands-off into the
# saved game (SR2_AUTOCONTINUE), runs uncapped with V-Sync off at 1x on the fast path, and
# the build logs its average FPS every 5 s. The table at the end is the mean of the samples
# after the save has loaded. Leave the controller alone while it runs.
#
#   .\Bench-SR2.ps1              all candidates (about 75 s each)
#   .\Bench-SR2.ps1 -Only "0,3"

param([string]$Only = '', [int]$Secs = 100, [int]$Warm = 40)
$ErrorActionPreference = 'Stop'
$Root = $PSScriptRoot
$Bld  = Join-Path $Root 'sr2-recomp\out\build\win-amd64-release'
$Exe  = Join-Path $Bld 'sr2.exe'
$Out  = Join-Path $Root 'logs\bench'
New-Item -ItemType Directory -Force $Out | Out-Null
$Pick = @($Only -split '[,; ]+' | Where-Object { $_ -ne '' } | ForEach-Object { [int]$_ })
$Llvm = 'C:\Program Files\LLVM\bin'; if (Test-Path $Llvm) { $env:PATH = "$Llvm;$env:PATH" }
. (Join-Path $Root 'SR2-BuildGuard.ps1')
if (-not (Test-SR2Toolchain $Root)) { exit 1 }
Get-Process sr2 -ErrorAction SilentlyContinue | Stop-Process -Force
Write-Host 'Building...' -ForegroundColor Cyan
$ErrorActionPreference = 'Continue'
& cmake --build $Bld 2>&1 | ForEach-Object { "$_" } | Out-File (Join-Path $Root 'logs\build.log') -Encoding utf8
if ($LASTEXITCODE -ne 0) { Write-Host 'Build failed:' -ForegroundColor Red; Get-Content (Join-Path $Root 'logs\build.log') | Where-Object { $_ -match 'error|FAILED' } | Select-Object -First 25; exit 1 }
$ErrorActionPreference = 'Stop'
if (-not (Test-SR2Toolchain $Root)) { exit 1 }   # a reconfigure during the build can switch it

# Round 2 (2026-11-30). Round 1 found --clear_memory_page_state=false worth +60 % (41 -> 66
# in game); it is now part of every run. Round 1 losers: d3d12_submit_on_primary_buffer_end,
# primitive_processor_cache_min_indices, execute_unclipped_draw_vs_on_cpu, no FXAA.
# Round 3 (2026-12-04): the proper stencil clear (SR2_STCLEAR_1X) replaces the skip, and
# SR2_PROF=1 logs where the GPU command thread spends each frame. dd = draw distance.
$s2 = @('--draw_resolution_scale_x=2', '--draw_resolution_scale_y=2')
# Round 4 (2026-12-04): reflection cube map throttle. cube = faces redrawn per frame (the
# game does all 6). Scenes differ between runs, so read the "SR2 PROF" lines (draws per
# frame and ms) in each log, not just the FPS column.
# Round 6 (2026-12-04): counting run. Reflection throttle dropped (round 5: ~4 %). "SR2 PROF2"
# lines say how long the GPU command thread sits idle and what kind of work each draw is.
# PLAY during it: drive around the city.
$tests = @(
    @{ n = 0; name = 'r6_1x_count';  args = @() },
    @{ n = 1; name = 'r6_2x2_count'; args = $s2 }
)
if ($Pick.Count) { $tests = $tests | Where-Object { $Pick -contains $_.n } }

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class SrWinB {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
}
'@
[void][SrWinB]::SetProcessDPIAware()
function Shot($proc, $path) {
    try {
        $proc.Refresh(); $h = $proc.MainWindowHandle
        if ($h -eq [IntPtr]::Zero) { return }
        $r = New-Object SrWinB+RECT
        if (-not [SrWinB]::GetWindowRect($h, [ref]$r)) { return }
        $bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $hdc = $g.GetHdc(); [void][SrWinB]::PrintWindow($h, $hdc, 2); $g.ReleaseHdc($hdc)
        $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()
    } catch {}
}

$env:SR2_AUTOCONTINUE = '1'; $env:SR2_FPS_LOG = '1'; $env:SR2_FPS_CAP = '0'; $env:SR2_FPS = '1'
$results = @()
foreach ($t in $tests) {
    Get-Process sr2 -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep -Milliseconds 700
    if ($t.skip) { $env:SR2_SKIP_STCLEAR = '1'; Remove-Item Env:SR2_STCLEAR_1X -ErrorAction SilentlyContinue }
    else { $env:SR2_STCLEAR_1X = '1'; Remove-Item Env:SR2_SKIP_STCLEAR -ErrorAction SilentlyContinue }
    if ($t.cube) { $env:SR2_CUBE_FACES = $t.cube } else { Remove-Item Env:SR2_CUBE_FACES -ErrorAction SilentlyContinue }
    if ($t.ab) { $env:SR2_CUBE_AB = $t.ab } else { Remove-Item Env:SR2_CUBE_AB -ErrorAction SilentlyContinue }
    if ($t.dd) { $env:SR2_DRAW_DIST = $t.dd } else { Remove-Item Env:SR2_DRAW_DIST -ErrorAction SilentlyContinue }
    $env:SR2_PROF = '1'
    $tag = '{0}_{1}' -f $t.n, $t.name
    $log = Join-Path $Out "$tag.log"
    Remove-Item $log -ErrorAction SilentlyContinue
    $a = @("--game_data_root=`"$(Join-Path $Root 'extracted')`"", '--fullscreen=false', '--log_flush_interval=1',
           "--log_file=`"$log`"", '--render_target_path_d3d12=rtv', '--draw_resolution_scale_x=1',
           '--draw_resolution_scale_y=1', '--clear_memory_page_state=false', '--vsync=false', '--swap_post_effect=none', '--anisotropic_override=5') + $t.args
    Write-Host ("[{0}] {1}  {2}" -f $t.n, $t.name, ($t.args -join ' ')) -ForegroundColor Cyan
    $p = Start-Process $Exe -ArgumentList $a -WorkingDirectory $Bld -PassThru
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $Secs -and -not $p.HasExited) { Start-Sleep -Milliseconds 500 }
    $early = $p.HasExited
    if (-not $early) { Shot $p (Join-Path $Out "$tag.png"); Stop-Process -Id $p.Id -Force }
    Start-Sleep -Milliseconds 800
    $fps = @()
    if (Test-Path $log) {
        $t0 = $null
        foreach ($l in Get-Content $log) {
            if ($l -match '^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)') { $ts = [datetime]$Matches[1]; if (-not $t0) { $t0 = $ts } }
            if ($l -match 'SR2 FPS avg ([\d.]+)' -and $t0 -and ($ts - $t0).TotalSeconds -ge $Warm) { $fps += [double]$Matches[1] }
        }
    }
    $avg = if ($fps.Count) { [math]::Round(($fps | Measure-Object -Average).Average, 1) } else { $null }
    $results += [pscustomobject]@{ N = $t.n; Test = $t.name; FPS = $avg; Samples = $fps.Count; Note = $(if ($early) { 'exited early' } else { '' }) }
}
Remove-Item Env:SR2_AUTOCONTINUE, Env:SR2_FPS_LOG, Env:SR2_FPS_CAP, Env:SR2_SKIP_STCLEAR, Env:SR2_STCLEAR_1X, Env:SR2_DRAW_DIST, Env:SR2_PROF, Env:SR2_CUBE_FACES, Env:SR2_CUBE_AB -ErrorAction SilentlyContinue
$txt = ($results | Format-Table -AutoSize | Out-String).TrimEnd()
$txt | Out-File (Join-Path $Out 'results.txt') -Encoding utf8
Write-Host $txt
Write-Host "Done. Results, logs and one screenshot per run are in $Out" -ForegroundColor Green
