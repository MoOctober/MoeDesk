@echo off
setlocal
cd /d "%~dp0"
if not exist ".venv\Scripts\python.exe" goto prepare
".venv\Scripts\python.exe" -c "import tkinter, PIL, winrt.windows.media.control, pystray, keyring, serial, psutil" >nul 2>&1
if errorlevel 1 goto prepare
goto launch
:prepare
call setup.bat --quiet
if errorlevel 1 exit /b 1
:launch
if not exist ".venv\Scripts\pythonw.exe" (
 echo Python GUI runtime missing. Run setup.bat and check installation.
 pause
 exit /b 1
)
start "" ".venv\Scripts\pythonw.exe" "%~dp0agent.py"
exit /b 0
