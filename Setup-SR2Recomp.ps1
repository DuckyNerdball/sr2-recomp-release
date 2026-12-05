# Saints Row 2 (Xbox 360, 545107FC) static recomp: setup / resume.
# Extract the disc, verify default.xex, build the ReXGlue SDK, init the project,
# run codegen, build, write Play.cmd. Finished stages are skipped on a rerun.
# No game data is downloaded: it works from your own .iso in this folder.
#
#   powershell -ExecutionPolicy Bypass -File .\Setup-SR2Recomp.ps1
#   -SkipBuild   stop after codegen (read logs\codegen.log first)
#   -Iso <path>  use another disc image
#
# Layout and SDK choice follow sp00nznet/saintsrow (MIT). SDK = sp00nznet/rexglue-sdk
# branch saintsrow @ d50d599 (upstream bd833a2 + the Saints Row kernel fixes).

param([string]$Iso = '', [switch]$SkipBuild)

$ErrorActionPreference = 'Stop'
$Root    = $PSScriptRoot
$Logs    = Join-Path $Root 'logs'
$Log     = Join-Path $Logs 'setup.log'
$Data    = Join-Path $Root 'extracted'
$Proj    = Join-Path $Root 'sr2-recomp'
$Sdk     = Join-Path $Root 'tools\rexglue-sdk'
$SdkRepo = 'https://github.com/sp00nznet/rexglue-sdk'
$SdkCommit  = 'd50d599'
$SdkInstall = Join-Path $Sdk 'out\install\win-amd64'
$Tools360   = Join-Path $Root 'tools\360tools'
$Tools360Commit = '1b53928'
$XexSha1 = '56cba9189d6ded13a60fe4b9ac4c29b2ab34b0f8'   # SR2 disc default.xex (no title update)
$Llvm = 'C:\Program Files\LLVM\bin'
$Preset = 'win-amd64-release'

New-Item -ItemType Directory -Force $Logs | Out-Null
"=== setup $(Get-Date -Format s)" | Out-File $Log -Append -Encoding utf8

$script:n = 0
# Under RecompLauncher (SR2_LAUNCHER=1, set by launcher\Install-SR2.ps1) each step also prints a progress line.
$script:frac = @(0.06, 0.08, 0.12, 0.45, 0.50, 0.60)
function Step($name) {
    $script:n++; Write-Host "[$script:n/6] $name" -ForegroundColor Cyan
    if ($env:SR2_LAUNCHER) { [Console]::Out.WriteLine('progress ' + $script:frac[$script:n - 1].ToString('0.00', [Globalization.CultureInfo]::InvariantCulture) + ' ' + $name); [Console]::Out.Flush() }
}
function Fail($msg) { Write-Host "`nSetup stopped: $msg" -ForegroundColor Red; Write-Host "Details: $Log"; exit 1 }
function Run($what, [scriptblock]$cmd, $logFile = $Log) {
    $ErrorActionPreference = 'Continue'
    & $cmd 2>&1 | ForEach-Object { "$_" } | Out-File $logFile -Append -Encoding utf8
    if ($LASTEXITCODE -ne 0) { Fail "$what failed (exit $LASTEXITCODE). See $logFile" }
}
function Clone($url, $dir, $commit, $branch) {
    if (-not (Test-Path (Join-Path $dir '.git'))) {
        if ($branch) { Run "Cloning $url" { git -c core.longpaths=true clone -b $branch $url $dir } }
        else         { Run "Cloning $url" { git -c core.longpaths=true clone $url $dir } }
    }
    Run "Checking out $commit" { git -C $dir fetch --quiet origin; git -C $dir -c advice.detachedHead=false checkout --quiet $commit }
}

# --- 1. Prerequisites ---------------------------------------------------------
Step 'Checking prerequisites'
if (Test-Path $Llvm) { $env:PATH = "$Llvm;$env:PATH" }
$missing = @()
foreach ($t in @(@('git','Git.Git'), @('cmake','Kitware.CMake'), @('ninja','Ninja-build.Ninja'), @('clang','LLVM.LLVM'))) {
    if (-not (Get-Command $t[0] -ErrorAction SilentlyContinue)) { $missing += "winget install $($t[1])" }
}
$Py = $null
foreach ($c in 'py','python') { if (-not $Py -and (Get-Command $c -ErrorAction SilentlyContinue)) { $Py = $c } }
if (-not $Py -and -not (Test-Path (Join-Path $Data 'default.xex'))) { $missing += 'winget install Python.Python.3.12' }
if ($missing) { Fail ("Missing tools. Run these, open a new window, rerun:`n  " + ($missing -join "`n  ")) }
$rc = ($Llvm -replace '\\', '/') + '/llvm-rc.exe'
if (-not (Test-Path "$Llvm\llvm-rc.exe")) { Fail "llvm-rc.exe not found in $Llvm (install LLVM with winget install LLVM.LLVM)." }

