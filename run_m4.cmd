@echo off
setlocal
cd /d "%~dp0" || exit /b 1
rem Explicit opt-in. The M4 experiment changes NPC behaviour and graphics settings.
python tools\m4_profile.py out\build\win-amd64-release --play
exit /b %errorlevel%
