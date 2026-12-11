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