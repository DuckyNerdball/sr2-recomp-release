# Saints Row 2 recomp: find out why the fast render-target path (RTV) draws the world black.
# Launches the game once per candidate setting on the RTV path. Hands off: the build's scripted
# controller (SR2_AUTOCONTINUE) presses START and CONTINUE by itself. The script screenshots
# the game window twice into logs\rtv\, closes the game and moves to the next one. Leave the
# controller alone while it runs; the screenshots are read afterwards.
#
#   .\Test-RTV.ps1              batch 2 (10-17), about 1.5 minutes each
#   .\Test-RTV.ps1 -Only 0,3    just those numbers
#   .\Test-RTV.ps1 -Secs 120    longer per run if loading is slow

param([string]$Only = '', [int]$Secs = 80, [switch]$Dump, [switch]$Trace)
$Pick = @($Only -split '[,; ]+' | Where-Object { $_ -ne '' } | ForEach-Object { [int]$_ })

$ErrorActionPreference = 'Stop'
$Root = $PSScriptRoot
$Bld  = Join-Path $Root 'sr2-recomp\out\build\win-amd64-release'
$Exe  = Join-Path $Bld 'sr2.exe'
$Out  = Join-Path $Root 'logs\rtv'
New-Item -ItemType Directory -Force $Out | Out-Null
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
if (-not (Test-Path $Exe)) { Write-Host 'No sr2.exe. Run Run-SR2.ps1 first.' -ForegroundColor Red; exit 1 }

$tests = @(
    @{ n = 0; name = 'baseline';             args = @() },
    @{ n = 1; name = 'no_direct_resolve';    args = @('--direct_host_resolve=false') },
    @{ n = 2; name = 'depth_convert_ps';     args = @('--depth_float24_convert_in_pixel_shader=true') },
    @{ n = 3; name = 'depth_round';          args = @('--depth_float24_round=true') },
    @{ n = 4; name = 'depth_transfer_equal'; args = @('--depth_transfer_not_equal_test=false') },
    @{ n = 5; name = 'no_native_stencil';    args = @('--native_stencil_value_output=false') },
    @{ n = 6; name = 'gamma_srgb';           args = @('--gamma_render_target_as_unorm16=false') },
    @{ n = 7; name = 'no_mrt_clamp';         args = @('--mrt_edram_used_range_clamp_to_min=false') },
    @{ n = 8; name = 'snorm16_narrow';       args = @('--snorm16_render_target_full_range=false') },
    # Batch 2. 10 is the control: the accurate path at console resolution, to see what it costs.
    @{ n = 10; name = 'rov_1x_control';      path = 'rov'; args = @() },
    @{ n = 11; name = 'shipped_tiling';      tiling = $true; args = @() },
    @{ n = 12; name = 'shipped_tiling_no2x'; tiling = $true; args = @('--native_2x_msaa=false') },
    @{ n = 13; name = 'invalid_fetch';       args = @('--gpu_allow_invalid_fetch_constants=true') },
    @{ n = 14; name = 'no_half_pixel';       args = @('--half_pixel_offset=false') },
    @{ n = 15; name = 'readback_resolve';    args = @('--d3d12_readback_resolve=true') },
    @{ n = 16; name = 'no_bindless';         args = @('--d3d12_bindless=false') },
    @{ n = 17; name = 'vs_on_cpu_off';       args = @('--execute_unclipped_draw_vs_on_cpu=false') },
    @{ n = 20; name = 'rt_dup_keep_last';    dup = $true; args = @() },
    @{ n = 21; name = 'rtv_no_stencil';      nost = $true; args = @() },
    @{ n = 22; name = 'rov_no_stencil';      nost = $true; path = 'rov'; args = @() },
    @{ n = 23; name = 'rtv_skip_stclear';    skipst = $true; args = @() },
    @{ n = 24; name = 'rov_skip_stclear';    skipst = $true; path = 'rov'; args = @() },
    @{ n = 30; name = 'alpha_to_mask_as_test'; skipst = $true; alpha = '1'; args = @() },
    @{ n = 31; name = 'alpha_ref_half';      skipst = $true; alpha = '2'; args = @() },
    # Batch 4 (2026-12-04): the stencil clear done directly at 1x, then what breaks after it.
    @{ n = 40; name = 'st1x';                st1x = '1'; args = @() },
    @{ n = 41; name = 'st1x_update_only';    st1x = '1u'; args = @() },
    @{ n = 42; name = 'st1x_value1';         st1x = '1'; stval = '1'; args = @() },
    @{ n = 43; name = 'st1x_swap_faces';     st1x = '1'; swap = $true; args = @() },
    @{ n = 44; name = 'st1x_value2';         st1x = '1'; stval = '2'; args = @() },
    @{ n = 45; name = 'st1x_value255';       st1x = '1'; stval = '255'; args = @() },
    # Batch 5: the same clear without the render target Update() that stole EDRAM ownership.
    @{ n = 50; name = 'st1x_direct';         st1x = '1'; args = @() },
    @{ n = 51; name = 'st1x_direct_noclear'; st1x = '1u'; args = @() },
    @{ n = 52; name = 'rov_reference';       path = 'rov'; args = @() }
)
if ($Pick.Count) { $tests = $tests | Where-Object { $Pick -contains $_.n } }
else { $tests = $tests | Where-Object { $_.n -ge 10 } }   # batch 1 (0-8) is done: all black

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class SrWinT {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
}
'@
[void][SrWinT]::SetProcessDPIAware()
function Shot($proc, $path) {
    try {
        $proc.Refresh(); $h = $proc.MainWindowHandle
        if ($h -eq [IntPtr]::Zero) { return $false }
        $r = New-Object SrWinT+RECT
        if (-not [SrWinT]::GetWindowRect($h, [ref]$r)) { return $false }
        $w = $r.R - $r.L; $hh = $r.B - $r.T
        if ($w -le 0 -or $hh -le 0) { return $false }
        $bmp = New-Object System.Drawing.Bitmap $w, $hh
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $hdc = $g.GetHdc(); $ok = [SrWinT]::PrintWindow($h, $hdc, 2); $g.ReleaseHdc($hdc)
        if ($ok) { $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png) }
        $g.Dispose(); $bmp.Dispose(); return $ok
    } catch { return $false }
}

