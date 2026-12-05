# Saints Row 2 recomp: where does the frame time go? Run this while the game is running and
# you are standing somewhere slow. It samples for 15 s and writes logs\perf.txt:
# GPU load, and how much of one CPU core each game thread uses (named from the log).
#
#   .\Perf-SR2.ps1            sample the running game
#   .\Perf-SR2.ps1 -Secs 30

param([int]$Secs = 15)
$Root = $PSScriptRoot
$Out  = Join-Path $Root 'logs\perf.txt'
$p = Get-Process sr2 -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p) { Write-Host 'sr2 is not running. Start the game, get in the world, then run this.' -ForegroundColor Red; exit 1 }

function Snap { $h = @{}; (Get-Process -Id $p.Id).Threads | ForEach-Object { try { $h[$_.Id] = $_.TotalProcessorTime.TotalMilliseconds } catch {} }; $h }
Write-Host "Sampling for $Secs s. Keep playing in the slow spot..." -ForegroundColor Cyan
$a = Snap; $cpu0 = (Get-Process -Id $p.Id).TotalProcessorTime.TotalMilliseconds
$gpu = @()
$sw = [Diagnostics.Stopwatch]::StartNew()
while ($sw.Elapsed.TotalSeconds -lt $Secs) {
    try { $g = & nvidia-smi --query-gpu=utilization.gpu,memory.used,power.draw --format=csv,noheader,nounits 2>$null; if ($g) { $gpu += ,($g -split ',\s*') } } catch {}
    Start-Sleep -Milliseconds 900
}
$ms = $sw.Elapsed.TotalMilliseconds
$b = Snap; $cpu1 = (Get-Process -Id $p.Id).TotalProcessorTime.TotalMilliseconds

# Thread names: which log tag each thread id writes under, from the newest session in the log.
$tags = @{}
$log = Join-Path $Root 'logs\sr2_run.log'
if (Test-Path $log) {
    $tail = Get-Content $log -Tail 4000
    foreach ($l in $tail) {
        if ($l -match '\] \[(\w+)\] \[t(\d+)\] (.{0,40})') {
            $id = [int]$Matches[2]; $t = $Matches[1]
            if ($Matches[3] -match 'XMPGetInfo') { $t = 'krnl:XMP timer' }
            if ($Matches[3] -match 'Frame timer hook') { $t = 'GAME MAIN LOOP' }
            if (-not $tags.ContainsKey($id) -or $t -eq 'GAME MAIN LOOP') { $tags[$id] = $t }
        }
    }
}
$rows = foreach ($id in $b.Keys) { if ($a.ContainsKey($id)) { [pscustomobject]@{ Thread = $id; CorePct = [math]::Round(100 * ($b[$id] - $a[$id]) / $ms, 1); Tag = $tags[$id] } } }
$rows = $rows | Sort-Object CorePct -Descending | Select-Object -First 12
$cores = [Environment]::ProcessorCount
$r = @()
$r += "SR2 perf sample  $(Get-Date -Format s)  ($Secs s)"
$r += "Command line: " + ((Get-CimInstance Win32_Process -Filter "ProcessId=$($p.Id)").CommandLine -replace '--game_data_root="[^"]*" ', '')
$r += "Env: SR2_FPS_CAP=$env:SR2_FPS_CAP SR2_SCALE_X=$env:SR2_SCALE_X SR2_SCALE_Y=$env:SR2_SCALE_Y (this window only)"
if ($gpu.Count) {
    $u = $gpu | ForEach-Object { [int]$_[0] }
    $r += ("GPU load: avg {0}%  min {1}%  max {2}%   VRAM {3} MB   power {4} W" -f [math]::Round(($u | Measure-Object -Average).Average), ($u | Measure-Object -Minimum).Minimum, ($u | Measure-Object -Maximum).Maximum, $gpu[-1][1], $gpu[-1][2])
} else { $r += 'GPU load: nvidia-smi not found' }
$r += ("Process CPU: {0}% of one core in total ({1} logical cores)" -f [math]::Round(100 * ($cpu1 - $cpu0) / $ms), $cores)
$r += 'Busiest threads (% of one core; ~100 means that thread is the limit):'
$r += ($rows | Format-Table -AutoSize | Out-String).TrimEnd()
$r | Out-File $Out -Encoding utf8
$r | ForEach-Object { Write-Host $_ }
Write-Host "Saved to $Out" -ForegroundColor Green
