"""Per-user settings. Only a fully verified generation can become current."""
from pathlib import Path
import json, os, subprocess, sys
import prefs
from protocol import address, Device
from office_bridge import target_ip, dns_name

FILE = prefs.ROOT / 'agent.json'
KEY = 'MoeDeskAgent'
SECRET = 'agent-device-v1'
SLOTS = (SECRET, 'agent-device-v2')


def read():
    try:
        d = json.loads(FILE.read_text('utf-8'))
        return d if isinstance(d, dict) else {}
    except (OSError, ValueError):
        return {}


def clean(d):
    pair = d.get('pair')
    if pair is not None:
        if not isinstance(pair, dict) or any(
                type(pair.get(k)) is not int or not 0 <= pair[k] <= 65535
                for k in ('vid', 'pid')) or any(
                not isinstance(pair.get(k), str) or len(pair[k]) > 256
                for k in ('serial', 'location')) or not (pair['serial'] or pair['location']):
            raise ValueError('USB 标识无效')
        pair = {k: pair[k] for k in ('vid', 'pid', 'serial', 'location')}
    ip = address(d['ip']) if d.get('ip') else ''
    if not pair and not ip:
        raise ValueError('需要配对 USB 或填写备用 IP')
    try:
        offset = int(d.get('offset', 0))
    except (TypeError, ValueError):
        raise ValueError('歌词偏移须填整数毫秒') from None
    if not -60000 <= offset <= 60000:
        raise ValueError('歌词偏移超出范围')
    r = {'pair': pair, 'ip': ip, 'offset': offset,
         'folder': str(d.get('folder') or prefs.ROOT/'lyrics'),
         'filter': str(d.get('filter', '')), 'dns': dns_name(d.get('dns', ''))}
    for key, label in (('gateway', '网关'), ('server', '服务器')):
        try:
            r[key] = target_ip(d.get(key, ''))
        except ValueError:
            raise ValueError(f'{label}需要有效的获准 IPv4 地址，或留空') from None
    for k, default in [('lyrics', True), ('monitor', True), ('online', False), ('lrclib', False),
                       ('cache_lyrics', False), ('autostart', True)]:
        r[k] = bool(d.get(k, default))
    r['lrclib'] = r['lrclib'] and r['online']
    return r


def current_slot():
    # A read failure must never select a slot to overwrite or delete.
    try:
        data = json.loads(FILE.read_text('utf8'))
    except FileNotFoundError:
        return 0
    slot = data.get('credential_slot', 0) if isinstance(data, dict) else None
    if type(slot) is not int or slot not in (0, 1):
        raise ValueError('本机凭据索引无效')
    return slot


def password():
    try:
        slot = current_slot()
    except (OSError, ValueError):
        return ''
    return prefs.load_password(SLOTS[slot])


def prepare(d, pw):
    """Run in an isolated job. Never write the active password or settings."""
    d = clean(d)
    Device(d['ip'] or '192.168.4.1', pw)
    slot = 1 - current_slot()
    prefs.save_password(SLOTS[slot], pw, True)
    if prefs.load_password(SLOTS[slot]) != pw:
        raise RuntimeError('Windows 凭据写入后校验失败')
    return slot


def commit(d, slot):
    """Only the live owner can publish a prepared job, by atomic replacement."""
    if slot not in (0, 1) or slot == current_slot():
        raise RuntimeError('配置状态已变化，请重新打开设置')
    data = clean(d)
    FILE.parent.mkdir(parents=True, exist_ok=True)
    tmp = FILE.with_suffix('.tmp')
    try:
        with tmp.open('w', encoding='utf-8') as stream:
            json.dump(dict(data, credential_slot=slot), stream, ensure_ascii=False, indent=2)
            stream.flush()
            os.fsync(stream.fileno())
        tmp.replace(FILE)
    finally:
        try:
            tmp.unlink(missing_ok=True)
        except OSError:
            pass
    return data


def clean_spare():
    # No settings job can run concurrently with this operation.
    spare = SLOTS[1-current_slot()]
    if prefs.load_password(spare):
        prefs.save_password(spare, '', False)


def save(d, pw):
    result = commit(d, prepare(d, pw))
    clean_spare()
    return result


def startup(enable):
    import winreg
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, r'Software\Microsoft\Windows\CurrentVersion\Run', 0, winreg.KEY_SET_VALUE) as h:
        if enable:
            args = [sys.executable, '--background'] if getattr(sys, 'frozen', False) else [str(Path(sys.executable).with_name('pythonw.exe')), str(Path(__file__).with_name('agent.py').resolve()), '--background']
            winreg.SetValueEx(h, KEY, 0, winreg.REG_SZ, subprocess.list2cmdline(args))
            # Replace the old startup entry only after explicit Agent startup opt-in.
            try:
                winreg.DeleteValue(h, prefs.APP)
            except FileNotFoundError:
                pass
        else:
            try:
                winreg.DeleteValue(h, KEY)
            except FileNotFoundError:
                pass
