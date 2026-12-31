"""Deterministic P9.7 and P9.8 link, privacy and board-observation tests."""
import sys, types, json, tempfile, unittest, logging, threading
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from agent_diagnostics import Observations, board_sample
from agent_link import AgentDevice, identity
from agent_runtime import Runtime
from protocol import DeviceError
from usb_transport import USBError
from agent_report import summarize
import agent_control as ctl

board=dict(boot=238471923,up=9981,free=91000,low=33333,largest=17341,sd=1,io=3,miss=2,wr=1)
reply=dict(device={'version':'0.19.8-p9.8'},health=dict(board,secret='never-report'))
port=types.SimpleNamespace(device='COM4',serial_number='private-sn',location='1-2',vid=1,pid=2)
class Rig:
    def __init__(self):
        self.now=100.
        self.failure=None
        self.items=[port]
        self.off=False
        self.wifi=0
        self.dev=AgentDevice(identity(port),'192.168.11.13','never-report',lambda:self.items,
                            lambda _:self,lambda _:self,lambda:self.now)
    def exchange(self,*args):
        self.now+=.045
        if self.failure:raise self.failure
        return reply
    def request(self,*args,**kw):
        self.wifi+=1
        self.now+=.090
        if self.off:raise OSError()
    def getresponse(self):return types.SimpleNamespace(status=200,read=lambda _:json.dumps(reply).encode())
    def close(self):pass
    def check(self):
        self.dev.next_scan=0
        self.dev.status()
        return self.dev.metrics.read(self.now)

