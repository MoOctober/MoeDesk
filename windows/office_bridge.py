"""MoeDesk P7 monitoring companion. Explicit targets only, no discovery.
Uses the existing authenticated LAN client. No telemetry stored on disk."""
from __future__ import annotations
import ipaddress, json, os, queue, re, socket, subprocess, threading, time
from usb_transport import make_device as Device

def target_ip(value):
    value = value.strip()
    if not value:
        return ''
    ip = ipaddress.IPv4Address(value)
    if ip.is_multicast or ip.is_unspecified or ip.is_loopback or int(ip) == 0xffffffff:
        raise ValueError('目标必须为获准监控的 IPv4 单播地址')
    return str(ip)

def dns_name(value):
    value = value.strip()
    if not value:
        return ''
    if len(value)>253 or not all(re.fullmatch(r'[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?', label) for label in value.rstrip('.').split('.')):
        raise ValueError('DNS 测试域名格式无效')
    return value

def ping_once(host, run=subprocess.run):
    # Numeric target supplied by user, no shell, one request, Windows ping.
    try:
        p = run(['ping', '-n', '1', '-w', '800', host], capture_output=True, timeout=3,
              creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        text = p.stdout.decode('ascii', errors='ignore')
        # A Windows unreachable message can return zero; only a reply with TTL counts.
        for line in text.splitlines():
            if re.search(r'TTL\s*=', line, re.I):
                mt = re.search(r'([=<])\s*(\d+)\s*ms', line, re.I)
                if mt:
                    return 0 if mt[1] == '<' else min(60000, int(mt[2]))
        return None
    except (OSError, subprocess.TimeoutExpired):
        return None

def ping_probe(host, probe=ping_once):
    if not host:
        return -1, -1
    samples = [probe(host) for _ in range(3)]
    good = [x for x in samples if x is not None]
    return (round(sum(good)/len(good)) if good else -1, round((3-len(good))*100/3))

def dns_probe(host, resolve=socket.getaddrinfo):
    if not host:
        return -1
    try:
        return int(bool(resolve(host, None, type=socket.SOCK_STREAM)))
    except OSError:
        return 0

class Collector:
    def __init__(self, psutil):
        self.ps = psutil
        self.previous = None
    @staticmethod
    def number(fn, maximum=100):
        try:
            return max(0, min(maximum, round(fn())))
        except Exception:
            return -1
    def performance(self):
        ps = self.ps
        result = {'cpu':self.number(lambda:ps.cpu_percent(interval=.25)),
                'ram':self.number(lambda:ps.virtual_memory().percent),
                'disk':self.number(lambda:ps.disk_usage(os.environ.get('SystemDrive', 'C:')+'\\').percent),
                'rx':-1, 'tx':-1}
        try:
            n = ps.net_io_counters()
            now = time.monotonic()
            if self.previous:
                before, r, t = self.previous
                dt = now-before
                if dt>0 and n.bytes_recv >= r and n.bytes_sent >= t:
                    result['rx'] = min(10000000, round((n.bytes_recv-r)/dt/1024))
                    result['tx'] = min(10000000, round((n.bytes_sent-t)/dt/1024))
            self.previous = (now, n.bytes_recv, n.bytes_sent)
        except Exception:
            pass
        return result

def sample(collector, gateway, server, dns):
    result = collector.performance()
    result['gateway_ms'], result['gateway_loss'] = ping_probe(gateway)
    result['server_ms'], result['server_loss'] = ping_probe(server)
    result['dns'] = dns_probe(dns)
    return {'op':'telemetry', **result}

def send(device, payload):
    return device.request('POST', '/api/office', json.dumps(payload).encode(), {'Content-Type':'application/json'})

def main(parent=None, connection=None):
    import tkinter as tk
    from tkinter import ttk, messagebox
    import psutil
    root = tk.Toplevel(parent) if parent else tk.Tk()
    root.title('MoeDesk Office Bridge · P8.2')
    root.geometry('500x395')
    box = ttk.Frame(root, padding=16)
    box.pack(fill='both', expand=True)
    ttk.Label(box, text='MoeDesk 办公监控助手', font=('Segoe UI', 16, 'bold')).pack(anchor='w')
    ttk.Label(box, text='只检测明确获准的目标。建议从主程序打开监控，共用串口。', wraplength=440).pack(anchor='w', pady=(4, 10))
    fields = {}
    for label, key, mask in [('连接 (COM / IP)', 'device', ''), ('设备管理口令', 'password', '*'), ('网关 IPv4（可空）', 'gateway', ''), ('服务器 IPv4（可空）', 'server', ''), ('DNS 测试域名（可空）', 'dns', '')]:
        row = ttk.Frame(box)
        row.pack(fill='x', pady=3)
        ttk.Label(row, text=label, width=21).pack(side='left')
        ent = ttk.Entry(row, show=mask)
        ent.pack(side='left', fill='x', expand=True)
        fields[key] = ent
    if connection:
        fields['device'].insert(0, connection['ip'])
        fields['password'].insert(0, connection['password'])
    status = tk.StringVar(value='未连接')
    ttk.Label(box, textvariable=status, wraplength=450).pack(anchor='w', pady=10)
    msgs = queue.Queue()
    stop = threading.Event()
    thread = None
    def worker(dev, gw, srv, dns):
        collector = Collector(psutil)
        while not stop.is_set():
            try:
                data = sample(collector, gw, srv, dns)
                if stop.is_set():
                    break
                send(dev, data)
                msgs.put('已同步 · '+getattr(dev, 'transport', 'wifi').upper()+' · CPU '+str(data['cpu'])+'% · '+time.strftime('%H:%M:%S'))
            except Exception as exc:
                msgs.put('同步失败：'+str(exc))
            stop.wait(10)
        msgs.put('已停止')
    def start():
        nonlocal thread
        if thread and thread.is_alive():
            return
        try:
            dev = Device(fields['device'].get(), fields['password'].get())
            gw = target_ip(fields['gateway'].get())
            srv = target_ip(fields['server'].get())
            dns = dns_name(fields['dns'].get())
        except ValueError as e:
            messagebox.showerror('配置错误', str(e))
            return
        stop.clear()
        thread = threading.Thread(target=worker, args=(dev, gw, srv, dns), daemon=True)
        thread.start()
        status.set('连接中…')
        begin.config(state='disabled')
        end.config(state='normal')
    def stop_now():
        stop.set()
        status.set('正在停止…')
        end.config(state='disabled')
    def tick():
        while not msgs.empty():
            status.set(msgs.get())
        if thread and not thread.is_alive():
            begin.config(state='normal')
            end.config(state='disabled')
        root.after(300, tick)
    row = ttk.Frame(box)
    row.pack(fill='x')
    begin = ttk.Button(row, text='开始同步', command=start)
    begin.pack(side='left')
    end = ttk.Button(row, text='停止', command=stop_now, state='disabled')
    end.pack(side='left', padx=8)
    root.protocol('WM_DELETE_WINDOW', lambda:(stop.set(), root.destroy()))
    tick()
    if parent is None:
        root.mainloop()
    return root
if __name__ == '__main__':
    main()
