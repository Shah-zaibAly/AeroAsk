@echo off
REM barrels.bat - splits the inverted index into barrels (run index.bat first).
REM   barrels.bat report [N]               compare the three rules (writes nothing)
REM   barrels.bat build [rule] [N]         write the barrels; rule = range, hash or balanced (default balanced)
REM Examples:
REM   barrels.bat report
REM   barrels.bat build balanced 64
if /i "%~1"=="report" goto report
set RULE=%~2
if "%RULE%"=="" set RULE=balanced
set N=%~3
if "%N%"=="" set N=64
barrelbuilder data\segment build %RULE% %N%
exit /b %errorlevel%
:report
set N=%~2
if "%N%"=="" set N=64
barrelbuilder data\segment report %N%
exit /b %errorlevel%
