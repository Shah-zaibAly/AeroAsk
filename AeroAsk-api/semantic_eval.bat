@echo off
setlocal
REM Run from AeroAsk-api root. Requires MinGW g++ and the existing index files.
if "%~3"=="" (
  echo Usage: semantic_eval.bat ^<SEGMENT_DIR^> ^<EMBEDDINGS.vec^> ^<qrels.tsv^>
  exit /b 1
)
g++ -std=c++17 -O2 -pthread -Iinclude scripts/semantic_eval.cpp src/semantic_embedding.cpp -o semantic_eval.exe
if errorlevel 1 exit /b 1
semantic_eval.exe "%~1" "%~2" "%~3"
