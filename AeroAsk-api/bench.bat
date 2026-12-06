@echo off
REM bench.bat - measures query time and memory with the barrels (run barrels.bat build first).
REM Usage: bench.bat [cache_barrels] [queries_per_length]
REM Example: bench.bat 8 200
barrel_bench data\segment\barrels data\segment %1 %2
exit /b %errorlevel%
