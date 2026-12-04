@echo off
rem Opens the window that makes the release zips (tools\pack_release.py).
cd /d "%~dp0"
python -c "import zstandard" 2>nul || python -m pip install zstandard
python -I tools\pack_release.py %*
if errorlevel 1 pause