$env:SR2_FPS = '1'
$env:SR2_AUTOCONTINUE = '1'
if ($Trace) { $env:SR2_TRACE = '1' }
foreach ($t in $tests) {
    Get-Process sr2 -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep -Milliseconds 700
    $tag = '{0}_{1}' -f $t.n, $t.name
    $log = Join-Path $Out "$tag.log"
    $a = @("--game_data_root=`"$(Join-Path $Root 'extracted')`"", '--fullscreen=false', '--log_flush_interval=1',
           "--log_file=`"$log`"", "--render_target_path_d3d12=$(if ($t.path) { $t.path } else { 'rtv' })", '--resolution_scale=1') + $t.args
    if ($Dump) { $a += '--readback_resolve=full'; $env:SR2_DUMP = (Join-Path $Out "dump_$($t.n)") } else { Remove-Item Env:SR2_DUMP -ErrorAction SilentlyContinue }
    if ($t.nost) { $env:SR2_NOSTENCIL = '1' } else { Remove-Item Env:SR2_NOSTENCIL -ErrorAction SilentlyContinue }
    if ($t.skipst) { $env:SR2_SKIP_STCLEAR = '1' } else { Remove-Item Env:SR2_SKIP_STCLEAR -ErrorAction SilentlyContinue }
    if ($t.st1x) { $env:SR2_STCLEAR_1X = $t.st1x } else { Remove-Item Env:SR2_STCLEAR_1X -ErrorAction SilentlyContinue }
    if ($t.stval) { $env:SR2_STVAL = $t.stval } else { Remove-Item Env:SR2_STVAL -ErrorAction SilentlyContinue }
    if ($t.swap) { $env:SR2_STENCIL_SWAP = '1' } else { Remove-Item Env:SR2_STENCIL_SWAP -ErrorAction SilentlyContinue }
    if ($t.alpha) { $env:SR2_ALPHA = $t.alpha } else { Remove-Item Env:SR2_ALPHA -ErrorAction SilentlyContinue }
    if ($t.dup) { $env:SR2_RT_DUP = 'last' } else { Remove-Item Env:SR2_RT_DUP -ErrorAction SilentlyContinue }
    if ($t.tiling) { $env:SR2_TILING = '1' } else { Remove-Item Env:SR2_TILING -ErrorAction SilentlyContinue }
    Write-Host ("[{0}] {1}  {2}" -f $t.n, $t.name, ($t.args -join ' ')) -ForegroundColor Cyan
    $p = Start-Process $Exe -ArgumentList $a -WorkingDirectory $Bld -PassThru
    $sw = [Diagnostics.Stopwatch]::StartNew(); $first = $false
    while ($sw.Elapsed.TotalSeconds -lt $Secs -and -not $p.HasExited) {
        if (-not $first -and $sw.Elapsed.TotalSeconds -ge ($Secs - 20)) { [void](Shot $p (Join-Path $Out "$tag`_a.png")); $first = $true }
        Start-Sleep -Milliseconds 500
    }
    if ($p.HasExited) { Write-Host "     exited early (code $($p.ExitCode))" -ForegroundColor Yellow }
    else { [void](Shot $p (Join-Path $Out "$tag`_b.png")); Stop-Process -Id $p.Id -Force }
}
Remove-Item Env:SR2_AUTOCONTINUE, Env:SR2_TILING, Env:SR2_DUMP, Env:SR2_RT_DUP, Env:SR2_TRACE, Env:SR2_NOSTENCIL, Env:SR2_SKIP_STCLEAR, Env:SR2_ALPHA, Env:SR2_STCLEAR_1X, Env:SR2_STVAL, Env:SR2_STENCIL_SWAP -ErrorAction SilentlyContinue
Write-Host "Done. Screenshots and logs are in $Out" -ForegroundColor Green
