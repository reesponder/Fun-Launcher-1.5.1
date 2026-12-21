@echo off
if /i "%~1"=="bench" (
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Start-Runtime.ps1" -Benchmark
) else (
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Start-Runtime.ps1"
)
exit /b %errorlevel%
