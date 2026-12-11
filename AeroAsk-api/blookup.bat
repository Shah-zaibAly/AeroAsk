@echo off
REM blookup.bat - look up one or more words through the barrels (run barrels.bat build first).
REM Usage: blookup.bat word [word ...]
REM Example: blookup.bat stall aircraft wing stall
if "%~1"=="" goto usage
barrel_lookup data\segment\barrels data\segment %*
exit /b %errorlevel%
:usage
echo Usage: blookup.bat word [word ...]
exit /b 1
