from pathlib import Path
import sys,subprocess,tempfile,os
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p4.py'],check=True)
subprocess.run(['node','tests/p6_offline.js'],check=True)
with tempfile.TemporaryDirectory() as tmp:
 exe=str(Path(tmp)/'frame')
 subprocess.run(['gcc','-std=c11','-Itests/host_stubs','-Icomponents/rlcd','tests/frame_copy.c','-o',exe],check=True)
 subprocess.run([exe],check=True)
print('P6 host tests passed')
