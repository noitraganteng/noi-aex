@echo off
rem noi effects installer. Copies the plug-ins into Adobe's shared MediaCore folder, which every
rem After Effects version loads. Asks for admin rights only if that folder isn't writable.
rem Set NOI_DEST to install somewhere else (used for testing).
setlocal
set "PF=%ProgramW6432%"
if not defined PF set "PF=%ProgramFiles%"
set "DEST=%PF%\Adobe\Common\Plug-ins\7.0\MediaCore\noi"
if defined NOI_DEST set "DEST=%NOI_DEST%"

if not defined NOI_DEST tasklist /fi "imagename eq AfterFX.exe" 2>nul | find /i "AfterFX.exe" >nul && (
  echo After Effects is running. Close it, then run the installer again.
  pause
  exit /b 1
)

if not exist "%DEST%" mkdir "%DEST%" 2>nul
copy /y nul "%DEST%\.write-test" >nul 2>nul && del "%DEST%\.write-test" || (
  if "%~1"=="elevated" (
    echo Could not write to "%DEST%".
    pause
    exit /b 1
  )
  rem -Wait keeps the extracted files around until the elevated copy finishes.
  powershell -NoProfile -Command "Start-Process -FilePath $env:ComSpec -ArgumentList '/c', ('\"' + '%~f0' + '\" elevated') -Verb RunAs -Wait" || (
    echo Administrator permission is needed to install.
    pause
    exit /b 1
  )
  exit /b
)

rem Older copies in an After Effects version's own Plug-ins folder would load twice.
if not defined NOI_DEST for /d %%V in ("%PF%\Adobe\Adobe After Effects *") do (
  del /q "%%V\Support Files\Plug-ins\SNPY_*.aex" "%%V\Support Files\Plug-ins\noi_*.aex" 2>nul
)

copy /y "%~dp0noi_*.aex" "%DEST%\" >nul || (
  echo Copy failed. Close After Effects and Premiere Pro, then try again.
  pause
  exit /b 1
)
copy /y "%~dp0uninstall.cmd" "%DEST%\" >nul

echo noi effects installed to:
echo   %DEST%
echo Open After Effects and look under Effect ^> noi.
pause
