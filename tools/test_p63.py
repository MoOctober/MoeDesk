from pathlib import Path
import os,subprocess,sys
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p621.py'],check=True)
print('P6.3 regression passed (8 categories, 1/3/5 counts, migration and parity)')
