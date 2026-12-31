"""Build the console from tracked templates and an explicit client file list."""

import base64
import html
import json
from pathlib import Path
from urllib.parse import quote_from_bytes
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
RESOURCES = ROOT / "music_resources"
CONSOLE = ROOT / "console"
DEMO = RESOURCES / "MoeDesk-Demo.lrc"
GUIDE = RESOURCES / "MoeDesk-Lyric-Guide.txt"


def client_archive(folder, name, manifest):
    """Only package listed public files, never local credentials or build outputs."""
    target = RESOURCES / f"{name}.zip"
    files = [(path, ROOT / folder / path) for path in manifest]
    files.extend((path.name, path) for path in (DEMO, GUIDE))
    with ZipFile(target, "w") as archive:
        for relative, path in files:
            if path.is_symlink() or not path.resolve().is_relative_to(ROOT):
                raise ValueError(f"Unexpected client path: {path}")
            info = ZipInfo(f"{name}/{relative}", (2026, 1, 1, 0, 0, 0))
            archive.writestr(info, path.read_bytes(), ZIP_DEFLATED, compresslevel=9)
    return "data:application/zip;base64," + base64.b64encode(target.read_bytes()).decode()


def write_changed(path, text):
    payload = text.encode("utf-8")
    if not path.exists() or path.read_bytes() != payload:
        path.write_bytes(payload)


def main():
    manifest = json.loads((ROOT / "tools/client-files.json").read_text(encoding="utf-8"))
    links = {
        "windows": client_archive("windows", "MoeDesk-Windows-Agent", manifest["windows"]),
        "android": client_archive("android", "MoeDesk-Android-Bridge", manifest["android"]),
        "guide": "data:text/plain;charset=utf-8," + quote_from_bytes(GUIDE.read_bytes(), safe=""),
        "demo": "data:text/plain;charset=utf-8," + quote_from_bytes(DEMO.read_bytes(), safe=""),
    }
    page = (CONSOLE / "src/index.html").read_text(encoding="utf-8")
    for key, uri in links.items():
        token = "{{" + key + "}}"
        if page.count(token) != 1:
            raise ValueError(f"Missing or repeated token: {key}")
        page = page.replace(token, html.escape(uri, quote=True))
    write_changed(CONSOLE / "index.html", page)

    pack = (ROOT / "offline_content/moedesk-offline.tsv").read_text(encoding="utf-8")
    script = (CONSOLE / "src/app.js").read_text(encoding="utf-8")
    token = '"MOEDESK_OFFLINE_TSV"'
    if script.count(token) != 1:
        raise ValueError("Offline pack placeholder is missing or repeated")
    write_changed(CONSOLE / "app.js", script.replace(token, json.dumps(pack, ensure_ascii=False)))


if __name__ == "__main__":
    main()
