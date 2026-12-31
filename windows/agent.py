"""MoeDesk Windows tray. All Tk UI lives in this single process."""
from __future__ import annotations
if __name__ == '__main__':
    from multiprocessing import freeze_support
    freeze_support()

import argparse, os, queue, threading, sys, time
import agent_config as config
import prefs
from agent_link import ports
from lyric_session import display as lyric_display
from agent_control import Supervisor, VERSION, LOG, setup_log


def startup_password(reader=config.password, timeout=4):
    """A blocked credential provider must not prevent opening Settings."""
    result = queue.Queue(maxsize=1)
    def read():
        try:
            result.put(reader())
        except Exception:
            result.put(None)
    threading.Thread(target=read, daemon=True, name='MoeDesk-credential-read').start()
    try:
        return result.get(timeout=timeout)
    except queue.Empty:
        return None


def age(t):
    if not t:
        return '暂无'
    n = max(0, int(time.monotonic()-t))
    return f'{n} 秒前' if n < 60 else f'{n//60} 分钟前'


class Agent:
    legacy_password = ""
    def __init__(self, root, background):
        import pystray
        from PIL import Image, ImageDraw
        self.root = root
        self.msg = queue.Queue()
        self.win = None
        self.scan = 0
        self.scanning = False
        self.last_tray = ''
        self.exit_requested = False
        setup_log()
        LOG.info('start version=%s', VERSION)
        root.withdraw()
        try:
            c = config.read()
            c = config.clean(c) if c else {}
        except (TypeError, ValueError, AttributeError):
            c = {}
        old = prefs.read() if not c else {}
        self.legacy_password = ''
        if old.get('remember'):
            self.legacy_password = startup_password(lambda:prefs.load_password(old.get('ip', ''))) or ''
        secret = startup_password() if c else ''
        self.ctrl = Supervisor(c, secret or '')
        if secret is None:
            self.ctrl.note = '凭据读取超时或失败，原配置已保留。请检查 Windows 凭据后重新启动或输入口令。'
        im = Image.new('RGBA', (64, 64), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.rounded_rectangle((4, 9, 60, 52), radius=8, fill='#2e4961')
        d.rectangle((11, 16, 53, 44), fill='#e0ebe9')
        d.line((16, 36, 24, 25, 32, 32, 43, 21, 49, 27), fill='#2e4961', width=3)
        d.rectangle((26, 51, 38, 57), fill='#2e4961')
        def post(x):
            return lambda *_:self.msg.put((x, None))
        self.tray = pystray.Icon('MoeDeskAgent', im, 'MoeDesk Agent', menu=pystray.Menu(
            pystray.MenuItem(lambda _:self.ctrl.status[:75], None, enabled=False),
            pystray.MenuItem('连接设置与诊断', post('settings'), default=True),
            pystray.MenuItem('歌词状态与校时', post('lyric_view')),
            pystray.MenuItem('立即重连', post('reconnect')),
            pystray.MenuItem('暂停 / 恢复', post('toggle')),
            pystray.MenuItem('清除歌词缓存', post('cache')),
            pystray.MenuItem('查看运行报告', post('report')),
            pystray.MenuItem('导出运行报告', post('export')),
            pystray.MenuItem('打开日志目录', post('logs')),
            pystray.MenuItem('退出（本次）', post('quit'))))
        self.tray.run_detached()
        if not background or not self.ctrl.cfg or not self.ctrl.pw:
            root.after(120, self.settings)
        root.after(100, self.tick)

    def settings(self):
        import tkinter as tk
        from tkinter import ttk, messagebox
        if self.win and self.win.winfo_exists():
            self.win.deiconify()
            self.win.lift()
            return
        ctrl = self.ctrl
        w = tk.Toplevel(self.root)
        self.win = w
        w.title('MoeDesk Agent · '+VERSION)
        w.resizable(True, True)
        body = ttk.Frame(w, padding=(16, 12))
        body.pack(fill='both', expand=True)
        summary = tk.StringVar()
        self.summary = summary
        ttk.Label(body, textvariable=summary, justify='left', wraplength=490,
                  foreground='#204863').pack(anchor='w', pady=(0, 6))
        tabs = ttk.Notebook(body)
        self.pages = tabs
        tabs.pack(fill='both', expand=True)
        connect, lyrics, live, office = [ttk.Frame(tabs, padding=12) for _ in range(4)]
        for pane, name in zip((connect, lyrics, live, office), ('连接', '歌词设置', '歌词状态', '电脑与网络')):
            tabs.add(pane, text=name)
            pane.columnconfigure(1, weight=1)
        old = prefs.read()
        c = ctrl.cfg
        self.widgets = []
        self.saved = ctrl.saved
        v = {}
        def field(pane, row, key, label, default='', show=''):
            v[key] = tk.StringVar(value=default)
            ttk.Label(pane, text=label).grid(row=row, column=0, sticky='w', pady=5, padx=(0, 10))
            e = ttk.Entry(pane, textvariable=v[key], show=show, width=38)
            e.grid(row=row, column=1, columnspan=2, sticky='ew', pady=5)
            self.widgets.append(e)
        def check(pane, row, key, label, default):
            v[key] = tk.BooleanVar(value=c.get(key, old.get(key, default) if key in ('online', 'lrclib', 'cache_lyrics') else default))
            b = ttk.Checkbutton(pane, text=label, variable=v[key])
            b.grid(row=row, column=0, columnspan=3, sticky='w', pady=4)
            self.widgets.append(b)

        pair = c.get('pair')
        keep = '保留已配对 USB' if pair else '不使用 USB'
        ttk.Label(connect, text='USB 设备').grid(row=0, column=0, sticky='w')
        v['port'] = tk.StringVar(value=keep)
        combo = ttk.Combobox(connect, textvariable=v['port'], state='readonly', width=35)
        combo.grid(row=0, column=1, sticky='ew')
        self.combo = combo
        choices = {}
        def populate(items):
            choices.clear()
            choices.update(items)
            options = ([keep] if pair else [])+['不使用 USB']+list(choices)
            combo['values'] = options
            if v['port'].get() not in options:
                v['port'].set(keep)
        self.populate = populate
        populate([])
        self.refresh_btn = ttk.Button(connect, text='刷新', command=self.refresh)
        self.refresh_btn.grid(row=0, column=2, padx=(6, 0))
        oldip = str(old.get('ip', '')).split('|')[-1].strip()
        field(connect, 1, 'ip', '备用 Wi-Fi IPv4', c.get('ip', oldip if not oldip.upper().startswith('COM') else ''))
        field(connect, 2, 'pw', '设备管理口令', ctrl.pw or self.legacy_password, '•')
        check(connect, 3, 'autostart', '登录 Windows 后自动运行', True)
        ttk.Label(connect, text='USB 优先。仅在填入备用 IP 后自动回退 Wi-Fi。\n口令存入 Windows 凭据管理器。', foreground='#536579').grid(row=4, column=0, columnspan=3, sticky='w', pady=8)
        field(lyrics, 0, 'folder', '本地歌词目录', c.get('folder', old.get('folder', str(prefs.ROOT/'lyrics'))))
        field(lyrics, 1, 'filter', '播放器筛选（可空）', c.get('filter', old.get('filter', '')))
        field(lyrics, 2, 'offset', '歌词偏移 ms', str(c.get('offset', old.get('offset', 0))))
        check(lyrics, 3, 'lyrics', '自动同步歌词（保持当前屏幕页）', True)
        check(lyrics, 4, 'online', '在线匹配网易云歌词（发送歌曲元数据）', False)
        check(lyrics, 5, 'lrclib', '允许 LRCLIB 补查（发送歌曲元数据）', False)
        check(lyrics, 6, 'cache_lyrics', '缓存有权保存的歌词', False)
        self.lyric_line = tk.StringVar()
        self.lyric_token = ''
        ttk.Label(live, text='当前匹配与进度', font=('Segoe UI', 11, 'bold')).grid(row=0, column=0, columnspan=3, sticky='w', pady=(0, 6))
        ttk.Label(live, textvariable=self.lyric_line, justify='left', wraplength=435,
                  foreground='#204863').grid(row=1, column=0, columnspan=3, sticky='w', pady=(0, 12))
        actions = ttk.Frame(live)
        actions.grid(row=2, column=0, columnspan=3, sticky='w')
        self.lyric_buttons = []
        for op, label in [('earlier', '提前 0.5 秒'), ('later', '延后 0.5 秒'), ('reset', '恢复偏移'), ('retry', '重新匹配')]:
            b = ttk.Button(actions, text=label, command=lambda k=op:ctrl.lyric_action(k, self.lyric_token))
            b.pack(side='left', padx=(0, 5))
            self.lyric_buttons.append(b)
        ttk.Label(live, text='调整仅对本曲生效，切歌后恢复已保存的偏移。无需再次保存。\n重新匹配会重读已保存的歌词目录，沿用当前联网授权。\n同目录下的 歌名.lrc 和 歌名.zh.lrc 会自动配对。',
                  justify='left', wraplength=445, foreground='#536579').grid(row=3, column=0, columnspan=3, sticky='w', pady=12)
        check(office, 0, 'monitor', '自动同步电脑及网络监控', True)
        field(office, 1, 'gateway', '获准网关 IPv4', c.get('gateway', ''))
        field(office, 2, 'server', '获准服务器 IPv4', c.get('server', ''))
        field(office, 3, 'dns', '获准 DNS 测试域名', c.get('dns', ''))
        ttk.Label(office, text='留空的目标不发起探测，电脑性能仍可独立同步。', foreground='#536579').grid(row=4, column=0, columnspan=3, sticky='w', pady=10)
        self.note = tk.StringVar()
        ttk.Label(body, textvariable=self.note, wraplength=490, justify='left').pack(anchor='w', pady=(10, 8))
        def apply():
            if ctrl.busy:
                return
            selected = v['port'].get()
            port = choices.get(selected)
            if port and not messagebox.askyesno('确认配对', f'确认 {port} 是 MoeDesk 设备？', parent=w):
                return
            data = {k:x.get() for k, x in v.items() if k not in ('pw', 'port')}
            data['pair'] = pair if selected == keep and pair else None
            data['ip'] = data['ip'].strip()
            ctrl.save(data, v['pw'].get(), port)
            self.render()
        buttons = ttk.Frame(body)
        buttons.pack(fill='x')
        self.btn = ttk.Button(buttons, text='保存并后台运行', command=apply)
        self.btn.pack(side='left', fill='x', expand=True)
        self.cancel = ttk.Button(buttons, text='取消保存', command=ctrl.cancel)
        self.cancel.pack(side='right', padx=(8, 0))
        w.protocol('WM_DELETE_WINDOW', w.withdraw)
        self.refresh()
        self.render()

    def refresh(self):
        if self.ctrl.busy or self.scanning:
            return
        self.scan += 1
        token = self.scan
        self.scanning = True
        self.scan_until = time.monotonic()+4
        def enumerate_ports():
            try:
                result = {f'{p.device} — {p.description}':p.device for p in ports()}
            except Exception:
                result = None
            self.msg.put(('ports', (token, result)))
        threading.Thread(target=enumerate_ports, daemon=True).start()

    def render(self):
        c = self.ctrl
        if self.scanning and time.monotonic() >= self.scan_until:
            self.scan += 1
            self.scanning = False
            if not c.busy:
                c.note = '串口列表读取超时，请检查 USB 后刷新'
        if not self.win:
            return
        if c.saved != self.saved:
            self.scan += 1
            self.scanning = False
            self.win.destroy()
            self.win = None
            if c.note != '设置已保存。':
                self.settings()
            return
        h = c.health
        lyrics = h.get('lyric')
        self.lyric_token = (lyrics or {}).get('token', '')
        self.lyric_line.set(lyric_display(lyrics) if lyrics else
            ('歌词同步未启用' if c.cfg and not c.cfg.get('lyrics') else '等待播放器或设备连接'))
        for button in self.lyric_buttons:
            button.state(['!disabled' if self.lyric_token and not c.busy and not c.auth_lock else 'disabled'])
        line = ''
        if h.get('request_ms') is not None and h.get('mode') != 'waiting':
            line = f"\n上次请求 {h['request_ms']} ms"
        if c.latest_change:
            mode, ms = c.latest_change
            line += f"    最近切至 {mode.upper()} 的请求 {ms} ms"
        b = h.get('board')
        if b:
            sd = ('未挂载', '目录可读', '目录异常')[b['sd']]
            line += f"\n板端运行 {b['up']//3600} 时 {b['up']//60%60} 分    内存最低 {b['low']/1024:.1f} KiB    SD {sd}"
        self.summary.set(c.status+'\n最近通信 '+age(h.get('last_ok'))+
                         '    监控推送 '+age(h.get('last_sync'))+
                         f'    自动恢复 {c.restarts} 次'+line)
        note = c.progress
        if not c.busy and h.get('issue'):
            note = '  '.join(filter(None, (note, h['issue'])))
        self.note.set(note or '选择已确认的 USB 设备，或填写设备的局域网地址。')
        for item in self.widgets+[self.btn]:
            item.state(['disabled' if c.busy else '!disabled'])
        self.combo.configure(state='disabled' if c.busy else 'readonly')
        self.cancel.state(['!disabled' if c.can_cancel else 'disabled'])
        self.refresh_btn.state(['disabled' if c.busy or self.scanning else '!disabled'])

    def event(self, k, v):
        if k == 'settings':
            self.settings()
        elif k == 'lyric_view':
            self.settings()
            self.pages.select(2)
        elif k == 'ports':
            token, items = v
            if token == self.scan:
                self.scanning = False
                if self.win and not self.ctrl.busy:
                    if items is not None:
                        self.populate(items)
                    else:
                        self.ctrl.note = '串口读取失败。检查 pyserial 安装或设备驱动后刷新。'
        elif k == 'reconnect':
            if not self.ctrl.reconnect():
                self.settings()
        elif k == 'export':
            from tkinter import filedialog, messagebox
            from agent_report import summarize
            from pathlib import Path
            target = filedialog.asksaveasfilename(parent=self.root, title='保存运行报告',
                           initialfile='MoeDesk-report.txt', defaultextension='.txt',
                           filetypes=[('文本文件', '*.txt')])
            if target:
                try:
                    Path(target).write_text(summarize()+'\n', encoding='utf-8-sig')
                except OSError:
                    messagebox.showerror('导出失败', '请检查目标目录是否可写', parent=self.root)
        elif k == 'report':
            from tkinter import messagebox
            from agent_report import summarize
            messagebox.showinfo('运行报告', summarize(), parent=self.root)
        elif k == 'logs':
            prefs.ROOT.mkdir(parents=True, exist_ok=True)
            os.startfile(str(prefs.ROOT))
        elif k == 'cache' and not self.ctrl.busy:
            from tkinter import messagebox
            if messagebox.askyesno('确认', '删除本机缓存的歌词？原始 LRC 文件会保留。'):
                self.ctrl.clear_cache()
        elif k == 'toggle':
            self.ctrl.pause_or_resume()
        elif k == 'quit':
            self.ctrl.quit()

    def tick(self):
        try:
            for _ in range(16):
                try:
                    k, v = self.msg.get_nowait()
                except queue.Empty:
                    break
                self.event(k, v)
            self.ctrl.tick()
            if self.ctrl.closed:
                self.exit_requested = True
                try:
                    self.tray.stop()
                finally:
                    self.root.quit()
                return
            self.render()
            title = ('MoeDesk · '+self.ctrl.status)[:100]
            if self.last_tray != title:
                self.tray.title = title
                self.tray.update_menu()
                self.last_tray = title
        except Exception as exc:
            LOG.error('ui event failed class=%s', type(exc).__name__)
        finally:
            if not self.exit_requested:
                self.root.after(100, self.tick)

def main():
    if os.name != 'nt':
        raise RuntimeError('MoeDesk Agent 需要 Windows 当前用户会话')
    import ctypes, tkinter as tk
    parser = argparse.ArgumentParser()
    parser.add_argument('--background', action='store_true')
    opts = parser.parse_args()
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.CreateMutexW.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_wchar_p]
    kernel.CreateMutexW.restype = ctypes.c_void_p
    kernel.CloseHandle.argtypes = [ctypes.c_void_p]
    # Same mutex as old lyric Bridge, avoiding simultaneous ownership.
    handle = kernel.CreateMutexW(None, False, 'Local\\MoeDeskBridge-Auto')
    if not handle:
        raise OSError('无法创建单实例锁')
    if ctypes.get_last_error() == 183:
        kernel.CloseHandle(handle)
        if not opts.background:
            ctypes.windll.user32.MessageBoxW(None, 'MoeDesk 或旧歌词助手已运行，请从系统托盘打开，或先退出旧版。', 'MoeDesk Agent', 0x40)
        return
    try:
        root = tk.Tk()
        root.withdraw()
        Agent(root, opts.background)
        root.mainloop()
        root.destroy()
    finally:
        kernel.CloseHandle(handle)
if __name__ == '__main__':
    try:
        main()
    except Exception:
        if os.name != 'nt':
            raise
        import ctypes
        log = prefs.ROOT/'agent-startup-error.log'
        try:
            log.parent.mkdir(parents=True, exist_ok=True)
            log.write_text(type(sys.exc_info()[1]).__name__, encoding='utf-8')
        except OSError:
            pass
        ctypes.windll.user32.MessageBoxW(None, 'Agent 启动失败，日志：'+str(log), 'MoeDesk Agent', 0x10)
