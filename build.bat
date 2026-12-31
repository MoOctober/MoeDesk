@echo off
setlocal
cd /d "%~dp0"
where idf.py >nul 2>&1
if errorlevel 1 (
 echo Open ESP-IDF 5.5 Command Prompt first.
 exit /b 1
)
call idf.py build
exit /b %errorlevel%
