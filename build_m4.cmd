@echo off
setlocal
rem Windows x64 only. Use build.cmd -release fable_2 for pre-AVX2 CPUs.
cd /d "%~dp0" || exit /b 1
set "FABLE2_M4_HASWELL=1"
if "%FABLE2_RECOMP_PATCHES%"=="0" (
  echo M4 requires the verified generated-code passes. Clear FABLE2_RECOMP_PATCHES.
  exit /b 1
)
call build.cmd -release fable_2
exit /b %errorlevel%
