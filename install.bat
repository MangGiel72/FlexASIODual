@echo off
net session >nul 2>&1
if errorlevel 1 goto noadmin

set "DEST=%ProgramFiles%\FlexASIODual"
if not exist "%~dp0bin\FlexASIO.dll" goto nobin
xcopy /y /i /q "%~dp0bin\*" "%DEST%" >nul
if errorlevel 1 goto copyfail
regsvr32 /s "%DEST%\FlexASIO.dll"
if errorlevel 1 goto regfail

set "CFG=%USERPROFILE%\FlexASIODual.toml"
if exist "%CFG%" goto done
> "%CFG%" echo backend = "Windows WASAPI"
>> "%CFG%" echo.
>> "%CFG%" echo [output2]
>> "%CFG%" echo device = "CABLE Input (VB-Audio Virtual Cable)"

:done
echo Selesai. Pilih FlexASIODual di FL Studio.
echo Config: %CFG%
pause
exit /b 0

:noadmin
echo Klik kanan file ini lalu pilih "Run as administrator".
goto fail
:nobin
echo Folder bin\ harus ada di sebelah install.bat.
goto fail
:copyfail
echo Gagal menyalin file. Tutup FL Studio lalu coba lagi.
goto fail
:regfail
echo regsvr32 gagal.
:fail
pause
exit /b 1
