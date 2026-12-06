# SR2-BuildGuard.ps1 - dot-sourced by the build scripts (Run, Auto, Bench, Test-RTV).
#
# Why: a configure from a shell without LLVM first on PATH picked llvm-mingw clang (libc++,
# fails in rex/chrono/chrono.h) and found rexglue through CMake's user package registry,
# which listed another project's SDK (2026-12-05). This puts LLVM first on PATH and refuses
# to build if the game's build tree uses any other compiler or SDK.
#
#   . (Join-Path $PSScriptRoot 'SR2-BuildGuard.ps1')
#   if (-not (Test-SR2Toolchain $Root)) { exit 1 }        before and after 'cmake --build'

$script:SR2Llvm = 'C:\Program Files\LLVM\bin'
if (Test-Path $script:SR2Llvm) {
    $first = ($env:PATH -split ';')[0]
    if ($first -ne $script:SR2Llvm) { $env:PATH = "$($script:SR2Llvm);$env:PATH" }
}

function Get-SR2CacheValue($cache, $name) {
    $m = Select-String -Path $cache -Pattern "^$name(:[A-Z]+)?=(.*)$" | Select-Object -First 1
    if ($m) { return $m.Matches[0].Groups[2].Value }
    return $null
}

# Returns $true if the game build tree uses LLVM's clang++ and this project's pinned SDK.
# Prints the reason and the fix otherwise. A tree that was never configured passes (Setup
# configures it with the right values).
function Test-SR2Toolchain([string]$Root) {
    $bld   = Join-Path $Root 'sr2-recomp\out\build\win-amd64-release'
    $cache = Join-Path $bld 'CMakeCache.txt'
    if (-not (Test-Path $cache)) { return $true }
    $norm = { param($p) if ($p) { ([IO.Path]::GetFullPath(($p -replace '/', '\'))).TrimEnd('\').ToLowerInvariant() } }
    $sdk  = & $norm (Join-Path $Root 'tools\rexglue-sdk\out\install\win-amd64')
    $llvm = & $norm $script:SR2Llvm
    $bad = @()

    $rex = Get-SR2CacheValue $cache 'rexglue_DIR'
    if (-not $rex -or -not (& $norm $rex).StartsWith($sdk)) { $bad += "rexglue_DIR = $rex (expected under $sdk)" }

    $cxxFile = Get-ChildItem (Join-Path $bld 'CMakeFiles') -Recurse -Filter CMakeCXXCompiler.cmake -ErrorAction SilentlyContinue | Select-Object -First 1
    $cxx = $null
    if ($cxxFile) {
        $m = Select-String -Path $cxxFile.FullName -Pattern '^set\(CMAKE_CXX_COMPILER "([^"]+)"\)' | Select-Object -First 1
        if ($m) { $cxx = $m.Matches[0].Groups[1].Value }
    }
    if (-not $cxx -or -not (& $norm $cxx).StartsWith($llvm)) { $bad += "C++ compiler = $cxx (expected under $($script:SR2Llvm))" }

    if ($bad.Count -eq 0) { return $true }
    Write-Host 'Build tree uses the wrong toolchain:' -ForegroundColor Red
    $bad | ForEach-Object { Write-Host "   $_" -ForegroundColor Red }
    $prefix = (Join-Path $Root 'tools\rexglue-sdk\out\install\win-amd64') -replace '\\', '/'
    Write-Host 'Fix (from sr2-recomp, in a shell with LLVM first on PATH):' -ForegroundColor Yellow
    Write-Host "   cmake --preset win-amd64-release --fresh `"-DCMAKE_PREFIX_PATH=$prefix`" `"-DCMAKE_RC_COMPILER=$(($script:SR2Llvm -replace '\\','/'))/llvm-rc.exe`"" -ForegroundColor Yellow
    return $false
}
