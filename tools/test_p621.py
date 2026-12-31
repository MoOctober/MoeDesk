from pathlib import Path
import os,subprocess,tempfile,sys
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p62.py'],check=True)
with tempfile.TemporaryDirectory() as tmp:
    exe=str(Path(tmp)/'candidate')
    for name,size,v in [('photo1.bin',15000,0x80),('photo2.bin',15000,0x55),('artA.bin',5460,0x81)]:
        Path(tmp,name).write_bytes(bytes([v])*size)
    subprocess.run(['gcc','-std=c11',f'-DPET_SD_PREFIX="{tmp}"','-Itests/host_stubs','-Imain','-Icomponents/rlcd','tests/test_candidate.c','main/pet_media.c','main/pet_office.c','main/pet_storage_path.c','-lm','-o',exe],check=True)
    subprocess.run([exe],check=True)
print('P6.2.1 regression passed')
