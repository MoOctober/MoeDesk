@echo off
setlocal
cd /d "%~dp0"
if "%~1"=="" (
 echo Usage: flash.bat COM5
 exit /b 2
)
call build.bat
if errorlevel 1 exit /b 1
call idf.py -p "%~1" flash monitor
exit /b %errorlevel%
