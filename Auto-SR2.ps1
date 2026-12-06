# Saints Row 2 recomp: unattended build-and-test runner. Leave this running in a PowerShell
# window. It watches auto\queue for job files (written by Claude), and for each one:
# rebuilds (SDK and/or game), runs the listed tests, and writes auto\done\<job>.json plus
# logs and screenshots in auto\out. It only ever builds this project and launches sr2.exe
# with SR2_* environment variables and --name=value switches; a job cannot run anything else.
#
#   .\Auto-SR2.ps1          start (Ctrl+C, or create auto\stop, to end)
#
# Job file: { "sdk": true, "build": true,
#             "tests": [ { "name": "x", "secs": 75, "env": { "SR2_PROF": "1" }, "args": [ "--vsync=false" ] } ] }

$ErrorActionPreference = 'Stop'
$Root = $PSScriptRoot
$Bld  = Join-Path $Root 'sr2-recomp\out\build\win-amd64-release'
$Exe  = Join-Path $Bld 'sr2.exe'
$Sdk  = Join-Path $Root 'tools\rexglue-sdk'
$Auto = Join-Path $Root 'auto'
$Q = Join-Path $Auto 'queue'; $D = Join-Path $Auto 'done'; $O = Join-Path $Auto 'out'
foreach ($p in $Q, $D, $O) { New-Item -ItemType Directory -Force $p | Out-Null }
Remove-Item (Join-Path $Auto 'stop') -ErrorAction SilentlyContinue
$Llvm = 'C:\Program Files\LLVM\bin'; if (Test-Path $Llvm) { $env:PATH = "$Llvm;$env:PATH" }
. (Join-Path $Root 'SR2-BuildGuard.ps1')

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class SrAuto {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint f);
}
'@
[void][SrAuto]::SetProcessDPIAware()
[void][SrAuto]::SetThreadExecutionState([uint32]2147483651)   # keep the PC and display awake while this runs
function Shot($proc, $path) {
    try {
        $proc.Refresh(); $h = $proc.MainWindowHandle
        if ($h -eq [IntPtr]::Zero) { return }
        $r = New-Object SrAuto+RECT
        if (-not [SrAuto]::GetWindowRect($h, [ref]$r)) { return }
        $bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $hdc = $g.GetHdc(); [void][SrAuto]::PrintWindow($h, $hdc, 2); $g.ReleaseHdc($hdc)
        $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()
    } catch {}
}
function Build($dir, $buildArgs, $log) {
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    Push-Location $dir
    & cmake @buildArgs 2>&1 | ForEach-Object { "$_" } | Out-File $log -Append -Encoding utf8
    $code = $LASTEXITCODE
    Pop-Location; $ErrorActionPreference = $old
    return $code
}
function ErrLines($log) { @(Get-Content $log -ErrorAction SilentlyContinue | Where-Object { $_ -match 'error|FAILED|undefined symbol|Unresolved' } | Select-Object -First 40) }

