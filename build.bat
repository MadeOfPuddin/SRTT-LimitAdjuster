@echo off
rem build.bat           -> build\LimitAdjuster.asi (32-bit)
rem build.bat selftest  -> also build\selftest_run.exe + build\selftest_inject.dll (see tests\run_selftest.py)
rem Needs Visual Studio 2022 or its Build Tools with the C++ x86 tools.
setlocal
cd /d "%~dp0"
call :vcvars || exit /b 1
if not exist build mkdir build
set SH=third_party\safetyhook_zydis
cl.exe /nologo /LD /O2 /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS /std:c++latest /I %SH% ^
  /Fobuild\ /Fe:build\LimitAdjuster.dll ^
  src\srtt_limit_adjuster.cpp src\unlocks.cpp src\items.cpp src\audio.cpp src\vehicles.cpp src\customization.cpp ^
  src\interface.cpp src\texts.cpp src\stores.cpp src\coop.cpp src\slots.cpp src\characters.cpp src\gangstyles.cpp src\cheats.cpp src\animgroups.cpp ^
  src\animprops.cpp src\animext.cpp src\ranks.cpp src\personalities.cpp src\behaviors.cpp src\effects.cpp src\garage.cpp ^
  src\content.cpp src\content_vehicles.cpp src\content_weapons.cpp src\content_effects.cpp src\content_animgroups.cpp ^
  src\content_crush.cpp src\content_stores.cpp src\content_autounlock.cpp src\content_levels.cpp src\content_activities.cpp src\content_gangcars.cpp src\content_gangfix.cpp src\content_resist.cpp src\content_icons.cpp src\sim_lookups.cpp src\diag.cpp ^
  %SH%\safetyhook.cpp %SH%\Zydis.c /link /MACHINE:X86 || exit /b 1
copy /y build\LimitAdjuster.dll build\LimitAdjuster.asi >nul
echo built build\LimitAdjuster.asi
if /i not "%~1"=="selftest" exit /b 0
cl.exe /nologo /LD /O1 /EHa /MT /W3 /D_CRT_SECURE_NO_WARNINGS /Fobuild\ /Fe:build\selftest_inject.dll tests\selftest_inject.cpp /link /MACHINE:X86 /SAFESEH:NO || exit /b 1
cl.exe /nologo /O1 /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS /Fobuild\ /Fe:build\selftest_run.exe tests\selftest_run.cpp /link /MACHINE:X86 || exit /b 1
echo built build\selftest_run.exe
exit /b 0

:vcvars
where cl.exe >nul 2>nul && exit /b 0
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSDIR="
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR for %%p in ("%ProgramFiles%" "%ProgramFiles(x86)%") do for %%e in (Enterprise Professional Community BuildTools) do (
  if not defined VSDIR if exist "%%~p\Microsoft Visual Studio\2022\%%e\VC\Auxiliary\Build\vcvarsall.bat" set "VSDIR=%%~p\Microsoft Visual Studio\2022\%%e"
)
if not defined VSDIR (
  echo Visual Studio C++ build tools not found.
  exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul
exit /b 0
