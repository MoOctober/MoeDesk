"""Open N connections that request a file but never read it, then probe
whether small requests still get answered.  usage: stall.py <ip> [n] [path]"""
import socket, sys, time, urllib.request

ip = sys.argv[1]
n = int(sys.argv[2]) if len(sys.argv) > 2 else 7
path = sys.argv[3] if len(sys.argv) > 3 else "/app.js"

def probe():
    t = time.time()
    try:
        with urllib.request.urlopen("http://%s/api/auth" % ip, timeout=4) as r:
            return "%d %.2fs" % (r.status, time.time() - t)
    except Exception as e:
        return "FAIL(%s) %.1fs" % (type(e).__name__, time.time() - t)

print("before      :", probe())
socks = []
for i in range(n):
    s = socket.create_connection((ip, 80), timeout=3)
    s.sendall(("GET %s HTTP/1.1\r\nHost: %s\r\n\r\n" % (path, ip)).encode())
    socks.append(s)
print("holding %d silent connections to %s" % (n, path))
for k in range(8):
    print("  +%-2ds       :" % (k * 5), probe())
    time.sleep(5)
for s in socks:
    s.close()
print("released")
for k in range(4):
    print("  +%-2ds       :" % (k * 5), probe())
    time.sleep(5)
