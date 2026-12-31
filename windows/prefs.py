"""Preferences and explicit Windows-only Credential Manager / startup options."""
from pathlib import Path
import json, os, sys, subprocess
APP = 'MoeDeskBridge'
ROOT = Path(os.environ.get('LOCALAPPDATA', str(Path.home()/'.config')))/APP
FILE = ROOT/'prefs.json'
def read():
    try:
        obj = json.loads(FILE.read_text('utf-8'))
        return obj if isinstance(obj, dict) else {}
    except (ValueError, OSError):
        return {}
def write(settings):
    # Whitelist non-secret data only.
    keys = ('ip', 'mode', 'filter', 'folder', 'offset', 'remember', 'autostart', 'autosync', 'online', 'lrclib', 'cache_lyrics')
    data = {k:settings[k] for k in keys if k in settings}
    ROOT.mkdir(parents=True, exist_ok=True)
    temp = FILE.with_suffix('.tmp')
    temp.write_text(json.dumps(data, ensure_ascii=False, indent=2), 'utf-8')
    temp.replace(FILE)
def vault():
    if os.name != 'nt':
        raise RuntimeError('Windows 凭据管理器仅在 Windows 可用')
    from keyring.backends.Windows import WinVaultKeyring
    return WinVaultKeyring()
def load_password(ip):
    try:
        return vault().get_password(APP, ip) or ''
    except Exception:
        return ''
def save_password(ip, password, remember, previous=None):
    if remember:
        vault().set_password(APP, ip, password)
    for old in {v for v in (previous, ip if not remember else None) if v and (v != ip or not remember)}:
        try:
            vault().delete_password(APP, old)
        except Exception:
            if load_password(old):
                raise RuntimeError('未能删除以前保存的口令，请检查 Windows 凭据管理器')
def set_startup(enable):
    if os.name != 'nt':
        if enable:
            raise RuntimeError('开机启动仅在 Windows 可用')
        return
    import winreg
    key = 'Software\\Microsoft\\Windows\\CurrentVersion\\Run'
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, key, 0, winreg.KEY_SET_VALUE) as h:
        if enable:
            gui = Path(sys.executable).with_name('pythonw.exe')
            launcher = str(gui) if gui.is_file() else sys.executable
            command = [sys.executable, '--tray'] if getattr(sys, 'frozen', False) else [launcher, str(Path(__file__).with_name('launch.py').resolve()), '--tray']
            winreg.SetValueEx(h, APP, 0, winreg.REG_SZ, subprocess.list2cmdline(command))
        else:
            try:
                winreg.DeleteValue(h, APP)
            except FileNotFoundError:
                pass
