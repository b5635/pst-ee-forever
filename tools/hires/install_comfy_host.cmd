@echo off
rem Helper PC, once: double-click. From then on this PC starts (and restarts) ComfyUI whenever the main PC needs it.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0comfy_host.ps1" -Install
pause
