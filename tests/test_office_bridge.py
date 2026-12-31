import sys, pathlib, types,json
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/'windows'))
import office_bridge as b
assert b.target_ip('192.168.1.1')=='192.168.1.1'
for bad in ('127.0.0.1','224.0.0.1','0.0.0.0','example.com'):
    try:b.target_ip(bad)
    except ValueError:pass
    else:raise AssertionError(bad)
assert b.ping_once('192.168.1.1',lambda *a,**k:types.SimpleNamespace(stdout=b'Reply: bytes=32 time<1ms TTL=128'))==0
assert b.ping_once('192.168.1.1',lambda *a,**k:types.SimpleNamespace(stdout=b'Destination host unreachable.')) is None
q=iter([2,None,4]);assert b.ping_probe('192.168.1.1',lambda _:next(q))==(3,33)
assert b.ping_probe('',lambda _:1)==(-1,-1)
assert b.dns_probe('example.com',lambda *a,**k:[1])==1
ps=types.SimpleNamespace(cpu_percent=lambda **k:25,virtual_memory=lambda:types.SimpleNamespace(percent=50),disk_usage=lambda x:types.SimpleNamespace(percent=75),net_io_counters=lambda:types.SimpleNamespace(bytes_recv=1024,bytes_sent=2048))
c=b.Collector(ps);m=b.sample(c,'','','')
assert (m['cpu'],m['ram'],m['disk'],m['gateway_loss'],m['dns'],m['rx'])==(25,50,75,-1,-1,-1)
class Fake:
    def request(self,method,path,body,headers):
        assert method=='POST' and path=='/api/office' and json.loads(body)==m
        return {'ok':True}
assert b.send(Fake(),m)['ok']
print('P7 Office Bridge: explicit targets, ping/timeout/loss, DNS, system metrics and HTTP payload simulation OK')
