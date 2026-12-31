@echo off
cd /d "%~dp0"
if not exist .venv\Scripts\python.exe call setup.bat
if errorlevel 1 exit /b 1
.venv\Scripts\python.exe -m pip install "pyinstaller>=6,<7"
if errorlevel 1 exit /b 1
.venv\Scripts\python.exe -m PyInstaller --noconfirm --clean --windowed --name MoeDesk-Agent --collect-all winrt --collect-all pystray --collect-all keyring --hidden-import winrt.windows.media.control --hidden-import winrt.windows.foundation --hidden-import winrt.windows.foundation.collections --hidden-import winrt.windows.media --hidden-import keyring.backends.Windows agent.py
exit /b %errorlevel%
