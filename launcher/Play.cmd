@echo off
rem Starts the built game. Optional first argument: fast (default), balanced or sharp (picture preset).
setlocal
set "SRC=%~dp0src"
set "DEV="
if exist "%~dp0sr2_src.txt" set /p SRC=<"%~dp0sr2_src.txt"
if exist "%~dp0sr2_src.txt" set "DEV=1"
if not exist "%SRC%\Play.cmd" (
  echo The game is not built yet. Run its setup in RecompLauncher, or run Prepare.cmd.
  exit /b 1
)
if not "%~1"=="" set "SR2_PRESET=%~1"
set "SR2_WAIT=1"
rem Saves and settings live beside this file so an update of the source never touches them.
if defined DEV (call "%SRC%\Play.cmd") else (call "%SRC%\Play.cmd" --user_data_root="%~dp0userdata")
exit /b %ERRORLEVEL%
