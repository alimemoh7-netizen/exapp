@echo off
rem Opens .ptn files in PristernIDLE and gives them the Pristern icon (current user only).
rem Keep this file next to PristernIDLE.exe. Run it again if you move the folder.
if not exist "%~dp0PristernIDLE.exe" (
  echo PristernIDLE.exe was not found next to this file.
  pause
  exit /b 1
)
reg add "HKCU\Software\Classes\.ptn" /ve /d "Pristern.File" /f >nul
reg add "HKCU\Software\Classes\Pristern.File" /ve /d "Pristern program" /f >nul
reg add "HKCU\Software\Classes\Pristern.File\DefaultIcon" /ve /d "\"%~dp0PristernIDLE.exe\",0" /f >nul
reg add "HKCU\Software\Classes\Pristern.File\shell\open\command" /ve /d "\"%~dp0PristernIDLE.exe\" \"%%1\"" /f >nul
if errorlevel 1 (
  echo Could not register .ptn files.
  pause
  exit /b 1
)
ie4uinit.exe -show
echo Done. .ptn files now open in PristernIDLE.
pause
