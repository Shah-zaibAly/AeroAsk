@echo off
REM build.bat - compiles all tools. Run from the folder that contains include\, src\ and scripts\.
echo Building forwardindex...
g++ -std=c++17 -O2 -Iinclude src/ForwardIndex.cpp -o forwardindex
if errorlevel 1 goto fail
echo Building invertedindex...
g++ -std=c++17 -O2 -Iinclude src/InvertedIndex.cpp -o invertedindex
if errorlevel 1 goto fail
echo Building barrelbuilder...
g++ -std=c++17 -O2 -Iinclude src/BarrelBuilder.cpp -o barrelbuilder
if errorlevel 1 goto fail
echo Building inverted_lookup...
g++ -std=c++17 -O2 -Iinclude scripts/inverted_lookup.cpp -o inverted_lookup
if errorlevel 1 goto fail
echo Building barrel_lookup...
g++ -std=c++17 -O2 -Iinclude scripts/barrel_lookup.cpp -o barrel_lookup
if errorlevel 1 goto fail
echo Building barrel_bench...
g++ -std=c++17 -O2 -Iinclude scripts/barrel_bench.cpp -o barrel_bench
if errorlevel 1 goto fail
echo Building search_cli...
g++ -std=c++17 -O2 -pthread -Iinclude scripts/search_cli.cpp -o search_cli
if errorlevel 1 goto fail
echo Building add_cli...
g++ -std=c++17 -O2 -pthread -Iinclude scripts/add_cli.cpp -o add_cli
if errorlevel 1 goto fail
if not exist third_party\httplib.h goto noserver
echo Building aeroserver...
g++ -std=c++17 -O2 -pthread -D_WIN32_WINNT=0x0A00 -Iinclude -Ithird_party src/AeroServer.cpp src/semantic_embedding.cpp -o aeroserver -lws2_32
if errorlevel 1 goto fail
goto serverdone
:noserver
echo (skipping aeroserver: run get_httplib.bat first to download third_party\httplib.h)
:serverdone
echo Building parse_check...
g++ -std=c++17 -O2 -Iinclude scripts/parse_check.cpp -o parse_check
if errorlevel 1 goto fail
echo.
echo BUILD OK
exit /b 0
:fail
echo.
echo BUILD FAILED - read the error above
exit /b 1
