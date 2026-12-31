"""P10.0 host tests. Fictional timestamps and text, no media or provider access."""
from pathlib import Path
from dataclasses import replace
import json,queue,sys,threading,time,tempfile,unittest
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from lrc import Library,parse,with_translation
from lyric_cache import LyricCache
from lyric_session import SongSession,display
from media import WindowsMedia,TimelineClock,Track
from netease import OnlineLyrics,Lookup,lyric_for
import worker,agent_control,agent_runtime

A=Track('test-player','Demo-A','Studio',0,True,'Disk A',90000,'123')
B=replace(A,title='Demo-B',netease_id='124')
TEXT='[00:00.00]Test 1\n[00:02.00]Test 2\n[00:04.00]Test 3'
CN='[00:00.09]测试一\n[00:02.09]测试二\n[00:04.09]测试三'

def wait_for(fn,limit=2):
    end=time.monotonic()+limit
    while time.monotonic()<end:
        x=fn()
        if x:return x
        time.sleep(.005)
    raise AssertionError('timed out')

class FakeDevice:
    def __init__(self):
        self.frames=[];self.transport='usb';self.auth_failed=False
        self.last_ok=time.monotonic();self.issue=self.usb_issue='';self.switches=0
    def status(self):return {'lyrics_policy':'auto'}
    def send(self,payload,mode):self.frames.append((payload,mode))
    def clear(self):pass
class FakePlayer:
    track=A
    def poll(self,query):return self.track