# --- 2. Game data -------------------------------------------------------------
Step 'Game data'
if (-not (Test-Path (Join-Path $Data 'default.xex'))) {
    if (-not $Iso) { $Iso = Get-ChildItem $Root -File -Filter *.iso | Select-Object -First 1 -ExpandProperty FullName }
    if (-not $Iso -or -not (Test-Path $Iso)) { Fail "No .iso found in $Root (pass -Iso <path>)." }
    Write-Host "   Extracting $Iso (about 7 GB)"
    Clone 'https://github.com/sp00nznet/360tools' $Tools360 $Tools360Commit
    Run 'Extracting the disc image' { & $Py -I "$Tools360\tools\extract_iso.py" $Iso $Data }
}
$sha = (Get-FileHash (Join-Path $Data 'default.xex') -Algorithm SHA1).Hash.ToLower()
if ($sha -ne $XexSha1) { Fail "default.xex SHA-1 is $sha, expected $XexSha1. Different disc version." }
Write-Host "   default.xex verified ($sha)"
# Local edit of the extracted menu script: main menu opens on CONTINUE (see the script's header).
$menuPatch = Join-Path $Proj 'tools\patch_main_menu.py'
if ($Py -and (Test-Path $menuPatch)) {
    $ErrorActionPreference = 'Continue'
    $r = & $Py -I $menuPatch $Data 2>&1 | Out-String
    $ErrorActionPreference = 'Stop'
    Write-Host "   main menu: $($r.Trim())"
}

# --- 3. ReXGlue SDK -----------------------------------------------------------
Step 'ReXGlue SDK (first build takes 10-20 minutes)'
$sdkStamp = Join-Path $SdkInstall 'commit.txt'
# Our SDK changes live in sr2-recomp\patches\rexglue-sdk.patch; the stamp covers the patch too.
$SdkPatch = Join-Path $Proj 'patches\rexglue-sdk.patch'
$sdkKey = $SdkCommit
if (Test-Path $SdkPatch) { $sdkKey += '+' + (Get-FileHash $SdkPatch -Algorithm SHA1).Hash.Substring(0, 12) }
function GitQuiet([string[]]$a) { $ErrorActionPreference = 'Continue'; & git @a *> $null; return $LASTEXITCODE }
if (-not ((Test-Path $sdkStamp) -and ((Get-Content $sdkStamp) -eq $sdkKey))) {
    Clone $SdkRepo $Sdk $SdkCommit 'saintsrow'
    Run 'Fetching SDK submodules' { git -C $Sdk -c core.longpaths=true submodule update --init --recursive }
    if (Test-Path $SdkPatch) {
        if ((GitQuiet @('-C', $Sdk, 'apply', '--check', $SdkPatch)) -eq 0) {
            Run 'Applying the SR2 patch to the SDK' { git -C $Sdk apply --whitespace=nowarn $SdkPatch }
        } elseif ((GitQuiet @('-C', $Sdk, 'apply', '--reverse', '--check', $SdkPatch)) -ne 0) {
            Fail 'patches\rexglue-sdk.patch does not apply to the SDK checkout (and is not already applied).'
        }
    }
    Push-Location $Sdk
    try {
        Run 'Configuring the SDK' { cmake --preset win-amd64 "-DCMAKE_RC_COMPILER=$rc" }
        Run 'Building the SDK'    { cmake --build out/build/win-amd64 --config Release }
        Run 'Installing the SDK'  { cmake --install out/build/win-amd64 --config Release --prefix out/install/win-amd64 }
    } finally { Pop-Location }
    Set-Content $sdkStamp $sdkKey
}
$rexglue = Join-Path $SdkInstall 'bin\rexglue.exe'
if (-not (Test-Path $rexglue)) { Fail "rexglue.exe missing at $rexglue" }

# --- 4. Project init ----------------------------------------------------------
Step 'Project (rexglue init)'
$manifest = Get-ChildItem $Proj -Filter *manifest*.toml -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $manifest) {
    Run 'rexglue init' { & $rexglue init --project-name sr2 --xex-path (Join-Path $Data 'default.xex') --game-root $Data --project-root $Proj }
    $manifest = Get-ChildItem $Proj -Filter *manifest*.toml | Select-Object -First 1
    if (-not $manifest) { Fail 'rexglue init wrote no manifest.' }
    if (-not (Test-Path (Join-Path $Proj '.gitignore'))) {
        "generated/`nout/`nbuild/`n*.log`n" | Set-Content (Join-Path $Proj '.gitignore') -Encoding ascii
    }
}
Write-Host "   $($manifest.FullName)"

# --- 5. Codegen ---------------------------------------------------------------
Step 'Recompiling default.xex to C++ (codegen)'
$cgLog = Join-Path $Logs 'codegen.log'
Push-Location $Proj
try {
    "=== codegen $(Get-Date -Format s)" | Out-File $cgLog -Encoding utf8
    Run 'Codegen' { & $rexglue codegen $manifest.Name } $cgLog
    Write-Host "   log: $cgLog"
    if ($SkipBuild) { Write-Host "`nStopped after codegen (-SkipBuild)." -ForegroundColor Yellow; exit 0 }

    # --- 6. Build -------------------------------------------------------------
    Step 'Building the game (long the first time)'
    $bLog = Join-Path $Logs 'build.log'
    "=== build $(Get-Date -Format s)" | Out-File $bLog -Encoding utf8
    $prefix = ($SdkInstall -replace '\\', '/')
    Run 'Configuring the game' { cmake --preset $Preset "-DCMAKE_PREFIX_PATH=$prefix" "-DCMAKE_RC_COMPILER=$rc" } $bLog
    Run 'Building the game'    { cmake --build "out/build/$Preset" } $bLog
} finally { Pop-Location }

$exe = Get-ChildItem (Join-Path $Proj "out\build\$Preset") -Filter sr2.exe -Recurse | Select-Object -First 1
if (-not $exe) { Fail 'Build finished but sr2.exe was not found.' }
# Play.cmd is part of the repo now (paths relative to its own folder); nothing to generate.
Write-Host "`nDone. Test run: .\Run-SR2.ps1   Play: Play.cmd" -ForegroundColor Green
