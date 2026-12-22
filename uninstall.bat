@echo off
net session >nul 2>&1
if errorlevel 1 goto noadmin
regsvr32 /u /s "%ProgramFiles%\FlexASIODual\FlexASIO.dll"
rmdir /s /q "%ProgramFiles%\FlexASIODual"
echo FlexASIODual sudah dihapus.
pause
exit /b 0
:noadmin
echo Klik kanan file ini lalu pilih "Run as administrator".
pause
exit /b 1