class Diagnostics(unittest.TestCase):
    def test_backoff_wake_and_wifi_failure(self):
        r=Rig()
        r.failure=USBError('busy')
        r.check();r.check()
        self.assertGreater(r.dev.probe_at,r.now)
        r.failure=None
        r.dev.status()
        self.assertEqual(r.dev.transport,'wifi')
        r.dev.wake.set();r.dev.status()
        self.assertEqual(r.dev.transport,'usb')
        r.failure=USBError('busy')
        r.check();r.check()
        r.off=True
        with self.assertRaises(OSError):r.dev.status()
        r.failure=None
        r.dev.status()
        self.assertEqual(r.dev.transport,'usb')
        self.assertEqual(r.dev.usb_errors,0)

    def test_whitelist_and_ttl(self):
        self.assertEqual(board_sample(reply),board)
        for val in (-1,2**32,False,'value',None):self.assertIsNone(board_sample({'health':dict(board,wr=val)}))
        self.assertIsNone(board_sample({'health':dict(board,sd=3)}))
        m=Observations()
        m.success('usb',0,1,reply,True)
        self.assertIsNone(m.read(91)['board'])
        m.success('usb',92,93,{},True)
        self.assertIsNone(m.read(93)['board'])
    def test_timing_and_recovery(self):
        r=Rig()
        self.assertEqual(r.check()['request_ms'],45)
        r.failure=USBError('unplug')
        self.assertEqual(r.check()['events'][-1],(1,'usb','wifi',135,None,135))
        r.off=True
        with self.assertRaises(OSError):r.check()
        r.now+=12
        r.failure=None
        self.assertEqual(r.check()['events'][-1],(2,'wifi','usb',45,12180,12180))
        self.assertEqual(r.dev.switches,2)
        r.items=[]
        r.off=False
        r.check()
        self.assertIn('未发现',r.dev.usb_issue)
        r.items=[port,port]
        r.check()
        self.assertIn('多个',r.dev.usb_issue)
    def test_auth_and_contention(self):
        r=Rig()
        for status in [409,401]:
            r.failure=DeviceError(status)
            with self.assertRaises(DeviceError):r.check()
        r.failure=None
        r.dev.wake.set()
        with self.assertRaises(DeviceError):r.check()
        self.assertEqual(r.wifi,0)
    def test_reconnect_guard(self):
        c=ctl.Supervisor(None,None)
        commands=[]
        c.job=types.SimpleNamespace(kind='run',send=commands.append)
        self.assertTrue(c.reconnect())
        c.auth_lock=True
        self.assertFalse(c.reconnect())
        self.assertEqual(commands,['wake'])
    def test_board_export_and_no_duplicates(self):
        r=Rig()
        r.check()
        r.failure=USBError()
        sample=r.check()
        c=ctl.Supervisor(None,None)
        with tempfile.TemporaryDirectory() as root:
            logger=logging.Logger('unit',level=logging.INFO)
            handler=logging.FileHandler(Path(root)/'agent-events.log',encoding='utf8')
            handler.setFormatter(logging.Formatter('%(asctime)s %(message)s'))
            logger.addHandler(handler)
            with patch.object(ctl,'LOG',logger):
                msg=dict(sample,text='active',mode='wifi',auth=False)
                for t in [10,11,12]:c._receive('health',msg,t)
                msg['board']=dict(board,boot=111223344,up=1)
                c._receive('health',msg,15)
            handler.close()
            raw=(Path(root)/'agent-events.log').read_text(encoding='utf8')
            report=summarize(root)
            self.assertEqual(raw.count('link change'),1)
            self.assertIn('重启迹象 1 次',report)
            self.assertIn('最长 135 ms',report)
            self.assertIn('超过 15 秒 0 次',report)
            self.assertIn('资源读取 2',report)
            for key in ('192.168.11.13','never-report','private-sn','238471923','111223344'):
                self.assertNotIn(key,raw+report)
    def test_health_does_not_wait_on_serial_lock(self):
        r=Rig()
        obj=Runtime(dict(pair=identity(port),ip='',lyrics=False,monitor=False,
                         gateway='',server='',dns=''),'test',device_factory=lambda *a:r.dev)
        with r.dev.guard:
            t=threading.Thread(target=obj.health)
            t.start();t.join(1)
            self.assertFalse(t.is_alive())
    def test_active_traffic_sampling(self):
        now=[1000.]
        polled=[]
        def send(d,p):d.last_ok=now[0]
        dev=types.SimpleNamespace(transport='usb',auth_failed=False,last_ok=1000.,pair=True,
                    status=lambda:polled.append(now[0]))
        cfg=dict(pair=identity(port),ip='',lyrics=False,monitor=True,gateway='',server='',dns='')
        obj=Runtime(cfg,'test',device_factory=lambda *a:dev,collector_factory=object,
                    sampler=lambda *a:{},sender=send)
        class Timer:
            def is_set(self):
                dev.last_ok=now[0]
                return now[0]>1120
            def wait(self,delay):now[0]+=delay
        obj.stop_event=Timer()
        with patch('agent_runtime.time.monotonic',lambda:now[0]):obj.monitor()
        self.assertEqual(polled,[1000,1060,1120])
    def test_monitor_fault_does_not_suppress_status(self):
        def fail():raise OSError('local sensor')
        dev=types.SimpleNamespace(transport='usb',auth_failed=False,last_ok=0.,pair=True)
        cfg=dict(pair=identity(port),ip='',lyrics=False,monitor=True,gateway='',server='',dns='')
        obj=Runtime(cfg,'test',device_factory=lambda *a:dev,collector_factory=fail)
        dev.status=obj.stop_event.set
        t=threading.Thread(target=obj.monitor,daemon=True)
        t.start();t.join(1)
        self.assertTrue(obj.stop_event.is_set())
        self.assertIn('采集失败',obj.office_status)
    def test_seven_days_board(self):
        m=Observations()
        c=ctl.Supervisor(None,None)
        counts={}
        def record(fmt,*args):counts[fmt.split()[0]]=counts.get(fmt.split()[0],0)+1
        with patch.object(ctl.LOG,'info',side_effect=record):
            for t in range(0,7*86400,60):
                on='usb' if (t//1800)%2==0 else 'wifi'
                m.success(on,t,t+.05,dict(health=dict(board,up=t)),True)
                c._receive('health',dict(m.read(t+.1),text='ok',auth=False,mode=on),t)
        self.assertEqual(counts['board'],2016)
        self.assertEqual(counts['heartbeat'],2016)
        self.assertEqual(counts['link'],335)
        self.assertEqual(len(m.read(604800)['events']),16)
        self.assertEqual(c.switches,335)
if __name__=='__main__':unittest.main(verbosity=2)
