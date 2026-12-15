@echo off
set MODEL=%~1
if "%MODEL%"=="" set MODEL=models\aviation.vec
if not exist "%MODEL%" (
  echo Missing embedding model: %MODEL%
  echo See models\README.txt
  exit /b 1
)
aeroserver.exe data\segment 8080 16 "%MODEL%"
