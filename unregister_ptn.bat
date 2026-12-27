@echo off
rem Removes what register_ptn.bat added.
reg delete "HKCU\Software\Classes\Pristern.File" /f >nul 2>&1
reg delete "HKCU\Software\Classes\.ptn" /f >nul 2>&1
ie4uinit.exe -show
echo Done.
pause
