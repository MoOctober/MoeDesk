"""Probe the console every N seconds and log stalls with timestamps.
usage: console_probe.py <ip> <seconds> [interval]"""
import sys, time, urllib.request

ip, seconds = sys.argv[1], float(sys.argv[2])
interval = float(sys.argv[3]) if len(sys.argv) > 3 else 2.0
t0 = time.time()
ok = bad = 0
stall_start = None
while time.time() - t0 < seconds:
    t = time.time()
    try:
        with urllib.request.urlopen("http://%s/api/auth" % ip, timeout=3.5) as r:
            r.read()
        res, ok = "%.2fs" % (time.time() - t), ok + 1
    except Exception as e:
        res, bad = "STALL(%s)" % type(e).__name__, bad + 1
    now = time.time() - t0
    if res.startswith("STALL") and stall_start is None:
        stall_start = now
        print("[%6.1f] ---- stall begins" % now, flush=True)
    if not res.startswith("STALL") and stall_start is not None:
        print("[%6.1f] ---- stall ended, lasted %.1fs" % (now, now - stall_start), flush=True)
        stall_start = None
    if res.startswith("STALL") or float(res[:-1]) > 0.5:
        print("[%6.1f] %s" % (now, res), flush=True)
    time.sleep(max(0, interval - (time.time() - t)))
print("done: ok=%d stall=%d" % (ok, bad), flush=True)
