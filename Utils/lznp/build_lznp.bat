@echo off
rem ---------------------------------------------------------------------
rem build_lznp.bat
rem
rem Builds Utils\lznp\lznp.cpp with MSYS2 MinGW-w64 g++ and installs it as
rem tools\lznp.exe. The original 16-bit program is kept as
rem tools\lznp_dos.exe.bak.
rem
rem Needs MSYS2 with the mingw-w64 toolchain (pacman -S mingw-w64-x86_64-gcc).
rem Change GCCDIR if MSYS2 is installed somewhere else.
rem ---------------------------------------------------------------------
setlocal
cd /d "%~dp0\.."
cd ..
set ROOT=%CD%
set GCCDIR=C:\msys64\mingw64\bin

if not exist "%GCCDIR%\g++.exe" (
  echo g++ not found in %GCCDIR%
  echo Install MSYS2 and run: pacman -S mingw-w64-x86_64-gcc
  exit /b 1
)
set PATH=%GCCDIR%;%PATH%

"%GCCDIR%\g++.exe" -O2 -std=c++11 -static -o "%ROOT%\tools\lznp_new.exe" "%ROOT%\Utils\lznp\lznp.cpp"
if errorlevel 1 (
  echo build failed
  exit /b 1
)

rem Round-trip check on a real file from the repo
set TESTIN=%ROOT%\Utils\lznp\lznp.cpp
"%ROOT%\tools\lznp_new.exe" -Q "%TESTIN%" "%TEMP%\lznp_test.lz"
"%ROOT%\tools\lznp_new.exe" -d "%TEMP%\lznp_test.lz" "%TEMP%\lznp_test.out"
fc /b "%TESTIN%" "%TEMP%\lznp_test.out" >nul
if errorlevel 1 (
  echo round trip failed, tools\lznp.exe left untouched
  exit /b 1
)
del "%TEMP%\lznp_test.lz" "%TEMP%\lznp_test.out"

if not exist "%ROOT%\tools\lznp_dos.exe.bak" copy "%ROOT%\tools\lznp.exe" "%ROOT%\tools\lznp_dos.exe.bak" >nul
copy /y "%ROOT%\tools\lznp_new.exe" "%ROOT%\tools\lznp.exe" >nul
del "%ROOT%\tools\lznp_new.exe"
echo tools\lznp.exe replaced. Original saved as tools\lznp_dos.exe.bak
endlocal
