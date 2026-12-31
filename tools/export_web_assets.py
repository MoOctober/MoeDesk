#!/usr/bin/env python
"""
Export what the web preview needs from the firmware sources into web/assets.js:

  - layout constants      main/pet_layout.h
  - on-screen text        main/content_config.h
  - KEY timing            main/pet_config.h
  - bitmap CJK font       components/rlcd/cjk_font.h  (12 / 16 / 24 px)
  - 5x7 ASCII font        components/rlcd/rlcd.c
  - character illustration components/rlcd/art_yoshino.h

The preview draws with exactly these bytes, so it shows the same pixels the
panel shows. Re-run after editing any of the files above:

    python tools/export_web_assets.py
"""

import base64
import io
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "web" / "assets.js"


def read(rel):
    return io.open(ROOT / rel, encoding="utf-8").read()


def strip_comments(text):
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


def defines(text):
    """Every `#define NAME value` in the file, comments removed."""
    return {m.group(1): m.group(2).strip()
            for m in re.finditer(r"^#define\s+(\w+)\s+(.+?)\s*$",
                                 strip_comments(text), re.M)}


def numbers(raw):
    """Resolve integer defines that refer to each other, e.g. (COL_R - COL_X)."""
    cache = {}

    def value(name):
        if name in cache:
            return cache[name]
        expr = re.sub(r"\((\w+)\)", r"\1", raw[name])
        expr = re.sub(r"[A-Za-z_]\w*", lambda m: str(value(m.group(0))), expr)
        cache[name] = eval(expr, {"__builtins__": {}})
        return cache[name]

    return {k: value(k) for k in raw}


def string_arrays(text):
    out = {}
    for m in re.finditer(r"static const char \*const (\w+)\s*\[[^\]]*\]\s*=\s*\{(.*?)\};",
                         strip_comments(text), re.S):
        out[m.group(1)] = re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(2))
    return out


def hex_bytes(body):
    return bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)", body))


def b64(data):
    return base64.b64encode(data).decode("ascii")


def main():
    layout = numbers(defines(read("main/pet_layout.h")))
    rules = {}
    keys = numbers({k: v for k, v in defines(read("main/pet_config.h")).items()
                    if k.startswith("PET_KEY_")})

    content_src = read("main/content_config.h")
    content_def = defines(content_src)
    arrays = string_arrays(content_src)

    def s(name):
        return json.loads(content_def[name])

    text = {
        "quoteTitle": s("PET_QUOTE_TITLE"),
        "dateUnknown": s("PET_DATE_UNKNOWN"),
        "weekdayPrefix": s("PET_WEEKDAY_PREFIX"),
        "quotes": arrays["PET_QUOTES"],
        "weekdayCn": arrays["PET_WEEKDAY_CN"],
        "characterName": s("PET_CHARACTER_NAME"),
    }

    # ---- bitmap CJK font ----
    font_src = read("components/rlcd/cjk_font.h")
    fonts = []

    def hex_array(name):
        m = re.search(r"static const \w+ " + name + r"\[\] = \{(.*?)\};", font_src, re.S)
        if m is None:
            sys.exit("missing array " + name)
        return m.group(1)

    for m in re.finditer(r"\{\s*(\d+),\s*(\d+),\s*(\d+),\s*CJK(\d+)_COUNT,", font_src):
        px, h, rb, name = m.groups()
        fonts.append({
            "w": int(px), "h": int(h), "rb": int(rb),
            "cps": [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)",
                                                   hex_array("cjk%s_cps" % name))],
            "blob": b64(hex_bytes(hex_array("cjk%s_blob" % name))),
        })
    if len(fonts) != 3:
        sys.exit("expected 3 font sizes, found %d" % len(fonts))

    # ---- baseline-aligned text overlay (same glyph bytes/advances as C) ----
    aligned_src = read("components/rlcd/aligned_font.h")
    def aligned_array(name):
        m = re.search(r"static const \w+ " + name + r"\[\] = \{(.*?)\};", aligned_src, re.S)
        if m is None:
            sys.exit("missing aligned array " + name)
        return m.group(1)
    aligned_cps = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)", aligned_array("aligned_cps"))]
    for f in fonts:
        size = f["w"]
        f["aligned"] = {
            "cps": aligned_cps,
            "blob": b64(hex_bytes(aligned_array(f"aligned{size}_blob"))),
            "advance": b64(hex_bytes(aligned_array(f"aligned{size}_advance"))),
        }

    # ---- 5x7 ASCII font ----
    rlcd_src = read("components/rlcd/rlcd.c")
    font5x7 = {}
    for m in re.finditer(r"\['(.)'\]\s*=\s*\{([^}]*)\}", rlcd_src):
        font5x7[m.group(1)] = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)", m.group(2))]

    # ---- illustration ----
    portraits = [(ROOT / "assets" / "yoshino" / ("ART%d.BIN"%i)).read_bytes() for i in range(3)]
    if list(map(len,portraits)) != [5460,5460,4512]: raise ValueError("portrait length")
    with (ROOT/"components/rlcd/art_yoshino.h").open("w") as out:
        print("#pragma once", file=out)
        for i,data in enumerate(portraits):
            print("static const unsigned char portrait%d[] = {"%i,file=out)
            for k in range(0,len(data),20): print(",".join(map(str,data[k:k+20]))+",",file=out)
            print("};",file=out)

    assets = {
        "layout": layout, "rules": rules, "key": keys, "text": text,
        "fonts": fonts, "font5x7": font5x7,
        "art": [b64(data) for data in portraits],
    }

    OUT.parent.mkdir(parents=True, exist_ok=True)
    body = json.dumps(assets, ensure_ascii=False, separators=(",", ":"))
    io.open(OUT, "w", encoding="utf-8", newline="\n").write(
        "/* Generated by tools/export_web_assets.py - do not edit by hand. */\n"
        "(function (root) {\n"
        "  root.MoedeskAssets = " + body + ";\n"
        "  if (typeof module === \"object\" && module.exports) module.exports = root.MoedeskAssets;\n"
        "})(typeof globalThis !== \"undefined\" ? globalThis : this);\n")

    # ---- report ----
    have = set(fonts[2]["cps"])
    shown = []
    for arr in (text["quotes"], text["weekdayCn"]):
        shown += arr
    shown += [text[k] for k in ("quoteTitle", "dateUnknown", "weekdayPrefix",
                                "characterName")]
    shown += json.loads(content_def["PET_GLYPH_SEED"]) + "0123456789"
    missing = sorted({ch for item in shown for ch in item
                      if ord(ch) > 127 and ord(ch) not in have})
    print("wrote %s (%.1f KB)" % (OUT.relative_to(ROOT), OUT.stat().st_size / 1024))
    print("font glyphs per size: %s" % ", ".join(str(f["cps"].__len__()) for f in fonts))
    print("quotes: %d, layout constants: %d" % (len(text["quotes"]), len(layout)))
    print("characters missing from the font: %s" % ("".join(missing) or "none"))


if __name__ == "__main__":
    main()
