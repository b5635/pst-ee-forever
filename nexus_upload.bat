@echo off
rem Opens the window that uploads new versions to Nexus Mods (tools\nexus_gui.py). The key, file IDs and paths are in .env.
start "" pythonw -I "%~dp0tools\nexus_gui.py"
