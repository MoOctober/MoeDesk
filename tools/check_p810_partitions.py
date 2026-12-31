from pathlib import Path
import csv
def size(s):
    s=s.strip()
    return int(s[:-1])*1024**2 if s.endswith('M') else int(s,0)
rows={}
end=0x9000
for line in Path('partitions.csv').read_text().splitlines():
    if not line.strip() or line.startswith('#'):continue
    name,type_,sub,off,n,*_=map(str.strip,next(csv.reader([line])))
    align=0x10000 if type_=='app' else 0x1000
    start=int(off,0) if off else (end+align-1)//align*align
    length=size(n);assert start>=end and start%align==0 and length%0x1000==0
    end=start+length;rows[name]=(start,length)
assert rows['nvs']==(0x9000,0x6000)
assert rows['phy_init']==(0xf000,0x1000)
assert rows['factory']==(0x10000,0x400000)
assert rows['portraits']==(0x410000,0x10000)
assert rows['otadata']==(0x420000,0x2000)
assert rows['ota_0']==(0x430000,0x400000) and rows['ota_1']==(0x830000,0x400000)
assert end<=0x1000000
print('P8.10 OTA partition arithmetic: legacy offsets unchanged, 2 nonoverlapping 4MiB slots within 16MiB')