Write-Host "Auto-SR2 watching $Q  (Ctrl+C to stop)" -ForegroundColor Green
while (-not (Test-Path (Join-Path $Auto 'stop'))) {
    (Get-Date -Format o) | Out-File (Join-Path $Auto 'alive.txt') -Encoding ascii
    $jobFile = Get-ChildItem $Q -Filter *.json -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -First 1
    if (-not $jobFile) { Start-Sleep -Seconds 3; continue }
    $id = $jobFile.BaseName
    $res = [ordered]@{ job = $id; started = (Get-Date -Format o); ok = $false; stage = 'parse'; errors = @(); tests = @() }
    try {
        $job = Get-Content $jobFile.FullName -Raw | ConvertFrom-Json
        Write-Host ("[{0}] job {1}" -f (Get-Date -Format HH:mm:ss), $id) -ForegroundColor Cyan
        Get-Process sr2 -ErrorAction SilentlyContinue | Stop-Process -Force
        Start-Sleep -Milliseconds 700
        $bLog = Join-Path $O "$id.build.log"; Remove-Item $bLog -ErrorAction SilentlyContinue
        $good = $true
        if ($job.sdk) {
            $res.stage = 'sdk build'
            if ((Build $Sdk @('--build', 'out/build/win-amd64', '--config', 'Release') $bLog) -ne 0 -or
                (Build $Sdk @('--install', 'out/build/win-amd64', '--config', 'Release', '--prefix', 'out/install/win-amd64') $bLog) -ne 0) { $good = $false }
            else { Copy-Item (Join-Path $Sdk 'out\install\win-amd64\bin\*.dll') $Bld -Force }
        }
        if ($good -and $job.build -ne $false) {
            $res.stage = 'game build'
            if (-not (Test-SR2Toolchain $Root) -or (Build $Root @('--build', $Bld) $bLog) -ne 0 -or
                -not (Test-SR2Toolchain $Root)) { $good = $false }
        }
        if (-not $good) { $res.errors = ErrLines $bLog }
        elseif (-not (Test-Path $Exe)) { $good = $false; $res.errors = @('sr2.exe missing after build') + (ErrLines $bLog) }
        if ($good) {
            $res.stage = 'tests'
            foreach ($t in @($job.tests)) {
                if ("$($t.name)" -notmatch '^[\w\-]{1,60}$') { throw "bad test name '$($t.name)'" }
                $set = @{ SR2_AUTOCONTINUE = '1'; SR2_FPS_LOG = '1'; SR2_FPS_CAP = '0'; SR2_FPS = '1'; SR2_STCLEAR_1X = '1'; SR2_PROF = '1' }
                if ($t.env) { foreach ($pr in $t.env.PSObject.Properties) {
                    if ($pr.Name -notmatch '^SR2_[A-Z0-9_]+$' -or "$($pr.Value)" -notmatch '^[\w.,\-]*$') { throw "bad env '$($pr.Name)'" }
                    $set[$pr.Name] = "$($pr.Value)" } }
                $extra = @()
                foreach ($x in @($t.args)) { if ($x) { if ("$x" -notmatch '^--[a-z0-9_]+=[\w.\-]+$') { throw "bad arg '$x'" }; $extra += "$x" } }
                $secs = [int]$t.secs; if ($secs -lt 5 -or $secs -gt 900) { $secs = 75 }
                Get-ChildItem Env: | Where-Object { $_.Name -like 'SR2_*' } | ForEach-Object { Remove-Item "Env:$($_.Name)" }
                foreach ($k in $set.Keys) { if ($set[$k] -ne '') { Set-Item "Env:$k" $set[$k] } }
                $tag = "${id}_$($t.name)"; $log = Join-Path $O "$tag.log"; $png = Join-Path $O "$tag.png"
                Remove-Item $log, $png -ErrorAction SilentlyContinue
                $a = @("--game_data_root=`"$(Join-Path $Root 'extracted')`"", '--fullscreen=false', '--log_flush_interval=1',
                       "--log_file=`"$log`"", '--render_target_path_d3d12=rtv', '--draw_resolution_scale_x=1',
                       '--draw_resolution_scale_y=1', '--clear_memory_page_state=false', '--vsync=false',
                       '--swap_post_effect=none', '--anisotropic_override=5') + $extra
                Write-Host ("   test {0} ({1} s)" -f $t.name, $secs)
                $p = Start-Process $Exe -ArgumentList $a -WorkingDirectory $Bld -PassThru
                $sw = [Diagnostics.Stopwatch]::StartNew()
                while ($sw.Elapsed.TotalSeconds -lt $secs -and -not $p.HasExited) { Start-Sleep -Milliseconds 500 }
                $early = $p.HasExited
                if (-not $early) { Shot $p $png; Stop-Process -Id $p.Id -Force }
                Start-Sleep -Milliseconds 800
                $res.tests += [ordered]@{ name = $t.name; log = "auto\out\$tag.log"; shot = "auto\out\$tag.png"; exitedEarly = $early; ranSecs = [int]$sw.Elapsed.TotalSeconds }
            }
            $res.ok = $true; $res.stage = 'done'
        }
    } catch { $res.errors = @("$_") }
    Get-ChildItem Env: | Where-Object { $_.Name -like 'SR2_*' } | ForEach-Object { Remove-Item "Env:$($_.Name)" }
    $res.finished = (Get-Date -Format o)
    ($res | ConvertTo-Json -Depth 6) | Out-File (Join-Path $D "$id.json") -Encoding utf8
    Remove-Item $jobFile.FullName -Force
    Write-Host ("   -> {0}" -f $(if ($res.ok) { 'ok' } else { "FAILED at $($res.stage)" })) -ForegroundColor $(if ($res.ok) { 'Green' } else { 'Red' })
}
[void][SrAuto]::SetThreadExecutionState([uint32]2147483648)
Write-Host 'Auto-SR2 stopped.'
