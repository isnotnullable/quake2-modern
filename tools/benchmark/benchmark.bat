@echo off
rem Runs benchmark.ps1 (see there). Put both next to quake2.exe.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0benchmark.ps1" %*
pause
