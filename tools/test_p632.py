from pathlib import Path
import os,subprocess,sys
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p631.py'],check=True)
subprocess.run([sys.executable,'tests/test_netease.py'],check=True)
print('P6.3.2 NetEase regression passed')
