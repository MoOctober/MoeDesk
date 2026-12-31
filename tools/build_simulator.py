"""Assemble an entirely local, standalone RLCD simulator from web sources."""
from pathlib import Path
import sys,re
web=Path(__file__).resolve().parents[1]/'web'
def inline(m):
    data=(web/m[1]).read_text(encoding='utf8')
    return '<script>'+data.replace('</script','<\\/script')+'</script>'
s=(web/'index.html').read_text(encoding='utf8').replace('<a href="../P6-离线体验.html">控制台演示</a>','')
s,n=re.subn(r'<script src="([^"]+)"></script>',inline,s)
assert n==6 and '<script src=' not in s
out=Path(sys.argv[1]) if len(sys.argv)>1 else web.parent/'MoeDesk-P10.2.1-Simulator.html'
out.write_text(s,encoding='utf8',newline='\n')
print('Offline simulator:',out.name,out.stat().st_size,'bytes')
