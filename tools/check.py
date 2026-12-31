"""Prepare all generated clients and run the Linux host regression suite."""

from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TESTS = (
    "tools/build_offline.py",
    "tools/test_p68.py",
    "tools/test_p99.py",
    "tools/test_p101.py --thumbnails",
    "tools/test_p98_firmware.py",
    "tests/test_diagnostics_ui.js",
    "tests/test_ota_p11.js",
    "tests/test_p100_lyrics.py",
    "tests/test_usb_transport.py",
    "tests/test_office_bridge.py",
    "tools/check_p810_partitions.py",
    "tests/test_agent.py",
    "tests/test_agent_diagnostics.py",
    "tests/test_agent_lifecycle.py",
)


def main():
    for command in TESTS:
        path, *args = command.split()
        runtime = "node" if path.endswith(".js") else sys.executable
        print(f"Running {path}", flush=True)
        subprocess.run([runtime, path, *args], cwd=ROOT, check=True, timeout=300)


if __name__ == "__main__":
    main()
