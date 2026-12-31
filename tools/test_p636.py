from pathlib import Path
import os,subprocess,sys
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p635.py'],check=True)
subprocess.run([sys.executable,'tests/test_netease_p636.py'],check=True)
print('P6.3.6 regression passed')
