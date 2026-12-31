from pathlib import Path
import re
root=Path(__file__).resolve().parents[1]
from build_lyric_downloads import main as prepare_console
prepare_console()
p=root/'console/index.html'
s=p.read_text(encoding='utf8')
def script(path):
    return '<script>'+path.read_text(encoding='utf8').replace('</script','<\\/script')+'</script>'
s=re.sub(r'<link rel="stylesheet" href="([^"]+)">',lambda m:'<style>'+(p.parent/m[1]).read_text(encoding='utf8')+'</style>',s)
s=s.replace('<script src="lyrics.js"></script>',''.join(script(root/'web'/n) for n in ('assets.js','digits.js','preview-core.js'))+script(p.parent/'lyrics.js'))
app=script(p.parent/'app.js')
app=re.sub(r'var MOCK = .*?;', 'var MOCK = true;', app,count=1).replace('var OFFLINE = false;','var OFFLINE = true;')
s=s.replace('<script src="app.js"></script>',app)
(root/'P6-离线体验.html').write_text(s,encoding='utf8')
