"""Timestamped serial tap that does NOT reset the board (DTR/RTS low from the
start).  usage: serial_tap.py COM5 <seconds> <logfile>"""
import sys, time, serial

port, seconds, logfile = sys.argv[1], float(sys.argv[2]), sys.argv[3]
s = serial.Serial()
s.port = port
s.baudrate = 115200
s.timeout = 0.5
s.dtr = False
s.rts = False
s.open()
t0 = time.time()
buf = b""
with open(logfile, "w", encoding="utf-8") as f:
    while time.time() - t0 < seconds:
        chunk = s.read(256)
        if not chunk:
            continue
        buf += chunk
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            f.write("[%7.1f] %s\n" % (time.time() - t0, line.decode("utf-8", "replace").rstrip()))
            f.flush()
s.close()
