"""P9.6. Deterministic schedule including timeouts and real spawn smoke tests."""
from pathlib import Path
import json, os, sys, time, tempfile, types, unittest, threading, multiprocessing as mp
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
import agent_control as ac
import agent_service as service
import agent_config as config
import agent_report
import agent_link as link
import agent_runtime as runtime
from protocol import DeviceError
from usb_transport import USBError

PAIR=dict(vid=1,pid=2,serial='test',location='slot')
BASE=config.clean(dict(pair=PAIR,ip='',autostart=False))
EDIT=dict(BASE,offset=42)
PW='unit-test-secret'


class Clock:
    def __init__(self): self.t=100.
    def __call__(self): return self.t
    def step(self,dt): self.t+=dt


class Fake:
    def __init__(self,kind,*args):
        self.kind=kind;self.mail=[];self.commands=[];self.up=True;self.ended=0;self.disposed=False
    def send(self,k): self.commands.append(k)
    def messages(self):
        while self.mail:yield self.mail.pop(0)
    def alive(self):return self.up
    def end(self):self.ended+=1;self.up=False
    def dispose(self):assert not self.up;self.disposed=True


class Actions(unittest.TestCase):
    def setUp(self):
        self.time=Clock();self.saved=[];self.jobs=[]
        def factory(kind,*args):
            assert not self.jobs or self.jobs[-1].disposed
            j=Fake(kind,*args);self.jobs.append(j);return j
        def store(d,slot):
            self.saved.append((d,slot));return d
        self.c=ac.Supervisor(BASE,PW,factory,self.time,store)
    def step(self,dt=.1):
        self.time.step(dt);self.c.tick()
    def done(self,*msgs):
        j=self.c.job;j.mail.extend(msgs);j.up=False;self.step()
    def start_check(self):
        self.c.save(EDIT,PW);self.done()
        self.assertEqual(self.c.job.kind,'check')
    def test_startup_stall(self):
        from agent import startup_password
        event=threading.Event()
        try:
            self.assertIsNone(startup_password(lambda:event.wait(2),.03))
            self.assertEqual(startup_password(lambda:PW),PW)
        finally:event.set()
        old=self.c.job
        self.step(10.5)
        self.assertEqual(old.ended,1)
        self.step()
        self.assertEqual(self.c.restarts,1)

    def test_reclaim_75sec_hang(self):
        c=self.c;old=c.job
        c.save(EDIT,PW)
        self.assertEqual(old.commands,['stop'])
        self.step(1.7);self.assertEqual(old.ended,1)
        self.step();self.assertEqual(c.job.kind,'check')
        self.done(('prepared',(EDIT,1)))
        self.assertEqual(self.saved,[(EDIT,1)])
        self.done(('finished',''))
        self.assertEqual(c.job.kind,'run');self.assertFalse(c.busy)
        self.assertEqual(c.saved,1)
    def test_deadline_ignores_late_result(self):
        self.start_check();c=self.c
        c.job.mail.append(('prepared',(EDIT,1)))
        self.step(9.5)
        self.assertIn('超时',c.note);self.assertEqual(c.job.kind,'finish')
        self.done(('finished',''))
        self.assertFalse(c.busy);self.assertFalse(self.saved);self.assertEqual(c.cfg,BASE)
    def test_cancel_ignores_queued_success(self):
        self.start_check();c=self.c
        c.job.mail.append(('prepared',(EDIT,1)))
        c.cancel();self.step();self.done(('finished',''))
        self.assertEqual(c.cfg,BASE);self.assertEqual(self.saved,[])
        self.assertEqual(c.job.kind,'run')
    def test_cancel_during_stop_and_repeated_click(self):
        c=self.c;c.save(EDIT,PW);c.save(BASE,'wrong')
        c.cancel();self.step();self.done(('finished',''))
        self.assertEqual([j.kind for j in self.jobs],['run','finish','run'])
        self.assertFalse(self.saved)
    def test_pause_validation_error_and_resume(self):
        c=self.c
        c.pause_or_resume();self.done()
        self.assertIsNone(c.job)
        c.save(EDIT,PW);self.step()
        self.done(('error',('管理口令不正确','DeviceError')))
        self.done(('finished',''))
        self.assertIn('口令',c.note);self.assertTrue(c.paused);self.assertIsNone(c.job)
        c.pause_or_resume();self.step()
        self.assertEqual(c.job.kind,'run')
    def test_invalid_form_does_not_stop(self):
        self.c.save(dict(EDIT,offset='oops'),PW)
        self.assertIn('整数',self.c.note)
        self.assertEqual(self.c.job.commands,[])
        self.c.save(dict(EDIT,ip='8.8.8.8'),PW)
        self.assertFalse(self.c.busy)
    def test_commit_failure_and_quit_during_save(self):
        self.start_check()
        def deny(*a):raise PermissionError
        self.c.publish=deny
        self.done(('prepared',(EDIT,1)))
        self.done(('finished',''))
        self.assertIn('原设置保留',self.c.note)
        self.start_check();self.c.quit();self.step()
        self.assertTrue(self.c.closed);self.assertFalse(self.saved)
    def test_unexpected_exit_and_auth_latch(self):
        c=self.c;self.done()
        self.assertFalse(c.job);self.step(2.2)
        self.assertEqual(c.job.kind,'run')
        self.done(('health',dict(text='bad',mode='waiting',auth=True)))
        self.step(75);self.assertIsNone(c.job)
    def test_hung_service_and_sleep(self):
        c=self.c
        self.step(60);self.assertIn('wake',c.job.commands)
        self.step(9);self.step(7);self.step()
        self.assertEqual(c.restarts,1)
        self.step(2.1);self.assertEqual(c.job.kind,'run')
    def test_wedged_finish_is_bounded(self):
        self.start_check()
        self.done(('prepared',(EDIT,1)))
        self.step(2.6);self.step()
        self.assertEqual(self.c.saved,1);self.assertFalse(self.c.busy)
        self.assertIn('自启',self.c.note)


