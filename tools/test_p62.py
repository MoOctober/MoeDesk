from pathlib import Path
import os,subprocess,tempfile,sys,ctypes.util
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p61.py'],check=True)
if ctypes.util.find_library('cjson')=='libcjson.so.1':
    with tempfile.TemporaryDirectory() as tmp:
        exe=str(Path(tmp)/'daily')
        pack=Path(tmp)/'moedesk-offline.tsv';pack.write_bytes(Path('offline_content/moedesk-offline.tsv').read_bytes())
        subprocess.run(['gcc','-std=c11',f'-DDAILY_OFFLINE_PATH="{pack}"','-Wall','-Imain','-Itests/host_stubs','tests/test_daily.c','-l:libcjson.so.1','-o',exe],check=True)
        subprocess.run([exe],check=True)
else:print('SKIP: daily C tests require Linux libcjson.so.1')
print('P6.2 host regression passed')
