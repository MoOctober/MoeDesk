from pathlib import Path
from html.parser import HTMLParser
from zipfile import ZipFile
from urllib.parse import unquote_to_bytes
import subprocess,sys,base64,io,os
root=Path(__file__).resolve().parents[1]
os.chdir(root)
class Links(HTMLParser):
    def __init__(self):
        super().__init__();self.links={}
    def handle_starttag(self, tag, attrs):
        if tag=='a':
            a=dict(attrs)
            if a.get('id','').startswith('music-') and 'download' in a:self.links[a['id']]=a
for path in ('console/index.html','P6-离线体验.html'):
    parser=Links();parser.feed(Path(path).read_text(encoding='utf-8'))
    assert len(parser.links)==4
    for id,a in parser.links.items():
        prefix,data=a['href'].split(',',1)
        payload=base64.b64decode(data,validate=True) if ';base64' in prefix else unquote_to_bytes(data)
        expected=(root/'music_resources'/a['download']).read_bytes()
        assert payload==expected,(path,id)
        if a['download'].endswith('.zip'):
            with ZipFile(io.BytesIO(payload)) as z:
                assert z.testzip() is None
                assert any(n.endswith('MoeDesk-Demo.lrc') for n in z.namelist())
                assert any(n.endswith('MoeDesk-Lyric-Guide.txt') for n in z.namelist())
                assert any(n.endswith('setup.bat' if 'Windows' in a['download'] else 'app/build.gradle') for n in z.namelist())
                assert not any('/.venv/' in n or '/__pycache__/' in n or n.endswith('prefs.json') for n in z.namelist())
    print(path,': all 4 downloads decoded byte-for-byte and ZIPs validated')
subprocess.run([sys.executable,'tools/test_p6.py'],check=True)
print('P6.1 tests passed')
