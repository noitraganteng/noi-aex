@echo off
rem Builds noi_PixelSort.aex, noi_VHS.aex, noi_Glow.aex, noi_Grade.aex and noi_Aberration.aex (Windows x64).
rem Usage: build.bat "<path to the AE SDK Examples folder, the one holding Headers, Resources, Util>"
setlocal
set "SDK=%~1"
if "%SDK%"=="" set "SDK=%AE_SDK%"
if not exist "%SDK%\Headers\AE_Effect.h" (
  echo AE SDK not found. Pass the SDK "Examples" folder, e.g.:
  echo   build.bat "C:\AfterEffectsSDK\Examples"
  exit /b 1
)
if not exist "%SDK%\Resources\PiPLtool.exe" (
  echo PiPLtool.exe missing from "%SDK%\Resources".
  exit /b 1
)

rem Load the x64 MSVC environment unless already in one.
where cl >nul 2>nul || (
  for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul
)
where cl >nul 2>nul || (echo MSVC not found. Install Visual Studio Build Tools with C++. & exit /b 1)

cd /d "%~dp0"
if not exist build mkdir build
set "INC=/I"%SDK%\Headers" /I"%SDK%\Headers\SP" /I"%SDK%\Headers\Win" /I"%SDK%\Resources" /I"%SDK%\Util""
set "CFLAGS=/nologo /std:c++17 /O2 /EHsc /MT /W3 /DMSWindows /DWIN32 /D_WINDOWS %INC%"

for %%P in (PixelSort VHS Glow Grade Aberration) do (
  echo == %%P
  rem PiPL: preprocess the .r, convert with PiPLtool, preprocess again, compile to .res.
  cl /nologo %INC% /EP "%%P_PiPL.r" > "build\%%P.rr" || exit /b 1
  "%SDK%\Resources\PiPLtool.exe" "build\%%P.rr" "build\%%P.rrc" || exit /b 1
  cl /nologo /D "MSWindows" /EP "build\%%P.rrc" > "build\%%P.rc" || exit /b 1
  rc /nologo /fo "build\%%P.res" "build\%%P.rc" || exit /b 1
  cl %CFLAGS% /LD /Fo"build\\" /Fe"build\noi_%%P.aex" %%P.cpp ae_glue.cpp fx_core.cpp "build\%%P.res" /link /NOIMPLIB || exit /b 1
)
echo.
echo Done: build\noi_PixelSort.aex  build\noi_VHS.aex  build\noi_Glow.aex  build\noi_Grade.aex  build\noi_Aberration.aex
echo Copy the .aex files into "C:\Program Files\Adobe\Adobe After Effects 2025\Support Files\Plug-ins\" (needs admin).
