"""MoeDesk Music Bridge: first-run setup, then automatic local synchronization."""
from __future__ import annotations
import argparse, os, queue, sys, tkinter as tk
from tkinter import ttk, filedialog, messagebox, simpledialog
from pathlib import Path
from PIL import Image, ImageTk, ImageDraw
from worker import Worker
from usb_transport import make_device as Device, endpoint as address
import prefs

class App:
    def __init__(self, root, hidden=False):
        self.root = root
        root.title('MoeDesk Desktop · P8.2')
        root.geometry('520x610')
        root.minsize(500, 580)
        self.inbox = queue.Queue()
        self.outbox = queue.Queue()
        self.worker = Worker(self.inbox, self.outbox)
        self.conf = prefs.read()
        self.prev_ip = self.conf.get('ip', '')
        self.ip = tk.StringVar(value=self.prev_ip)
        self.password = tk.StringVar(value=prefs.load_password(self.prev_ip) if self.conf.get('remember') else '')
        self.folder = tk.StringVar(value=self.conf.get('folder') or str(prefs.ROOT/'lyrics'))
        self.online = tk.BooleanVar(value=self.conf.get('online', True))
        self.online_confirmed = 'online' in self.conf and 'lrclib' in self.conf
        self.cache_lyrics = tk.BooleanVar(value=self.conf.get("cache_lyrics", False))
        self.lrclib = tk.BooleanVar(value=self.conf.get('lrclib', True))
        self.remember = tk.BooleanVar(value=self.conf.get('remember', True))
        self.autostart = tk.BooleanVar(value=self.conf.get('autostart', False))
        self.mode = tk.StringVar(value='auto')
        self.filter = tk.StringVar(value=self.conf.get('filter', ''))
        self.offset = tk.StringVar(value=str(self.conf.get('offset', 0)))
        self.title = tk.StringVar()
        self.artist = tk.StringVar()
        self.position = tk.StringVar(value='0')
        self.status = tk.StringVar(value='等待首次设置')
        self.track = tk.StringVar(value='尚未识别歌曲')
        self.library = tk.StringVar(value='歌词库尚未加载')
        self.file = tk.StringVar(value='未导入歌词')
        self.notice = tk.StringVar(value='')
        self.tray = None
        self.closing = False
        self.active = False
        self.office_window = None
        self.preview_ref = None
        self.settings_window = None
        self.setup_pending = None
        self.current_track = None
        self.build()
        self.setup_tray()
        root.protocol('WM_DELETE_WINDOW', self.hide)
        self.worker.start()
        self.drain()
        if self.prev_ip and self.password.get() and self.online_confirmed:
            if hidden and self.tray:
                root.withdraw()
            root.after(100, self.start)
        else:
            root.after(100, self.settings)
    def post(self, op, arg=None):
        self.inbox.put((op, arg))
    def build(self):
        self.root.configure(bg='#f0f4f7')
        s = ttk.Style()
        s.theme_use('clam')
        s.configure('TFrame', background='#f0f4f7')
        s.configure('Card.TFrame', background='#ffffff')
        s.configure('TLabel', background='#f0f4f7', foreground='#263c50', font=('Segoe UI', 10))
        s.configure('Title.TLabel', font=('Segoe UI', 23, 'bold'))
        s.configure('Muted.TLabel', foreground='#667f91')
        s.configure('Track.TLabel', background='#ffffff', font=('Segoe UI', 13, 'bold'))
        s.configure('State.TLabel', foreground='#2b6a64', font=('Segoe UI', 10, 'bold'))
        s.configure('TButton', padding=(12, 8), font=('Segoe UI', 10))
        s.configure('Primary.TButton', background='#345d80', foreground='white', bordercolor='#345d80')
        s.map('Primary.TButton', background=[('active', '#426e90'), ('pressed', '#294c6c')], foreground=[('disabled', '#bac8d7')])
        s.configure('TCheckbutton', background='#f0f4f7')
        s.configure('TLabelframe', background='#f0f4f7')
        s.configure('TLabelframe.Label', background='#f0f4f7')
        outer = ttk.Frame(self.root, padding=20)
        outer.pack(fill='both', expand=True)
        header = ttk.Frame(outer)
        header.pack(fill='x')
        ttk.Label(header, text='MoeDesk', style='Title.TLabel').pack(side='left')
        ttk.Button(header, text='设置', command=self.settings).pack(side='right')
        ttk.Button(header, text='办公监控', command=self.office).pack(side='right', padx=4)
        ttk.Label(outer, text='桌面歌词 · 办公监控 · USB/Wi-Fi', style='Muted.TLabel').pack(anchor='w', pady=(1, 12))
        statusrow = ttk.Frame(outer)
        statusrow.pack(fill='x', pady=(0, 12))
        ttk.Label(statusrow, textvariable=self.status, style='State.TLabel', wraplength=300).pack(side='left', fill='x', expand=True, anchor='w')
        self.source_button = ttk.Button(statusrow, text='切换 Windows', command=lambda:self.device_action('source'))
        card = ttk.Frame(outer, style='Card.TFrame', padding=12)
        card.pack(fill='x')
        ttk.Label(card, textvariable=self.track, style='Track.TLabel', wraplength=415, justify='left').pack(anchor='w', pady=(0, 8))
        self.image = tk.Label(card, bg='white', bd=2, relief='solid', highlightthickness=0)
        self.image.pack()
        self.show_image(Image.new('L', (400, 224), 255))
        librow = ttk.Frame(outer)
        librow.pack(fill='x', pady=(12, 2))
        ttk.Label(librow, textvariable=self.library, style='Muted.TLabel', wraplength=240).pack(side='left')

        ttk.Label(outer, textvariable=self.notice, style='Muted.TLabel', wraplength=420).pack(anchor='w')
        actions = ttk.Frame(outer)
        actions.pack(fill='x', pady=(10, 4))
        self.start_button = ttk.Button(actions, text='开始同步', style='Primary.TButton', command=self.toggle)
        self.start_button.pack(side='left', fill='x', expand=True, padx=(0, 5))
        ttk.Button(actions, text='歌词文件夹', command=self.open_folder).pack(side='left', padx=5)
        ttk.Button(actions, text='隐藏', command=self.hide).pack(side='right', padx=(5, 0))
        ttk.Label(outer, text='USB 优先；配置 COM3|IPv4 可自动回退 Wi-Fi。', style='Muted.TLabel', wraplength=420).pack(anchor='w', pady=(8, 0))
    def office(self):
        if self.office_window and self.office_window.winfo_exists():
            self.office_window.lift()
            return
        try:
            from office_bridge import main as open_office
            self.office_window = open_office(self.root, self.conn())
        except Exception as e:
            self.notice.set(str(e))
    def field(self, host, label, var, show=''):
        ttk.Label(host, text=label).pack(anchor='w', pady=(6, 1))
        e = ttk.Entry(host, textvariable=var, show=show)
        e.pack(fill='x')
        return e
    def show_image(self, img):
        self.preview_ref = ImageTk.PhotoImage(img.convert('RGB'))
        self.image.configure(image=self.preview_ref)
    def get_offset(self):
        n = int(self.offset.get())
        if not -60000 <= n <= 60000:
            raise ValueError('偏移需位于 ±60000 毫秒')
        return n
    def get_position(self):
        n = float(self.position.get())
        if not 0 <= n <= 60000:
            raise ValueError('播放位置需位于 0–60000 秒')
        return int(n*1000)
    def conn(self):
        ip = address(self.ip.get())
        password = self.password.get()
        Device(ip, password)
        return {'ip':ip, 'password':password}
    def config(self):
        return {**self.conn(), 'mode':self.mode.get(), 'filter':self.filter.get().strip(), 'offset':self.get_offset(),
                'title':self.title.get(), 'artist':self.artist.get(), 'position':self.get_position() if self.mode.get() == 'manual' else 0,
                'auto_page':True, 'cache_lyrics':self.cache_lyrics.get(), 'online':self.online.get(), 'lrclib':self.lrclib.get(), 'folder':self.folder.get(), 'remember':self.remember.get(), 'autostart':self.autostart.get()}
    def start(self):
        if not self.online_confirmed:
            self.settings()
            return
        try:
            cfg = self.config()
            if not Path(cfg['folder']).is_dir():
                if Path(cfg['folder']) == prefs.ROOT/'lyrics':
                    Path(cfg['folder']).mkdir(parents=True, exist_ok=True)
                else:
                    self.notice.set('歌词目录不存在，将先显示歌名。')
            self.setup_pending = cfg
            self.post('start', cfg)
        except Exception as e:
            self.status.set(str(e))
            self.settings()
    def toggle(self):
        if self.active:
            self.setup_pending = None
            self.post('stop')
        else:
            self.start()
    def open_folder(self):
        try:
            folder = Path(self.folder.get())
            if folder == prefs.ROOT/'lyrics':
                folder.mkdir(parents=True, exist_ok=True)
            if not folder.is_dir():
                self.settings()
                return
            if os.name == 'nt':
                os.startfile(str(folder))
            else:
                raise RuntimeError('打开文件夹仅支持 Windows')
        except Exception as e:
            self.notice.set(str(e))
    def settings(self):
        if self.settings_window and self.settings_window.winfo_exists():
            self.settings_window.lift()
            return
        win = tk.Toplevel(self.root)
        self.settings_window = win
        win.title('MoeDesk · 同步设置')
        win.geometry('490x670')
        win.minsize(440, 475)
        win.transient(self.root)
        pane = ttk.Frame(win, padding=18)
        pane.pack(fill='both', expand=True)
        tabs = ttk.Notebook(pane)
        tabs.pack(fill='both', expand=True)
        basic = ttk.Frame(tabs, padding=12)
        advanced = ttk.Frame(tabs, padding=12)
        tabs.add(basic, text='连接设置')
        tabs.add(advanced, text='高级设置')
        ttk.Label(basic, text='首次设置，之后打开即自动同步。', style='Muted.TLabel', wraplength=370).pack(anchor='w')
        self.field(basic, '连接：IPv4、COM3 或 COM3|IPv4', self.ip)
        self.field(basic, '网页管理口令', self.password, '•')
        ttk.Button(basic, text='同步电脑本地时间', command=lambda:self.device_action('set_time') if messagebox.askyesno('确认', '使用电脑当前本地时间覆盖设备时钟？') else None).pack(anchor='w', pady=3)
        ttk.Label(basic, text='本地歌词目录（可选）').pack(anchor='w', pady=(12, 1))
        folder = ttk.Frame(basic)
        folder.pack(fill='x')
        ttk.Entry(folder, textvariable=self.folder).pack(side='left', fill='x', expand=True)
        ttk.Button(folder, text='选择', command=self.choose_folder).pack(side='right', padx=(5, 0))
        ttk.Checkbutton(basic, text='自动查询网易云歌词（推荐）', variable=self.online).pack(anchor='w', pady=(10, 2))
        ttk.Label(basic, text='开启后会向网易云发送当前歌名、歌手或歌曲 ID；不发送口令。不需要事先下载 LRC。', style='Muted.TLabel', wraplength=370).pack(anchor='w', pady=(0, 4))
        ttk.Checkbutton(basic, text='网易云无歌词时自动补查 LRCLIB', variable=self.lrclib).pack(anchor='w', pady=(5, 1))
        ttk.Label(basic, text='补查会发送当前歌名、歌手、专辑及可用时长；可关闭。', style='Muted.TLabel', wraplength=370).pack(anchor='w')
        ttk.Checkbutton(basic, text='记住口令，下次打开自动连接', variable=self.remember).pack(anchor='w', pady=(6, 2))
        ttk.Label(basic, text='口令仅保存在 Windows 凭据管理器。', style='Muted.TLabel').pack(anchor='w')
        ttk.Checkbutton(basic, text='登录 Windows 后自动运行（可选）', variable=self.autostart).pack(anchor='w', pady=(8, 0))
        ttk.Checkbutton(advanced, text='缓存我有权保存的精确匹配歌词（可选）', variable=self.cache_lyrics).pack(anchor='w')
        ttk.Button(advanced, text='清理本地歌词缓存', command=lambda:self.post('clear_cache') if messagebox.askyesno('确认', '清理本地歌词缓存？') else None).pack(anchor='w', pady=4)
        ttk.Label(advanced, text='同步方式').pack(anchor='w')
        ttk.Radiobutton(advanced, text='自动识别 Windows 播放器', variable=self.mode, value='auto').pack(anchor='w')
        ttk.Radiobutton(advanced, text='手动计时（播放器不兼容时）', variable=self.mode, value='manual').pack(anchor='w')
        self.field(advanced, '播放器来源过滤（留空自动）', self.filter)
        self.field(advanced, '歌词偏移（毫秒）', self.offset)
        buttons = ttk.Frame(advanced)
        buttons.pack(fill='x', pady=(6, 0))
        ttk.Button(buttons, text='更新偏移', command=self.set_offset).pack(side='left')
        ttk.Button(buttons, text='刷新歌词库', command=self.refresh_library).pack(side='left', padx=4)
        buttons = ttk.Frame(advanced)
        buttons.pack(fill='x', pady=(6, 0))
        ttk.Button(buttons, text='导入 LRC', command=self.import_file).pack(side='left')
        ttk.Button(buttons, text='绑定当前歌', command=lambda:self.post('bind')).pack(side='left', padx=4)
        ttk.Button(buttons, text='设为 Windows 来源', command=lambda:self.device_action('source')).pack(side='left')
        ttk.Label(advanced, textvariable=self.file, style='Muted.TLabel', wraplength=370).pack(anchor='w')
        manual = ttk.Frame(advanced)
        manual.pack(fill='x', pady=(6, 0))
        for label, var, width in [('歌名', self.title, 14), ('歌手', self.artist, 12), ('秒数', self.position, 6)]:
            col = ttk.Frame(manual)
            col.pack(side='left', padx=(0, 5))
            ttk.Label(col, text=label).pack(anchor='w')
            ttk.Entry(col, textvariable=var, width=width).pack()
        row = ttk.Frame(advanced)
        row.pack(fill='x', pady=6)
        ttk.Button(row, text='跳转', command=self.seek).pack(side='left')
        ttk.Button(row, text='暂停/继续', command=lambda:self.post('pause')).pack(side='left', padx=4)
        ttk.Button(row, text='打开歌词页', command=lambda:self.device_action('page')).pack(side='left')
        footer = ttk.Frame(pane)
        footer.pack(fill='x', pady=(12, 0))
        ttk.Button(footer, text='保存并启动', style='Primary.TButton', command=self.save_start).pack(side='left', fill='x', expand=True)
        ttk.Button(footer, text='关闭', command=win.destroy).pack(side='right', padx=(8, 0))
        ttk.Button(footer, text='退出软件', command=self.quit).pack(side='right', padx=(8, 0))
        if not self.ip.get():
            win.focus_force()
    def save_start(self):
        try:
            self.config()
            if self.autostart.get() and not self.remember.get():
                raise ValueError('开机启动需要记住口令')
        except Exception as e:
            messagebox.showerror('设置有误', str(e), parent=self.settings_window)
            return
        self.online_confirmed = True
        self.settings_window.destroy()
        self.start()
    def persist_connected(self, cfg):
        # Store only after device authentication. No password in JSON.
        try:
            remember = cfg['remember']
            if remember or self.conf.get('remember'):
                prefs.save_password(cfg['ip'], cfg['password'], remember, self.prev_ip if self.conf.get('remember') else None)
            prefs.set_startup(cfg['autostart'])
            data = {**cfg, 'mode':'auto', 'autosync':remember}
            prefs.write(data)
            self.conf = prefs.read()
            self.prev_ip = cfg['ip']
            self.notice.set('已记住设置，下次打开自动同步。' if remember else '本次同步有效，下次需重新输入口令。')
        except Exception:
            self.notice.set('同步可继续，但设置未能完整保存，请检查 Windows 凭据管理器。')
    def choose_folder(self):
        name = filedialog.askdirectory(initialdir=self.folder.get() if Path(self.folder.get()).is_dir() else str(Path.home()))
        if name:
            self.folder.set(name)
    def refresh_library(self):
        if Path(self.folder.get()).is_dir():
            self.post('scan', self.folder.get())
        else:
            self.notice.set('请选择存在的歌词目录。')
    def import_file(self):
        name = filedialog.askopenfilename(filetypes=[('LRC 歌词', '*.lrc'), ('文本', '*.txt'), ('所有文件', '*.*')])
        if name:
            self.post('import', name)
    def device_action(self, op):
        try:
            if op == 'source' and not messagebox.askyesno('切换歌词来源', '停止其他端的歌词占用并切换 Windows？', parent=self.settings_window if self.settings_window and self.settings_window.winfo_exists() else self.root):
                return
            self.post(op, self.conn())
        except Exception as e:
            self.notice.set(str(e))
    def set_offset(self):
        try:
            self.post('offset', self.get_offset())
        except Exception as e:
            self.notice.set(str(e))
    def seek(self):
        try:
            self.post('seek', self.get_position())
        except Exception as e:
            self.notice.set(str(e))
    def setup_tray(self):
        if os.name != 'nt':
            return
        try:
            import pystray
            img = Image.new('RGB', (64, 64), '#eff4f8')
            d = ImageDraw.Draw(img)
            d.rounded_rectangle((4, 4, 60, 60), radius=12, fill='#345d80')
            d.line((16, 42, 16, 22, 32, 35, 48, 22, 48, 42), fill='white', width=5)
            self.tray = pystray.Icon('moedesk', img, 'MoeDesk 歌词助手', menu=pystray.Menu(
                pystray.MenuItem('打开窗口', lambda *_:self.outbox.put(('show', None)), default=True),
                pystray.MenuItem('停止同步', lambda *_:self.outbox.put(('stop', None))),
                pystray.MenuItem('退出', lambda *_:self.outbox.put(('quit', None)))))
            self.tray.run_detached()
        except Exception:
            self.tray = None
    def hide(self):
        if self.tray:
            self.root.withdraw()
        else:
            self.quit()
    def quit(self):
        if self.closing:
            return
        self.closing = True
        self.setup_pending = None
        self.post('quit')
        self.status.set('正在退出…')
    def drain(self):
        try:
            while True:
                kind, data = self.outbox.get_nowait()
                if kind == 'closed':
                    if self.tray:
                        self.tray.stop()
                    self.root.destroy()
                    return
                if kind == 'show':
                    self.root.deiconify()
                    self.root.lift()
                elif kind == 'quit':
                    self.quit()
                elif kind == 'stop':
                    self.setup_pending = None
                    self.post('stop')
                elif kind == 'status':
                    self.status.set(data)
                elif kind == 'blocked':
                    if data and not self.source_button.winfo_ismapped():
                        self.source_button.pack(side='right')
                    elif not data and self.source_button.winfo_ismapped():
                        self.source_button.pack_forget()
                elif kind == 'active':
                    self.active = data
                    self.start_button.configure(text='停止同步' if data else '开始同步')
                elif kind == 'connected':
                    if self.setup_pending is data:
                        self.persist_connected(data)
                        self.setup_pending = None
                elif kind == 'auth_error':
                    self.setup_pending = None
                    self.root.deiconify()
                    self.settings()
                elif kind == 'library':
                    self.library.set(data)
                elif kind == 'file':
                    title, artist, desc = data
                    self.file.set(desc)
                    if title:
                        self.title.set(title)
                    if artist:
                        self.artist.set(artist)
                elif kind == 'track':
                    tr, desc = data
                    self.current_track = tr
                    if tr:
                        secs = (tr.position or 0)//1000
                        pos = f'{secs//60:02d}:{secs%60:02d}'+('（估算）' if tr.estimated else '')
                        self.track.set(f'{tr.title} · {tr.artist or "未知歌手"}\n{desc} · {pos}')
                    else:
                        self.track.set('等待播放器')
                elif kind == 'preview':
                    self.show_image(data)
        except queue.Empty:
            pass
        self.root.after(100, self.drain)
def main():
    args = argparse.ArgumentParser()
    args.add_argument('--tray', action='store_true')
    options = args.parse_args()
    mutex = None
    if os.name == 'nt':
        import ctypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.CreateMutexW.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_wchar_p]
        kernel.CreateMutexW.restype = ctypes.c_void_p
        kernel.CloseHandle.argtypes = [ctypes.c_void_p]
        mutex = kernel.CreateMutexW(None, False, 'Local\\MoeDeskBridge-Auto')
        if mutex and ctypes.get_last_error() == 183:
            kernel.CloseHandle(mutex)
            ctypes.windll.user32.MessageBoxW(None, '歌词助手已启动，请从任务栏通知区域打开。', 'MoeDesk', 0x40)
            return
    try:
        root = tk.Tk()
        App(root, options.tray)
        root.mainloop()
    finally:
        if mutex:
            kernel.CloseHandle(mutex)
if __name__ == '__main__':
    main()
