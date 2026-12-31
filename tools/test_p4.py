from pathlib import Path
import os,subprocess,tempfile,sys
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p3.py'],check=True)
with tempfile.TemporaryDirectory() as tmp:
 exe=str(Path(tmp)/'lease')
 subprocess.run(['gcc','-std=c11','-Wall','-Imain','tests/test_lease.c','main/pet_lyrics.c','-o',exe],check=True)
 subprocess.run([exe],check=True)
subprocess.run([sys.executable,'tests/test_windows.py'],check=True)
# Syntax-check every supplied Python source without producing caches.
for p in Path('windows').glob('*.py'):compile(p.read_text('utf-8'),str(p),'exec')
print('P4 firmware source arbitration and Windows host regression OK')
