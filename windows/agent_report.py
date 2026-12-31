"""Generate a local troubleshooting summary from the agent's rotating counters."""
from datetime import datetime
from pathlib import Path
import re
from prefs import ROOT


def summarize(folder=ROOT):
    folder = Path(folder)
    events = []
    for filename in ('agent-events.log.2', 'agent-events.log.1', 'agent-events.log'):
        p = folder/filename
        if not p.is_file():
            continue
        for line in p.read_text(encoding='utf8', errors='replace').splitlines():
            try:
                stamp = datetime.strptime(line[:19], '%Y-%m-%d %H:%M:%S')
            except ValueError:
                continue
            events.append((stamp, line[24:]))
    snapshots = [(t, dict(re.findall(r'([a-z_]+)=([a-z0-9]+)', s)))
               for t, s in events if s.startswith('heartbeat ')]
    if not snapshots:
        return '暂未采集到运行样本。请启动 Agent 并启用同步。'
    count = lambda sub:sum(sub in s for _, s in events)
    modes = [s.partition('transport=')[2] for _, s in events if s.startswith('transport=')]
    switches = 0
    last = None
    for mode in modes:
        if mode not in ('usb', 'wifi'):
            continue
        if last and mode != last:
            switches += 1
        last = mode
    mem = [int(v['rss_kib']) for t, v in snapshots if v.get('rss_kib', '').isdigit() and int(v['rss_kib'])>0]
    gaps = sum((b[0]-a[0]).total_seconds()>390 for a, b in zip(snapshots, snapshots[1:]))
    fmt = lambda dt:dt.strftime('%Y-%m-%d %H:%M:%S')
    lines = [
        'MoeDesk Agent · 本机运行记录',
        f'首个样本  {fmt(snapshots[0][0])}',
        f'最近样本  {fmt(snapshots[-1][0])}',
        f'采样次数  {len(snapshots)}    超过 6.5 分钟的记录间隔  {gaps}',
        f'USB 样本  {sum(v.get("mode") == "usb" for _, v in snapshots)}',
        f'Wi-Fi 样本  {sum(v.get("mode") == "wifi" for _, v in snapshots)}',
        f'等待连接  {sum(v.get("mode") == "waiting" for _, v in snapshots)}',
        f'通信方式切换  {switches} 次    自动重试调度  {count("retry delay=")} 次',
        f'保存成功  {count("save committed")} 次    取消或失败  {count("save aborted")} 次',
        f'同步进程超时回收  {count("reclaim job=run")} 次',
        f'认证锁定样本  {sum(v.get("auth_locked") == "1" for _, v in snapshots)}',
    ]
    if mem:
        lines.append(f'同步进程工作集  {min(mem)/1024:.1f}–{max(mem)/1024:.1f} MiB')
    changes = [(m[1], int(m[2]), int(m[3])) for _, s in events
             if (m:=re.fullmatch(r'link change to=(usb|wifi) ms=([0-9]{1,10}) span=([0-9]{1,10})', s))]
    restored = [int(m[1]) for _, s in events
              if (m:=re.fullmatch(r'link restored mode=(?:usb|wifi) gap=([0-9]{1,10})', s))]
    for mode in ('wifi', 'usb'):
        times = [n for target, n, _ in changes if target == mode]
        spans = [n for target, _, n in changes if target == mode]
        if times:
            lines.append(f'切至 {mode.upper()} 的请求  {len(times)} 次，最长 {max(times)} ms')
            lines.append(f'两通道相邻成功通信最长间隔 {max(spans)/1000:.2f} 秒，超过 15 秒 {sum(x>15000 for x in spans)} 次')
    if restored:
        lines.append(f'失败后恢复通信  {len(restored)} 次，最长间隔 {max(restored)/1000:.1f} 秒')
    if changes:
        lines.append('相邻通信间隔包含轮询、休眠等等待。无法精确推断实际拔插时刻。')
    boards = []
    for _, s in events:
        if not s.startswith('board up='):
            continue
        row = {k:int(v) for k, v in re.findall(r'([a-z]+)=([0-9]{1,10})', s)}
        if set(row) == set('up free low largest sd io miss wr'.split()) and row['sd'] <= 2:
            boards.append(row)
    if boards:
        last = boards[-1]
        label = ('未挂载', '根目录可读', '目录读取异常')[last['sd']]
        lines.extend(['', f'开发板样本  {len(boards)} 条，观察到重启迹象 {count("board restart observed")} 次',
                      f'最近样本运行时长  {last["up"]//3600} 小时 {last["up"]//60%60} 分钟',
                      f'内部内存最低水位  {min(b["low"] for b in boards)/1024:.1f} KiB',
                      f'最近可用 / 最大连续块  {last["free"]/1024:.1f} / {last["largest"]/1024:.1f} KiB',
                      f'SD {label}，本次开机累计失败次数',
                      f'目录探测 {last["io"]}  资源读取 {last["miss"]}  历史写入 {last["wr"]}'])
    lines.extend(['', '仅统计保留的本机日志。运行时约每 5 分钟采样一次。',
                  '休眠、暂停或退出都会产生间隔。此汇总不能证明开发板连续在线。'])
    return '\n'.join(lines)


if __name__ == '__main__':
    print(summarize())
