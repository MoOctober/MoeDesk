from pathlib import Path
import os,sys,subprocess
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p65.py'],check=True)
subprocess.run(['node','tests/test_media_mock.js'],check=True)
subprocess.run(['node','tests/test_media_ui.js'],check=True)
print('P6.8 host tests passed; ESP-IDF, hardware and Chromium tests separate.')
