@echo off
rem ---------------------------------------------------------------------
rem build_data_wii.bat
rem
rem Builds only the data half of the original SBSPSS pipeline (graphics,
rem actors, levels, scripts, BIGLUMP.BIN and the generated headers).
rem It skips the PlayStation compile that makefile.gaz performs.
rem
rem Usage:  build_data_wii.bat [DEBUG|FINAL] [USA|EUR]
rem Output: out\<TERRITORY>\include\*.h
rem         out\<TERRITORY>\<VERSION>\version\CD\BigLump.Bin
rem Log:    build_data_wii.log
rem ---------------------------------------------------------------------
setlocal
cd /d "%~dp0"

set VER=%1
if "%VER%"=="" set VER=DEBUG
set TERR=%2
if "%TERR%"=="" set TERR=USA

set PATH=%CD%\tools;%CD%\tools\cygwin;%CD%\tools\psyq\bin;%CD%\tools\Perl\bin;%PATH%

echo Building data: VERSION=%VER% TERRITORY=%TERR% > build_data_wii.log
echo Building data: VERSION=%VER% TERRITORY=%TERR%

rem tools\lznp.exe must be a 64-bit build (see Utils\lznp\build_lznp.bat).
rem The original DOS program cannot run on 64-bit Windows.
echo.
echo make is running. All output goes to build_data_wii.log, so this window
echo stays quiet for a long time (the actors alone take several minutes).
echo To watch progress, open another window and run:
echo    powershell -command "Get-Content build_data_wii.log -Wait -Tail 3"
echo Re-running this file later resumes where it stopped.
echo.

tools\make -r -k -f makefile.gfx VERSION=%VER% TERRITORY=%TERR% USER_NAME=CDBUILD all >> build_data_wii.log 2>&1
echo make exit code: %errorlevel% >> build_data_wii.log
echo make exit code: %errorlevel%

echo.
echo Generated headers:
dir /b out\%TERR%\include 2>nul
echo.
echo BigLump:
dir out\%TERR%\%VER%\version\CD\BigLump.Bin 2>nul
echo.
echo Full log: build_data_wii.log
endlocal
