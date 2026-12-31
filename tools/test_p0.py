import pathlib, subprocess, os, sys, re, tempfile
from pathlib import Path
os.chdir(Path(__file__).resolve().parents[1])
def run(*args):subprocess.run(args,check=True)
with tempfile.TemporaryDirectory() as tmp:
 for src in ['test_app','test_text_check']:
  exe=str(Path(tmp)/(src+'.exe'))
  run('gcc','-std=c11','-Wall','-Itests/host_stubs','-Imain','-Icomponents/rlcd',f'tests/{src}.c','-lm','-o',exe)
  run(exe)
for js in ['console/app.js','web/app.js','web/preview-core.js']:run('node','--check',js)
html=Path('console/index.html').read_text(encoding='utf8')
js=Path('console/app.js').read_text(encoding='utf8')
assert set(re.findall(r"\$\('([\w-]+)'\)",js))<=set(re.findall(r'id="([^"]+)"',html))
http=Path('main/pet_http.c').read_text(encoding='utf8')
assert set(re.findall(r"'(/api/[^']+)'",js))<=set(re.findall(r'\.uri = "([^"]+)"',http))
assert '/api/pet' not in http+js
assert len(re.findall(r'#define PET_WIFI_(?:SSID|PASSWORD)\s+""',Path('main/pet_config.h').read_text(encoding='utf8')))==2
run(sys.executable,'tools/check_web_parity.py')
run('node','tests/console_smoke.js')
