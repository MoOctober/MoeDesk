from pathlib import Path
import subprocess,tempfile,os,sys
os.chdir(Path(__file__).resolve().parents[1])
assert 'f_mkfs' not in Path('main/pet_sdcard.c').read_text()
assert 'nvs_flash_erase' not in Path('main/main.c').read_text()
with tempfile.TemporaryDirectory() as temp:
 p=Path(temp)
 for name,n,v in [('ART0.BIN',5460,0xa5),('ART1.BIN',5459,1),('ART2.BIN',4513,2),('photo.bin',15000,0x81)]:
  (p/name).write_bytes(bytes([v])*n)
 exe=str(p/'check')
 subprocess.run(['gcc','-std=c11','-Itests/host_stubs','-Imain',f'-DPET_SD_PREFIX="{p}"','tests/test_media_read.c','main/pet_media.c','main/pet_storage_path.c','-o',exe],check=True)
 subprocess.run([exe],check=True)
subprocess.run(['node','-e',"""
const pack=require('./web/pack.js'),assert=require('assert');
for(const n of [5460,4512]){
 const a=new Uint8Array(n*32).fill(255);
 for(const i of [0,2,7,8,n*8-1])a.fill(0,i*4,i*4+3);
 const b=pack(a,160);
 assert.equal(b.length,n);assert.equal(b[0],161);assert.equal(b[1],128);assert.equal(b[n-1],1);
}"""],check=True)
print('portrait loader and ink packing OK')
subprocess.run([sys.executable,'tools/test_p0.py'],check=True)
