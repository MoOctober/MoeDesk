from pathlib import Path
import os,subprocess,tempfile,sys
os.chdir(Path(__file__).resolve().parents[1])
with tempfile.TemporaryDirectory() as tmp:
 exe=str(Path(tmp)/'rotate.exe')
 subprocess.run(['gcc','-std=c11','-Imain','tests/test_rotation.c','-o',exe],check=True)
 subprocess.run([exe],check=True)
print('rotation boundaries OK')
subprocess.run([sys.executable,'tools/test_p1.py'],check=True)
import ctypes.util
if sys.platform.startswith('linux') and ctypes.util.find_library('cjson')=='libcjson.so.1':
 with tempfile.TemporaryDirectory() as tmp:
  src=Path('main/pet_ai.c').read_text(encoding='utf8')
  Path(tmp,'parse.inc').write_text(src[src.index('static cJSON *extract'):src.index('cJSON *pet_ai_request')],encoding='utf8')
  exe=str(Path(tmp)/'parse')
  subprocess.run(['gcc','-std=c11','-I'+tmp,'tests/test_ai_parse.c','-l:libcjson.so.1','-o',exe],check=True)
  subprocess.run([exe],check=True)
else: print('SKIP: AI parser requires Linux libcjson.so.1')
