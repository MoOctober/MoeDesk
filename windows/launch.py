"""Visible startup errors even when launched with pythonw."""
import ctypes, os, traceback
from pathlib import Path
try:
    from app import main
    main()
except Exception:
    log = Path(os.environ.get('LOCALAPPDATA', str(Path.home())))/'MoeDeskBridge'/'startup-error.log'
    try:
        log.parent.mkdir(parents=True, exist_ok=True)
        log.write_text(traceback.format_exc(), encoding='utf-8')
    except OSError:
        log = None
    if os.name == 'nt':
        ctypes.windll.user32.MessageBoxW(None, 'MoeDesk 启动失败。错误日志：'+str(log), 'MoeDesk 歌词助手', 0x10)
    else:
        raise
