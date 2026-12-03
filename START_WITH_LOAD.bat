@echo off
cd /d "%~dp0"
if not exist "bin\x64\Release\CpuMonitor.exe" (
  echo Build Lab06_CPU_Info.sln in Release x64 first.
  pause
  exit /b 1
)
"bin\x64\Release\CpuMonitor.exe" --interval 500 --samples 5 --load 1
pause
