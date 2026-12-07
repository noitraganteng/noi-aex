@echo off
rem Removes the noi effects folder. This file lives inside it, so the last line ends the batch
rem context first with "(goto)" and then deletes, or cmd errors reading the deleted file.
setlocal
set "PF=%ProgramW6432%"
if not defined PF set "PF=%ProgramFiles%"
set "DEST=%PF%\Adobe\Common\Plug-ins\7.0\MediaCore\noi"
if defined NOI_DEST set "DEST=%NOI_DEST%"

if not defined NOI_DEST tasklist /fi "imagename eq AfterFX.exe" 2>nul | find /i "AfterFX.exe" >nul && (
  echo After Effects is running. Close it, then run the uninstaller again.
  pause
  exit /b 1
)

copy /y nul "%DEST%\.write-test" >nul 2>nul && del "%DEST%\.write-test" || (
  if "%~1"=="elevated" (
    echo Could not write to "%DEST%".
    pause
    exit /b 1
  )
  powershell -NoProfile -Command "Start-Process -FilePath $env:ComSpec -ArgumentList '/c', ('\"' + '%~f0' + '\" elevated') -Verb RunAs" || (
    echo Administrator permission is needed to uninstall.
    pause
    exit /b 1
  )
  exit /b
)

cd /d "%TEMP%"
(goto) 2>nul & rmdir /s /q "%DEST%" & echo noi effects removed. & pause
