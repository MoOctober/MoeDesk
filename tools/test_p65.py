from pathlib import Path
import os,sys,subprocess,tempfile
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p64.py'],check=True)
with tempfile.TemporaryDirectory() as d:
    exe=str(Path(d)/'storage_path')
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-Imain','tests/test_storage_path.c','main/pet_storage_path.c','-o',exe],check=True)
    subprocess.run([exe],check=True)
subprocess.run(['node','tests/test_storage_mock.js'],check=True)
print('P6.5 host regression passed; real ESP-IDF/FAT and browser checks are separate.')
