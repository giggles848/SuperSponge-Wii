@echo off
rem Builds supersponge.dol. Set DEVKITPRO_WIN if devkitPro is not in C:\devkitPro.
cd /d "%~dp0"
if "%DEVKITPRO_WIN%"=="" set "DEVKITPRO_WIN=C:\devkitPro"
set "CHERE_INVOKING=1"
"%DEVKITPRO_WIN%\msys2\usr\bin\bash.exe" -l -c "make -f Makefile.wii -j4"
pause
