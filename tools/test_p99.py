"""Linux host regression of production HTTP handlers and offline console."""
from pathlib import Path
import subprocess,tempfile,os
root=Path(__file__).resolve().parents[1]
os.chdir(root)
src=Path('main/pet_http.c').read_text(encoding='utf8')
with tempfile.TemporaryDirectory() as t:
    tmp=Path(t)
    def part(start,stop):
        i=src.index(start)
        return src[i:src.index(stop,i)]
    source=part('static const char *get_string(', '/* 0 = not present')+part('static const char *const office_keys','static void office_values')+part('static bool parse_board(', 'static esp_err_t time_put_handler')
    (tmp/'desk_handlers.h').write_text(source,encoding='utf8')
    args=['gcc','-std=c11','-Wall','-Werror','-O1','-Imain','-Itests/host_stubs','-I'+t,
          'tests/test_p99_desk.c','main/pet_office.c','-l:libcjson.so.1','-o',str(tmp/'desk')]
    if os.getenv('SANITIZE')=='1':args+=['-fsanitize=address,undefined','-no-pie','-fno-omit-frame-pointer']
    subprocess.run(args,check=True)
    subprocess.run([tmp/'desk'],check=True,timeout=15)
subprocess.run(['node','tests/test_p99_console.js'],check=True,timeout=30)
