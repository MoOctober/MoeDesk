from pathlib import Path
import os,subprocess,sys
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p636.py'],check=True)
subprocess.run([sys.executable,'tests/test_reference_p64.py'],check=True)
print('P6.4 regression passed')