class Playback(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder=Path(self.tmp.name)
        # Any unintended network call must fail the test, including background calls.
        self.net=patch('urllib.request.OpenerDirector.open',side_effect=AssertionError('network disabled'))
        self.no_calls=self.net.start()
        self.addCleanup(self.net.stop)
        self.addCleanup(self.no_calls.assert_not_called)
    def write(self,name,text):
        (self.folder/name).write_text(text,encoding='utf8')
    def start(self,async_scan=False):
        self.dev=FakeDevice()
        self.w=w=worker.Worker(queue.Queue(),queue.Queue(),lambda *_:self.dev)
        w.media=FakePlayer()
        w.command('start',dict(ip='192.168.4.1',password='fake',mode='auto',filter='',offset=0,
                  folder=str(self.folder),agent_mode=async_scan,online=False,position=0,title='',artist=''))
        return w
    def poll(self):
        self.w.poll()
        result=None
        while not self.w.outbox.empty():
            k,v=self.w.outbox.get_nowait()
            if k=='lyric_snapshot':result=v
        return result
    def test_local_pair_and_nearest(self):
        self.write('Demo-A.lrc',TEXT)
        self.write('Demo-A.zh-CN.lrc',CN)
        lib=Library();lib.scan(self.folder)
        self.assertEqual((len(lib.entries),lib.paired),(1,1))
        self.assertEqual(lib.match(A.title,A.artist).lrc.display_at(2200),('Test 2','测试二'))
        base=parse('[00:00.00]a\n[00:00.50]b\n[00:02]c')
        paired=with_translation(base,parse('[00:00.48]乙\n[00:03]丙'))
        self.assertEqual(paired.translations,('','乙',''))
        self.assertEqual(paired.display_at(0),('a','b'))
        self.assertEqual(parse('[00:01]Test\n[00:01]测试\n[00:04]Next').display_at(1200),('Test','测试'))
    def test_mismatched_sidecar_and_editions(self):
        head='[ti:Demo-A]\n[ar:Studio]\n'
        self.write('one.lrc',head+'[al:Disk A]\n[length:01:30]\n'+TEXT)
        self.write('one.trans.lrc','[ar:Other]\n'+CN)
        self.write('two.lrc',head+'[al:Disk B]\n[length:01:33]\n'+TEXT)
        lib=Library();lib.scan(self.folder)
        self.assertIsNone(lib.match('Demo-A','Studio'));self.assertTrue(lib.ambiguous)
        self.assertEqual(lib.match('Demo-A','Studio','Disk B').path.name,'two.lrc')
        self.assertEqual(lib.match('Demo-A','Studio','',90000).path.name,'one.lrc')
        self.assertEqual(lib.paired,0)
        self.assertIsNone(lib.match('Demo-A','Studio','',260000))
        self.assertIsNone(lib.match('Demo-A','Other'))
    def test_translation_channels_fill_holes(self):
        payload={'lrc':{'lyric':TEXT},'tlyric':{'lyric':'[00:00]测试一\n[00:22]丢弃'},
                 'ytlrc':{'lyric':'[00:02]测试二'},'ytlyric':{'lyric':'[4000,500](4000,400,0)测试三'}}
        lrc=lyric_for('123',lambda *_:payload)
        self.assertEqual(lrc.translations,('测试一','测试二','测试三'))
        payload['lrc']['lyric']='[00:00]Test\n[00:05]'
        payload['yrc']={'lyric':'[0,900](0,400,0)A\n[2000,600](2000,500,0)B'}
        self.assertEqual(lyric_for('123',lambda *_:payload).lines,('A','B'))
    def test_clock_jitter_pause_seek_speed(self):
        now=[0.0];clock=TimelineClock(lambda:now[0])
        for i in range(61):
            now[0]=i/10
            pos,estimated=clock.update(('a',),i%2*40,i%2*40,True,90000)
        self.assertEqual((pos,estimated),(6000,True))
        self.assertEqual(clock.update(('a',),0,0,False,90000)[0],6000)
        now[0]=9;self.assertEqual(clock.update(('a',),0,0,True,90000,2)[0],6000)
        now[0]=10;self.assertEqual(clock.update(('a',),0,0,True,90000,2)[0],8000)
        self.assertEqual(clock.update(('a',),41000,41000,True,90000)[0],41000)
        self.assertEqual(clock.update(('a',),0,0,True,90000)[0],0)
    def test_metadata_gaps_and_different_edition(self):
        now=[0.0];m=WindowsMedia();self.addCleanup(m.close)
        m.timeline=TimelineClock(lambda:now[0])
        def sample(album='',sid='',duration=None):
            return m.snapshot('player','Title','Artist',album,sid,0,True,duration,1)
        sample();now[0]=3;self.assertEqual(sample('album','15',120000).position,3000)
        now[0]=3.3;self.assertIsNone(m.missing())
        now[0]=4;tr=sample()
        self.assertEqual((tr.position,tr.album,tr.netease_id,tr.duration),(4000,'album','15',120000))
        now[0]=5;self.assertEqual(sample('other','16',124000).position,0)
        now[0]=7;self.assertIsNone(m.missing())
        now[0]=9;self.assertEqual(sample().position,0)
    def test_quick_switch_bounded_out_of_order(self):
        slow=threading.Event();start=threading.Event();now=[1.]
        self.addCleanup(slow.set)
        def get(t):
            if t==A:start.set();slow.wait(2)
            return Lookup(parse('[00:00]'+t.title),'mock')
        q=OnlineLyrics(get,lambda:now[0]);q.get(A);self.assertTrue(start.wait(1))
        now[0]+=.3;q.get(B)
        self.assertEqual(wait_for(lambda:q.get(B).lrc).lines,(B.title,))
        self.assertFalse(slow.is_set());slow.set()
        self.assertEqual(wait_for(lambda:q.get(A).lrc).lines,(A.title,))
        self.assertEqual(q.get(B).lrc.lines,(B.title,))
    def test_no_backlog_or_obsolete_lookup(self):
        release=threading.Event();calls=[];now=[0.]
        self.addCleanup(release.set)
        def get(t):
            calls.append(t);release.wait(2)
            return Lookup(parse(TEXT),'test')
        q=OnlineLyrics(get,lambda:now[0]);q.get(A);now[0]=1;q.get(B)
        wait_for(lambda:len(calls)==2)
        for i in range(50):q.get(replace(A,title='skip '+str(i)))
        self.assertEqual(len(q.pending),2)
        q.forget(A);release.set();wait_for(lambda:not q.pending)
        self.assertNotIn(q.key(A),q.cache);self.assertIn(q.key(B),q.cache)
        self.assertEqual(len(calls),2)
        self.assertNotEqual(q.key(B),q.key(replace(B,duration=180000)))
    def test_real_bitmap_advance_and_action_binding(self):
        self.write('Demo-A.lrc',TEXT);self.write('Demo-A.zh.lrc',CN)
        w=self.start()
        snapshot=self.poll();token=snapshot['token']
        self.assertEqual(snapshot['text_mode'],'原文和译文')
        for pos in [2050,4200]:
            w.media.track=replace(A,position=pos);self.poll()
        self.assertEqual(len({bits for bits,_ in self.dev.frames}),3)
        self.assertTrue(all(len(bits)==11200 for bits,_ in self.dev.frames))
        w.command('lyric_action',(token,'later'));r=self.poll()
        self.assertEqual((r['index'],r['offset']),(2,-500))
        w.command('lyric_action',(token,'reset'));self.assertEqual(self.poll()['offset'],0)
        w.command('lyric_action',(token,'earlier'));w.media.track=B
        nxt=self.poll();self.assertEqual(nxt['offset'],0);self.assertNotEqual(token,nxt['token'])
        w.command('lyric_action',(token,'later'));self.assertEqual(self.poll()['offset'],0)
        self.assertNotIn('Demo-A',json.dumps(snapshot));self.assertNotIn('测试',display(snapshot))
    def test_scan_retry_while_playing(self):
        w=self.start(True)
        wait_for(lambda:self.poll() if not w.index_job else (self.poll() and False))
        s=self.poll();self.assertEqual(s['total'],0)
        self.write('Demo-A.lrc',TEXT)
        w.command('lyric_action',(s['token'],'retry'));self.poll()
        result=wait_for(lambda:(r if (r:=self.poll())['total'] else None))
        self.assertEqual(result['total'],3);self.assertEqual(result['source'],'本地 LRC')
        self.assertEqual(w.engine.page_pending,False)
    def test_paused_slow_index_does_not_block(self):
        self.write('Demo-A.lrc',TEXT)
        gate=threading.Event();self.addCleanup(gate.set)
        original=Library.scan
        def delayed(obj,*a,**kw):gate.wait(2);return original(obj,*a,**kw)
        with patch.object(Library,'scan',delayed):
            w=self.start(True);w.online=True
            w.remote=SimpleNamespace(get=lambda *_:self.fail('must wait for local index'))
            w.media.track=replace(A,playing=False)
            t=time.monotonic();s=self.poll();self.assertLess(time.monotonic()-t,1)
            self.assertFalse(s['playing']);self.assertEqual(s['total'],0)
            self.assertEqual(self.dev.frames[-1][1],'paused')
            gate.set()
            self.assertEqual(wait_for(lambda:(r if (r:=self.poll())['total'] else None))['total'],3)
    def test_preferences_and_cache_readback(self):
        c=LyricCache(self.folder/'cache.db');lyric=parse('[al:Disk A]\n[length:01:30]\n'+TEXT)
        c.save(A,Lookup(lyric,'synthetic'))
        self.assertEqual(LyricCache(c.path).read(A).lrc,lyric)
        c.save(A,Lookup(parse(CN),'approx',True),refresh=True)
        self.assertEqual(LyricCache(c.path).read(A).lrc,lyric)
        c.save(A,Lookup(parse(CN),'exact'),refresh=True)
        self.assertEqual(LyricCache(c.path).read(A).lrc.lines,parse(CN).lines)
    def test_tray_guard_and_expiry(self):
        c=agent_control.Supervisor(None,None)
        commands=[];c.job=SimpleNamespace(kind='run',send=commands.append)
        c.health={'lyric':{'token':'active'}}
        self.assertFalse(c.lyric_action('retry','old'))
        self.assertTrue(c.lyric_action('earlier','active'))
        c.auth_lock=True;self.assertFalse(c.lyric_action('later','active'))
        self.assertEqual(commands,[('lyric_action','active','earlier')])
        cfg=dict(ip='',pair=None,lyrics=True,monitor=False,gateway='',server='',dns='')
        dev=FakeDevice()
        r=agent_runtime.Runtime(cfg,'test',device_factory=lambda *_:dev)
        r.outbox.put(('lyric_snapshot',dict(total=0,token='temporary')))
        self.assertEqual(r.health()['lyric']['token'],'temporary')
        r.lyric_seen-=10;self.assertIsNone(r.health()['lyric'])
    def test_end_to_end_oscillating_clock_advances_on_wire(self):
        self.write('Demo-A.lrc',TEXT);self.write('Demo-A.zh.lrc',CN)
        w=self.start();now=[0.]
        media=WindowsMedia();self.addCleanup(media.close)
        media.timeline=TimelineClock(lambda:now[0])
        seen=set()
        for i in range(19):
            now[0]=.3*i
            tr=media.snapshot(A.source,A.title,A.artist,A.album if i%3 else '',
                    A.netease_id if i%2 else '',i%2*30,True,A.duration,1)
            w.media.track=tr
            data=self.poll()
            seen.add(data['index'])
        self.assertEqual(seen,{1,2,3})
        self.assertTrue(data['estimated'])
        self.assertEqual(len({x[0] for x in self.dev.frames}),3)
        self.assertEqual({len(x[0]) for x in self.dev.frames},{11200})
    def test_rescan_failure_keeps_local_match(self):
        self.write('Demo-A.lrc',TEXT)
        w=self.start();s=self.poll()
        w.folder=str(self.folder/'no-longer-mounted')
        w.command('lyric_action',(s['token'],'retry'));self.poll()
        r=wait_for(lambda:(r if '目录读取失败' in (r:=self.poll())['note'] else None))
        self.assertEqual(r['total'],3)
    def test_cache_refresh_cannot_downgrade(self):
        w=self.start()
        w.cache=LyricCache(self.folder/'offline.db')
        w.online=w.cache_enabled=True
        w.cache.save(A,Lookup(parse(TEXT),'test'))
        w.remote=SimpleNamespace(forget=lambda *_:None,get=lambda *_:Lookup(parse(CN),'approximate',True))
        s=self.poll();w.command('lyric_action',(s['token'],'retry'));self.poll()
        wait_for(lambda:(r if not w.index_job else None) if (r:=self.poll()) else None)
        self.assertEqual(w.cache.read(A).lrc.lines,parse(TEXT).lines)
        self.assertEqual(len({x[0] for x in self.dev.frames}),1)
    def test_rapid_switch_skips_backlog(self):
        gate=threading.Event();self.addCleanup(gate.set)
        calls=[];clock=[0.]
        def fetch(t):
            calls.append(t.title)
            if t==A:gate.wait(1)
            return Lookup(parse(TEXT),'mock')
        q=OnlineLyrics(fetch,lambda:clock[0]);q.get(A)
        wait_for(lambda:len(calls))
        clock[0]=.05;q.get(replace(B,title='skipped'))
        clock[0]=.3;q.get(B)
        wait_for(lambda:q.get(B).lrc)
        self.assertEqual(calls,[A.title,B.title])
        gate.set();wait_for(lambda:not q.pending)
    def test_settings_tab_and_buttons(self):
        from unittest.mock import MagicMock
        import agent
        gui,widgets=MagicMock(),MagicMock()
        gui.ttk=widgets
        calls=[]
        c=agent_control.Supervisor({},None)
        c.job=SimpleNamespace(kind='run',send=calls.append)
        c.health={'lyric':dict(token='current',source='本地 LRC',playing=True,estimated=True,
                        position=2000,duration=180000,offset=0,total=3,index=2,text_mode='原文和译文',note='')}
        ui=agent.Agent.__new__(agent.Agent)
        ui.root=MagicMock();ui.ctrl=c;ui.win=None;ui.scanning=False;ui.refresh=lambda:None
        with patch.dict(sys.modules,{'tkinter':gui,'tkinter.ttk':widgets}),patch.object(agent.prefs,'read',return_value={}):
            ui.event('lyric_view',None)
        self.assertEqual([a.kwargs['text'] for a in ui.pages.add.call_args_list],['连接','歌词设置','歌词状态','电脑与网络'])
        ui.pages.select.assert_called_once_with(2)
        labels={a.kwargs.get('text'):a.kwargs.get('command') for a in widgets.Button.call_args_list}
        for k in ('提前 0.5 秒','延后 0.5 秒','恢复偏移','重新匹配'):labels[k]()
        self.assertEqual([op[-1] for op in calls],['earlier','later','reset','retry'])
        self.assertIn('2 / 3 行',display(c.health['lyric']))

if __name__=='__main__':unittest.main(verbosity=2)