class Vault(unittest.TestCase):
    def test_legacy_and_atomic_credential_change(self):
        values={config.SECRET:PW}
        def write(key,pw,remember):
            if remember:values[key]=pw
            else:values.pop(key,None)
        with tempfile.TemporaryDirectory() as tmp,patch.object(config,'FILE',Path(tmp)/'agent.json'), \
             patch.object(config.prefs,'load_password',lambda k:values.get(k,'')), \
             patch.object(config.prefs,'save_password',write):
            config.FILE.write_text(json.dumps(BASE))
            self.assertEqual(config.password(),PW)
            slot=config.prepare(EDIT,'new-test-key')
            self.assertEqual(config.password(),PW)
            with patch.object(Path,'replace',side_effect=OSError):
                with self.assertRaises(OSError):config.commit(EDIT,slot)
            self.assertEqual(config.password(),PW)
            self.assertEqual(config.read(),BASE)
            config.clean_spare();self.assertEqual(len(values),1)
            config.save(dict(EDIT,password='bad'),'new-test-key')
            self.assertEqual(config.password(),'new-test-key')
            self.assertEqual(config.clean(config.read()),EDIT)
            self.assertNotIn('password',config.read())
            self.assertNotIn('new-test-key',config.FILE.read_text())
            config.save(BASE,'third-test')
            self.assertEqual(config.password(),'third-test')
            self.assertEqual(len(values),1)
    def test_kept_pair_must_authenticate(self):
        with patch.object(service,'AgentDevice') as dev, patch.object(config,'prepare') as prep:
            dev.return_value.status.side_effect=DeviceError(401)
            with self.assertRaises(DeviceError):service.validate(EDIT,PW,None,lambda *_:None)
            prep.assert_not_called();dev.return_value.close.assert_called_once()
    def test_new_pair_validation(self):
        posted=[]
        with patch.object(service,'verify_pair',return_value=PAIR),patch.object(config,'prepare',return_value=1):
            service.validate(dict(EDIT,pair=None),PW,'COM4',lambda *e:posted.append(e))
        self.assertEqual(posted[-1],('prepared',(EDIT,1)))


