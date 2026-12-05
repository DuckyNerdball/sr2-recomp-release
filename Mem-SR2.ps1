# Saints Row 2 recomp: watch the running game for leaks. Samples memory, handles, threads
# and VRAM every 30 s while you play, then reports how fast each one is growing.
# Start the game, load in, run this in a second window and just play.
#
#   .\Mem-SR2.ps1               20 minutes
#   .\Mem-SR2.ps1 -Minutes 60

param([int]$Minutes = 20, [int]$Every = 30)
$Root = $PSScriptRoot
$Csv  = Join-Path $Root 'logs\mem.csv'
$p = Get-Process sr2 -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p) { Write-Host 'sr2 is not running. Start the game first.' -ForegroundColor Red; exit 1 }
'time,minutes,private_mb,working_mb,handles,threads,vram_mb' | Out-File $Csv -Encoding utf8
$rows = @()
$sw = [Diagnostics.Stopwatch]::StartNew()
Write-Host "Watching sr2 for $Minutes minutes (Ctrl+C stops early; the report needs at least 3 samples)..." -ForegroundColor Cyan
try {
    while ($sw.Elapsed.TotalMinutes -lt $Minutes) {
        $q = Get-Process -Id $p.Id -ErrorAction SilentlyContinue
        if (-not $q) { Write-Host 'Game closed.' -ForegroundColor Yellow; break }
        $vram = ''
        try { $v = & nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits 2>$null; if ($v) { $vram = [int]("$v".Trim()) } } catch {}
        $row = [pscustomobject]@{ Min = [math]::Round($sw.Elapsed.TotalMinutes, 2); Private = [math]::Round($q.PrivateMemorySize64 / 1MB); Working = [math]::Round($q.WorkingSet64 / 1MB); Handles = $q.HandleCount; Threads = $q.Threads.Count; Vram = $vram }
        $rows += $row
        ('{0},{1},{2},{3},{4},{5},{6}' -f (Get-Date -Format s), $row.Min, $row.Private, $row.Working, $row.Handles, $row.Threads, $row.Vram) | Out-File $Csv -Append -Encoding utf8
        Write-Host ('{0,6:N1} min   private {1,6} MB   working {2,6} MB   handles {3,6}   threads {4,4}   VRAM {5} MB' -f $row.Min, $row.Private, $row.Working, $row.Handles, $row.Threads, $row.Vram)
        Start-Sleep -Seconds $Every
    }
} finally {
    if ($rows.Count -ge 3) {
        # Skip the first quarter (loading and cache warm-up), then fit a straight line.
        $use = $rows | Select-Object -Skip ([int][math]::Floor($rows.Count / 4))
        function Slope($xs, $ys) {
            $n = $xs.Count; $mx = ($xs | Measure-Object -Average).Average; $my = ($ys | Measure-Object -Average).Average
            $num = 0.0; $den = 0.0
            for ($i = 0; $i -lt $n; $i++) { $num += ($xs[$i] - $mx) * ($ys[$i] - $my); $den += ($xs[$i] - $mx) * ($xs[$i] - $mx) }
            if ($den -eq 0) { 0 } else { $num / $den }
        }
        $x = @($use | ForEach-Object { [double]$_.Min })
        $out = @("SR2 memory watch  $(Get-Date -Format s)   $($rows.Count) samples over $([math]::Round($rows[-1].Min, 1)) min (growth measured after warm-up)")
        foreach ($c in 'Private', 'Working', 'Handles', 'Threads', 'Vram') {
            $y = @($use | ForEach-Object { if ("$($_.$c)" -eq '') { 0.0 } else { [double]$_.$c } })
            $s = Slope $x $y
            $out += ('{0,-8} start {1,7}   end {2,7}   growth {3,8:N1} per hour' -f $c, $rows[0].$c, $rows[-1].$c, ($s * 60))
        }
        $out | Out-File (Join-Path $Root 'logs\mem_summary.txt') -Encoding utf8
        $out | ForEach-Object { Write-Host $_ -ForegroundColor Green }
        Write-Host "Saved logs\mem.csv and logs\mem_summary.txt"
    }
}
