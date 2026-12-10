@echo off
setlocal DisableDelayedExpansion
if exist "%~dp0AmerzoneVRControl.exe" (
  "%~dp0AmerzoneVRControl.exe" --setup
  exit /b %errorlevel%
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Setup.ps1" -GamePath "%~1"
if errorlevel 1 pause