class Failover(unittest.TestCase):
    def test_auth_rejection_busy_and_logical_errors(self):
        p=types.SimpleNamespace(vid=1,pid=2,serial_number='test',location='slot',device='COM3')
        calls=[]
        class Link:
            def __init__(self,c):pass
            def exchange(self,*a):raise DeviceError(code)
        for code in (409,400,401):
            dev=link.AgentDevice(PAIR,'192.168.1.9',PW,lambda:[p],Link,lambda host:calls.append(host))
            with self.assertRaises(DeviceError):dev.status()
            self.assertEqual(dev.auth_failed,code==401)
            self.assertFalse(calls)
    def test_stale_probes_and_no_thread_leak(self):
        clock=Clock();stop=threading.Event()
        gate=threading.Event()
        def ping(k):gate.wait(1);return 7,0
        p=runtime.NetworkSample(dict(BASE,gateway='192.168.1.1'),clock,ping=ping)
        try:
            r=p.read(stop);first=p.thread
            self.assertEqual(r['gateway_loss'],-1)
            for _ in range(100):p.read(stop)
            self.assertIs(first,p.thread)
            clock.step(31);gate.set();first.join(1)
            stop.set()
            self.assertEqual(p.read(stop)['gateway_ms'],-1)
        finally:gate.set()
    def test_wifi_backoff_does_not_delay_usb(self):
        clock=Clock();available=[];attempts=[]
        def down(h):attempts.append(h);raise TimeoutError()
        d=link.AgentDevice(PAIR,'192.168.1.9',PW,lambda:available,connect=down,clock=clock)
        for _ in range(12):
            with self.assertRaises(OSError):d.status()
        self.assertEqual(len(attempts),1)
        d.link_factory=lambda port:types.SimpleNamespace(exchange=lambda *a:{'device':{'version':'ok'},'transport':'usb'},close=lambda:None)
        available.append(types.SimpleNamespace(vid=1,pid=2,serial_number='test',location='slot',device='COM8'))
        d.wake.set();self.assertEqual(d.status()['transport'],'usb')
        self.assertEqual(d.com,'COM8')


def frozen_worker(conn,kind,args):
    conn.send(('phase','blocked'))
    time.sleep(75)


def check_after_hang(conn,kind,args):
    if kind=='run':
        conn.send(('phase','blocked'))
        time.sleep(75)
    elif kind=='check':
        conn.send(('prepared',(args[0],1)))
    elif kind=='finish':
        conn.send(('finished',''))


