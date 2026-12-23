@echo off
rem Double-click to compile the shaders (see Compile-Shaders.ps1).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Compile-Shaders.ps1"
pause
