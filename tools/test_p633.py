from pathlib import Path
import os,subprocess,sys
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p632.py'],check=True)
subprocess.run([sys.executable,'tests/test_netease_editions.py'],check=True)
print('P6.3.3 NetEase editions regression passed')
