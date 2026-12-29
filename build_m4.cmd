@echo off
setlocal
rem Windows x64 only. Use build.cmd -release fable_2 for pre-AVX2 CPUs.
cd /d "%~dp0" || exit /b 1
set "FABLE2_M4_HASWELL=1"
if "%FABLE2_RECOMP_PATCHES%"=="0" (
  echo M4 requires the verified generated-code passes. Clear FABLE2_RECOMP_PATCHES.
  exit /b 1
)
if not exist "thirdparty\rexglue-sdk\CMakeLists.txt" (
  git submodule update --init thirdparty/rexglue-sdk || exit /b 1
)
for /f %%s in ('git rev-parse HEAD:thirdparty/rexglue-sdk') do set "M4_PIN=%%s"
for /f %%s in ('git -C thirdparty/rexglue-sdk rev-parse HEAD') do set "M4_SDK=%%s"
if not defined M4_PIN exit /b 1
if not "%M4_PIN%"=="%M4_SDK%" (
  echo M4 SDK mismatch. Preserve local changes and check out the pinned submodule.
  exit /b 1
)
call build.cmd -release fable_2
exit /b %errorlevel%
