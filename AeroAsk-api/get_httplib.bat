@echo off
REM get_httplib.bat - downloads the one-header HTTP library (cpp-httplib, MIT license) into third_party\
REM Needs curl.exe (included with Windows 10 and 11).
if not exist third_party mkdir third_party
curl -L -o third_party\httplib.h https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.70.0/httplib.h
if errorlevel 1 goto fail
echo Downloaded third_party\httplib.h
exit /b 0
:fail
echo Download failed - check your internet connection
exit /b 1
