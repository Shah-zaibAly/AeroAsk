@echo off
setlocal
REM Run from AeroAsk-api root after copying the files from this package.
if not exist third_party\httplib.h (
  echo Missing third_party\httplib.h. Run get_httplib.bat first.
  exit /b 1
)
echo Building AeroAsk API with semantic search...
g++ -std=c++17 -O2 -pthread -D_WIN32_WINNT=0x0A00 -Iinclude -Ithird_party src/AeroServer.cpp src/semantic_embedding.cpp -o aeroserver_semantic.exe -lws2_32
if errorlevel 1 (
  echo BUILD FAILED
  exit /b 1
)
echo BUILD OK: aeroserver_semantic.exe
