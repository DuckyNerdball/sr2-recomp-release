# Saints Row 2 recomp: unattended fix loop. Repeats Run-SR2.ps1 -AddMissing
# (rebuild, run, add unregistered functions to the manifest) until it stops
# finding new ones, then reports. Progress goes to logs\loop.log.
#
#   .\Loop-SR2.ps1                 up to 15 rounds, 120 s each
#   .\Loop-SR2.ps1 -Max 30 -Secs 180
# Stops when: 2 clean rounds in a row (no new functions, no crash), the build
# fails, or the game crashes without a new function to blame (a real bug).

param([int]$Max = 15, [int]$Secs = 120, [int]$CleanToStop = 2)

$Root = $PSScriptRoot
$Logs = Join-Path $Root 'logs'
$Sum  = Join-Path $Logs 'last_summary.txt'
$LoopLog = Join-Path $Logs 'loop.log'
New-Item -ItemType Directory -Force $Logs | Out-Null
function Note($m, $color = 'Gray') {
    $line = "$(Get-Date -Format 'HH:mm:ss')  $m"
    Write-Host $line -ForegroundColor $color
    Add-Content $LoopLog $line -Encoding utf8
}

Note "=== loop start: max $Max rounds, $Secs s each" 'Cyan'
$clean = 0; $added = 0; $why = "reached the $Max-round limit"
for ($i = 1; $i -le $Max; $i++) {
    if (Test-Path $Sum) { Remove-Item $Sum -Force }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Root 'Run-SR2.ps1') -Secs $Secs -AddMissing | Out-Null
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $Sum)) {
        $why = 'the BUILD FAILED (see logs\build.log); the last manifest entries are the suspects'
        Note "round $i  build failed" 'Red'; break
    }
    $s = Get-Content $Sum
    $new = 0; $m = [regex]::Match(($s -join "`n"), '(\d+) not yet in the manifest'); if ($m.Success) { $new = [int]$m.Groups[1].Value }
    $crashed = [bool]($s | Where-Object { $_ -match '^Process EXITED' })
    $stamp = ($s[0] -split '\s+')[1]
    $added += $new
    Note ("round {0}  run {1}  new functions: {2}  {3}" -f $i, $stamp, $new, $(if ($crashed) { 'CRASHED/exited' } else { 'ran to the end' })) $(if ($new -gt 0) { 'Yellow' } else { 'Green' })
    if ($new -eq 0 -and $crashed) { $why = 'the game crashed or exited with no new function to blame: a real bug to look at'; break }
    if ($new -eq 0) { $clean++ } else { $clean = 0 }
    if ($clean -ge $CleanToStop) { $why = "$CleanToStop clean rounds in a row"; break }
}
Note "=== loop done: $added function(s) added. Stopped because $why." 'Cyan'
Note "Latest summary: $Sum"
