@echo off
REM search.bat - search from the command line (run barrels.bat build first).
REM Usage: search.bat words ...
REM        search.bat --page 2 --size 5 angle of attack
REM        search.bat --json stall
REM        search.bat --suggest angle of att     (autocomplete)
REM With no words it starts interactive mode (type a query, press Enter, empty line to quit).
search_cli data\segment %*
exit /b %errorlevel%
