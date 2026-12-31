"""Compile real C modules against host stubs in a disposable test directory."""
from pathlib import Path
import os, sys, tempfile, subprocess
ROOT=Path(__file__).resolve().parents[1]
def check(name, sources, assets=False):
    with tempfile.TemporaryDirectory() as directory:
        root=Path(directory)
        card=root/'card'
        if name!='health':card.mkdir()
        if assets:
            for f,n,b in [('photo1.bin',15000,128),('photo2.bin',15000,85),('artA.bin',5460,129)]:
                (card/f).write_bytes(bytes([b])*n)
        if name=='ota':
            # Exercise the production boot/HTTP predicates with IDF calls stubbed.
            main=(ROOT/'main/main.c').read_text(encoding='utf8')
            api=(ROOT/'main/pet_http.c').read_text(encoding='utf8')
            block=main[main.index('    const esp_partition_t *running=esp_ota_get_running_partition();'):]
            guard=api[api.index('static bool pending_validation('):api.index('static esp_err_t diagnostics_handler(')]
            assert 'if(pending_validation(running))' in api
            (root/'ota_under_test.h').write_text(guard+'\nstatic void verify_boot(void){\n'+block,encoding='utf8')
        exe=root/(name+'.exe')
        cmd=['gcc','-std=c11','-O1','-ffunction-sections','-Wl,--gc-sections',
             '-Itests/host_stubs','-I'+str(root),'-Icomponents/rlcd','-Imain',f'-DPET_SD_PREFIX="{card.as_posix()}"']
        if '--sanitize' in sys.argv:
            cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
        subprocess.run(cmd+sources+['-lm','-o',str(exe)],cwd=ROOT,check=True)
        env=dict(os.environ,MOEDESK_TEST_FRAME=str(root/'status.bin'))
        subprocess.run([str(exe)],cwd=ROOT,timeout=25,check=True,env=env)
        if name=='usb':
            sys.path.insert(0,str(ROOT/'windows'))
            from agent_diagnostics import board_sample
            from usb_transport import receive
            with (root/'status.bin').open('rb') as f:status=receive(f,b'1234')
            metrics=board_sample(status)
            assert metrics and all(v==(2 if k=='sd' else 2**32-1) for k,v in metrics.items())
            print('PASS firmware C to Windows Python: worst-case status frame', (root/'status.bin').stat().st_size, 'bytes including framing')
check('ota',['tests/test_ota_boot.c'])
check('health',['tests/test_health.c','main/pet_health.c'])
check('usb',['tests/test_usb.c'])
check('history',['tests/test_history.c'])
check('candidate',['tests/test_candidate.c','main/pet_media.c','main/pet_office.c','main/pet_storage_path.c'],True)
check('font',['tests/test_font_alignment.c'])
