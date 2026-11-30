@echo off
REM index.bat - builds the lexicon, the forward index and the inverted index.
REM Usage: index.bat path\to\Posts.xml [segment_folder]
REM Example: index.bat sample\Posts_2000.xml
REM Example: index.bat "C:\Users\you\Downloads\aviation.stackexchange.com\Posts.xml"
if "%~1"=="" goto usage
set SEG=%~2
if "%SEG%"=="" set SEG=data\segment
echo Step 1/2: lexicon + forward index
forwardindex "%~1" "%SEG%"
if errorlevel 1 goto fail
echo Step 2/2: inverted index
invertedindex "%SEG%"
if errorlevel 1 goto fail
echo.
echo INDEX OK - written to %SEG%
exit /b 0
:usage
echo Usage: index.bat path\to\Posts.xml [segment_folder]
exit /b 1
:fail
echo.
echo INDEXING FAILED - read the error above
exit /b 1
