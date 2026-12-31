#!/usr/bin/env python
"""
Prove that the web preview (web/preview-core.js) draws the same pixels as the
firmware's C code (components/rlcd/rlcd.c, main/pet_ui.c).

  1. make a fixed, repeatable list of screen states
  2. render them with the C code compiled for the PC (tests/web_parity.c)
  3. render them with the JavaScript (tests/web_parity.js)
  4. compare every pixel; on a difference write both frames and a diff image
     to build/web-parity/ and stop with a non-zero exit code

Needs gcc, Node.js and Python. Run it after changing the layout in C or in
preview-core.js:

    python tools/check_web_parity.py
"""

import pathlib
import random
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
WORK = ROOT / "build" / "web-parity"
W, H = 400, 300
WMO = [0, 1, 2, 3, 45, 48, 51, 55, 61, 65, 67, 71, 75, 77, 80, 82, 95, 96, 123]


def make_states(count=1437):
    rng = random.Random(20261221)
    rows = []
    for i in range(count + 3):
        page = i % 24
        if page==23:page=24
        rows.append([
            page,
            rng.randint(0, 1), rng.randint(0, 40), rng.randint(0, 13),
            rng.randint(0, 31), rng.randint(0, 23), rng.randint(0, 59),
            rng.randint(0, 1), rng.choice(WMO), rng.randint(-12, 38),
            rng.randint(0, 100), rng.randint(0, 1), rng.randint(0, 1),
            rng.choice([0, 7, 42, 80, 100, 120]),
            rng.randint(0, 1), (i//24)%8 if page==20 else (i//24)%16 if page==24 else rng.randint(0, 5),
        ])
    return rows


def run(cmd, stdin=None):
    return subprocess.run(cmd, cwd=str(ROOT), input=stdin, capture_output=True,
                          text=True, encoding="utf-8")


def save_pbm(path, hexline):
    data = bytes.fromhex(hexline)
    path.write_bytes(b"P4\n%d %d\n" % (W, H) + data)


def save_diff(path, a, b):
    """Both frames side by side, differing pixels in the middle panel."""
    ba, bb = bytes.fromhex(a), bytes.fromhex(b)
    diff = bytes(x ^ y for x, y in zip(ba, bb))
    gap = b"\x00" * (W // 8)
    out = []
    for y in range(H):
        row = lambda d: d[y * (W // 8):(y + 1) * (W // 8)]
        out.append(row(ba) + gap + row(diff) + gap + row(bb))
    path.write_bytes(b"P4\n%d %d\n" % (W * 3 + 2 * (W // 8), H) + b"".join(out))


def main():
    for tool in ("gcc", "node"):
        if shutil.which(tool) is None:
            sys.exit("%s not found; it is needed for this check" % tool)
    WORK.mkdir(parents=True, exist_ok=True)
    exe = WORK / "web_parity.exe"
    build = run(["gcc", "-std=c11", "-O2", "-ffunction-sections", "-Wl,--gc-sections", "-I", "tests/host_stubs", "-I", "components/rlcd",
                 "-I", "main", "tests/web_parity.c", "-lm", "-o", str(exe)])
    if build.returncode != 0:
        sys.exit("C build failed:\n" + build.stderr)

    text = "".join(" ".join(str(x) for x in row) + "\n" for row in make_states())
    c_out = run([str(exe)], text)
    js_out = run(["node", "tests/web_parity.js"], text)
    if c_out.returncode != 0 or js_out.returncode != 0:
        sys.exit("renderer failed:\nC: %s\nJS: %s" % (c_out.stderr, js_out.stderr))

    frames_c = [f.lower() for f in c_out.stdout.split()]
    frames_js = [f.lower() for f in js_out.stdout.split()]
    states = make_states()
    if len(frames_c) != len(states) or len(frames_js) != len(states):
        sys.exit("frame count mismatch: %d states, C %d, JS %d"
                 % (len(states), len(frames_c), len(frames_js)))

    bad = 0
    for i, (a, b) in enumerate(zip(frames_c, frames_js)):
        if a == b:
            continue
        bad += 1
        if bad == 1:
            bits = [(x, y) for y in range(H) for x in range(W)
                    if (int(a[(y * W + x) // 4], 16) >> ((3 - (y * W + x) % 4))) & 1
                    != (int(b[(y * W + x) // 4], 16) >> ((3 - (y * W + x) % 4))) & 1]
            save_pbm(WORK / "firmware.pbm", a)
            save_pbm(WORK / "web.pbm", b)
            save_diff(WORK / "diff.pbm", a, b)
            print("first difference in state %d: %d of %d pixels differ, e.g. at x=%d y=%d"
                  % (i, len(bits), W * H, bits[0][0], bits[0][1]))
            print("  state: %s" % " ".join(str(x) for x in states[i]))
            print("  images written to %s" % WORK.relative_to(ROOT))

    if bad:
        sys.exit("%d of %d frames differ" % (bad, len(states)))
    shutil.rmtree(WORK)
    print("OK: %d frames, %d pixels each, firmware C and web preview are identical."
          % (len(states), W * H))


if __name__ == "__main__":
    main()
