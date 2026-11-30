@echo off
REM lookup.bat - look up one word in the inverted index.
REM Usage: lookup.bat word [how_many_results]
REM Example: lookup.bat stall 5
if "%~1"=="" goto usage
inverted_lookup data\segment %1 %2
exit /b %errorlevel%
:usage
echo Usage: lookup.bat word [how_many_results]
exit /b 1
