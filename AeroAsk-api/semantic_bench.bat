@echo off
REM Build and run the standalone semantic embedding smoke benchmark.
REM Usage: semantic_bench.bat path\to\embeddings.vec query_word [query_word ...]
if "%~1"=="" (
  echo Usage: semantic_bench.bat path\to\embeddings.vec query_word [query_word ...]
  exit /b 1
)
g++ -std=c++17 -O2 -Iinclude scripts/semantic_bench.cpp src/semantic_embedding.cpp -o semantic_bench
if errorlevel 1 exit /b 1
semantic_bench %*
exit /b %errorlevel%
