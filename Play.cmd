@echo off
rem Saints Row 2 recomp launcher. Paths are relative to this file.
rem Picture/performance, override by setting these before running:
rem   SR2_PATH                  rtv (default, fast: host render targets) or rov (accurate, slow:
rem                             about 30-50 fps on an RTX 4070 at any resolution).
rem                             rtv needs SR2_SKIP_STCLEAR=1 (set below): without it the world
rem                             is black, because the SDK loses the stencil buffer when the game
rem                             clears it with a 4x MSAA rectangle between two 1x passes.
rem   SR2_PRESET                 fast (default): 1x1 + FXAA, steady ~60 fps in the city.
rem                             balanced: 2x1 + FXAA (Play-Balanced.cmd).
rem                             sharp: 2x2 + FXAA, sharpest, 50-57 fps in the city (Play-Sharp.cmd).
rem   SR2_SCALE_X, SR2_SCALE_Y  internal resolution multipliers (whole numbers 1-3); override the preset.
rem   --clear_memory_page_state=false (always passed): measured 41 -> 66 fps uncapped at the
rem                             spawn point; the per-frame page-state refresh was the costliest
rem                             job on the GPU translation thread. Remove it if textures go stale.
rem   SR2_AA                    none, fxaa or fxaa_extreme
rem 2026-12-05: presets, chosen by Hayden after comparing in the city.
if "%SR2_PRESET%"=="" set SR2_PRESET=fast
set PX=1
set PY=1
if /i "%SR2_PRESET%"=="balanced" set PX=2
if /i "%SR2_PRESET%"=="sharp" set PX=2
if /i "%SR2_PRESET%"=="sharp" set PY=2
if "%SR2_SCALE_X%"=="" set SR2_SCALE_X=%PX%
if "%SR2_SCALE_Y%"=="" set SR2_SCALE_Y=%PY%
if "%SR2_PATH%"=="" set SR2_PATH=rtv
rem 2026-12-04: SR2_STCLEAR_1X=1 clears the stencil in place on the 1x depth buffer (tests 50-52:
rem lit and matching the slow path). SR2_SKIP_STCLEAR=1 is the older workaround (stale stencil).
if /i "%SR2_PATH%"=="rtv" if "%SR2_SKIP_STCLEAR%"=="" if "%SR2_STCLEAR_1X%"=="" set SR2_STCLEAR_1X=1
rem Look settings: FXAA on in every preset since 2026-12-05 (SR2_AA=none for the raw picture), colour grading 3 = vivid (0 = as shipped,
rem 1 half way, 2 neutral). The screen vignette is off unless SR2_VIGNETTE=1.
if "%SR2_AA%"=="" set SR2_AA=fxaa
if "%SR2_GRADING%"=="" set SR2_GRADING=3
set "ROOT=%~dp0"
set "BIN=%ROOT%sr2-recomp\out\build\win-amd64-release"
if not exist "%BIN%\sr2.exe" (echo sr2.exe not built yet. Run Setup-SR2Recomp.ps1 first. & pause & exit /b 1)
if not exist "%ROOT%logs" mkdir "%ROOT%logs"
rem One log per launch: the file used to grow without limit (15 MB in a day).
if exist "%ROOT%logs\sr2_run.log" move /y "%ROOT%logs\sr2_run.log" "%ROOT%logs\sr2_run.prev.log" >nul
cd /d "%BIN%"
rem --gpu_allow_invalid_fetch_constants=true (2026-12-06, two player logs): the game samples an unset texture slot in
rem some scenes; without the switch the SDK logged a warning for it every frame. The slot is treated as empty either way.
rem SR2_AUDIO_DEVICE=text: play sound through the output device whose name contains that text (the log lists them).
set "SR2_AUD="
if not "%SR2_AUDIO_DEVICE%"=="" set SR2_AUD=--audio_device="%SR2_AUDIO_DEVICE%"
rem SR2_WAIT=1 (set by the RecompLauncher package) keeps this script open until the game closes.
set "SR2_W="
if defined SR2_WAIT set "SR2_W=/wait"
start "" %SR2_W% "%BIN%\sr2.exe" --game_data_root="%ROOT%extracted" --render_target_path_d3d12=%SR2_PATH% --draw_resolution_scale_x=%SR2_SCALE_X% --draw_resolution_scale_y=%SR2_SCALE_Y% --swap_post_effect=%SR2_AA% --anisotropic_override=5 %SR2_AUD% --gpu_allow_invalid_fetch_constants=true --clear_memory_page_state=false --fullscreen=false --log_flush_interval=1 --log_file="%ROOT%logs\sr2_run.log" %*
