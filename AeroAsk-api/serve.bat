@echo off
REM serve.bat - starts the AeroAsk API on http://localhost:8080 (run barrels.bat build first).
REM Usage: serve.bat [port]
REM Then, in the web app folder, set NEXT_PUBLIC_API_BASE=http://localhost:8080
set PORT=%~1
if "%PORT%"=="" set PORT=8080
aeroserver data\segment %PORT%

git clone https://github.com/Shah-zaibAly/AeroAsk.git
cd AeroAsk\AeroAsk-api
 
.\get_httplib.bat                  (once: downloads third_party\httplib.h)
.\build.bat                        (ends with BUILD OK)
.\index.bat "C:\path\to\Posts.xml"   (lexicon, forward index, inverted index)
.\barrels.bat build balanced 64    (writes data\segment\barrels)


