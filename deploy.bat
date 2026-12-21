@echo off
setlocal
cd /d D:\pst-ee-forever
if not "%~1"=="" set "PSTF_GAME=%~1"
if not defined PSTF_GAME set "PSTF_GAME=C:\GOG Games\Planescape Torment - Enhanced Edition"
echo Game folder: %PSTF_GAME%
powershell -NoProfile -ExecutionPolicy Bypass -File tools\check.ps1
if errorlevel 1 (
  echo Build or tests failed, not deploying.
  pause
  exit /b 1
)
powershell -NoProfile -ExecutionPolicy Bypass -File tools\deploy.ps1 -Game "%PSTF_GAME%"
pause