class LongRunModel(unittest.TestCase):
    def test_seven_day_virtual_schedule(self):
        # Virtual monotonic clock, 604800 seconds. No assertion of hardware uptime.
        clock=Clock()
        c=ac.Supervisor(BASE,PW,Fake,clock)
        with patch.object(ac.LOG,'info') as log:
            for i in range(7*24*360):
                clock.step(10)
                mode='wifi' if i%360 in (1,2) else 'usb'
                c.job.mail.append(('health',dict(text='active',mode=mode,auth=False,rss_kib=20480)))
                c.tick()
            self.assertEqual(c.switches,336)
            self.assertEqual(c.restarts,0)
            self.assertFalse(c.busy)
            self.assertEqual(sum('heartbeat' in row.args[0] for row in log.call_args_list),2016)
    def test_report_rotation(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            (root/'agent-events.log.1').write_text(
                '2026-12-29 08:00:00,001 transport=usb\n'
                '2026-12-29 08:00:00,002 heartbeat mode=usb rss_kib=20480\n'
                '2026-12-29 08:01:00,000 transport=waiting\n')
            (root/'agent-events.log').write_text(
                '2026-12-29 08:09:10,004 transport=wifi\n'
                '2026-12-29 08:09:10,005 heartbeat mode=wifi rss_kib=24576\n')
            report=agent_report.summarize(root)
            self.assertIn('20.0–24.0',report)
            self.assertIn('通信方式切换  1 次',report)
            self.assertIn('分钟的记录间隔  1',report)
    def test_malformed_slot_preserves_previous_secret(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(config,'FILE',Path(tmp)/'agent.json'), \
             patch.object(config.prefs,'save_password') as save:
            config.FILE.write_text('{"credential_slot":12}')
            with self.assertRaises(ValueError):config.prepare(EDIT,PW)
            with self.assertRaises(ValueError):config.clean_spare()
            save.assert_not_called()
    def test_repeated_disconnects_with_same_lease(self):
        devices=[]
        class Pipe:
            def __init__(self,port):self.port=port
            def exchange(self,op,pw,client,data):
                leases.add(client)
                return {'device':{'version':'test'},'transport':'usb'}
            def close(self):pass
        leases=set()
        d=link.AgentDevice(PAIR,'192.168.1.8',PW,lambda:devices,Pipe)
        def wifi(self,*args,**kwargs):
            leases.add(self.client)
            return {'device':{'version':'test'}}
        with patch.object(link.Device,'request',wifi):
            for i in range(100):
                devices[:]=[types.SimpleNamespace(vid=1,pid=2,serial_number='test',location='slot',device='COM'+str(i+1))]
                d.next_scan=0;d.status();self.assertEqual(d.transport,'usb')
                devices.clear();d.next_scan=0;d.status();self.assertEqual(d.transport,'wifi')
        self.assertEqual(d.switches,199)
        self.assertEqual(leases,{d.client})


def blocked_check(conn,kind,args):
    if kind=='check':
        conn.send(('phase','验证设备'))
        time.sleep(75)
    elif kind=='finish':
        conn.send(('finished',''))


class ProcessSmoke(unittest.TestCase):
    def test_real_validation_timeout(self):
        saved=[]
        c=ac.Supervisor({},'',factory=lambda k,*a:service.Job(k,*a,target=blocked_check),
                        publish=lambda *args:saved.append(args))
        start=time.monotonic()
        c.save(EDIT,PW)
        while time.monotonic()-start<12 and '超时' not in c.note:
            c.tick()
            time.sleep(.025)
        elapsed=time.monotonic()-start
        while c.busy and time.monotonic()-start<15:
            c.tick()
            time.sleep(.025)
        self.assertIn('超时',c.note)
        self.assertFalse(saved)
        self.assertFalse(c.busy)
        self.assertIsNone(c.job)
        self.assertLess(elapsed,10.3)
        print(f'Blocked validation, real deadline feedback: {elapsed:.2f}s',flush=True)

    def test_actual_stuck_child_to_saved(self):
        saved=[]
        def commit(data,slot):
            saved.append(data);return data
        c=ac.Supervisor(BASE,PW,factory=lambda k,*a:service.Job(k,*a,target=check_after_hang),publish=commit)
        try:
            self.assertTrue(c.job.pipe.poll(5))
            start=time.monotonic()
            c.save(EDIT,PW)
            while not c.saved and time.monotonic()-start<10:
                c.tick();time.sleep(.03)
            self.assertEqual(saved,[EDIT])
            self.assertEqual(c.saved,1)
            print(f'Blocked worker to saved, real processes with simulated validation: {time.monotonic()-start:.2f}s', flush=True)
        finally:
            c.quit()
            deadline=time.monotonic()+4
            while not c.closed and time.monotonic()<deadline:
                c.tick();time.sleep(.04)
    def test_actual_stuck_child_and_reap(self):
        before=time.monotonic()
        c=ac.Supervisor(BASE,PW,factory=lambda k,*a:service.Job(k,*a,target=frozen_worker))
        proc=c.job.process
        self.assertTrue(c.job.pipe.poll(4))
        c.quit()
        while not c.closed and time.monotonic()-before<6:
            c.tick();time.sleep(.03)
        self.assertTrue(c.closed)
        self.assertNotIn(proc,mp.active_children())
    def test_real_spawn_and_exit(self):
        d=dict(BASE,monitor=False,lyrics=False)
        j=service.Job('run',d,PW,'a'*32)
        try:
            self.assertTrue(j.pipe.poll(5))
            self.assertIn('health',[k for k,v in j.messages()])
            j.send('stop');j.process.join(3)
            self.assertFalse(j.alive());self.assertEqual(j.process.exitcode,0)
        finally:
            j.end();j.process.join(1);j.dispose()


if __name__=='__main__':
    mp.freeze_support()
    unittest.main(verbosity=2)
