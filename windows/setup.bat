@echo off
setlocal
cd /d "%~dp0"
echo MoeDesk Agent P11.6 - checking local Python
if exist ".venv\Scripts\python.exe" goto install
py -3.12 -c "import sys; assert sys.maxsize > 2**32" >nul 2>&1
if not errorlevel 1 (
    py -3.12 -m venv .venv
    if errorlevel 1 goto failed
    goto install
)
py -3 -c "import sys; assert sys.version_info >= (3,10) and sys.maxsize > 2**32" >nul 2>&1
if not errorlevel 1 (
    py -3 -m venv .venv
    if errorlevel 1 goto failed
    goto install
)
python -c "import sys; assert sys.version_info >= (3,10) and sys.maxsize > 2**32" >nul 2>&1
if errorlevel 1 goto failed
python -m venv .venv
if errorlevel 1 goto failed
:install
".venv\Scripts\python.exe" -m pip install -r requirements.txt
if errorlevel 1 goto failed
".venv\Scripts\python.exe" -c "import tkinter, PIL, winrt.windows.media.control, pystray, keyring, serial, psutil, agent_service"
if errorlevel 1 goto failed
echo Setup completed successfully.
if /i not "%~1"=="--quiet" pause
exit /b 0
:failed
echo Setup failed. Preserve the error message. Python 3.12 x64 is the reference version.
echo If a dependency has no wheel for your version, use a fresh folder with Python 3.12.
pause
exit /b 1
