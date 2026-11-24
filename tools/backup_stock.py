#!/usr/bin/env python3
"""Back up all files of a GeekMagic SmallTV-Ultra running the ORIGINAL firmware over Wi-Fi.

Downloads every file of the device's filesystem (fonts, weather icons, web pages, your photos/GIFs,
settings) into a local folder, using the original firmware's own file list page. Nothing on the device
is changed. Python 3 standard library only.

Usage:   python tools/backup_stock.py 192.168.0.123            -> folder stock-backup-<ip>/
         python tools/backup_stock.py 192.168.0.123 my-folder

To turn the folder into a filesystem image that can be uploaded again (way back to the original firmware,
see docs/RECOVERY.md), build it with mklittlefs (installed with PlatformIO):
    mklittlefs -c stock-backup-<ip>/files -b 8192 -p 256 -s 3121152 stock-restore-littlefs.bin
"""
import html.parser
import json
import os
import sys
import urllib.parse
import urllib.request

TIMEOUT = 20


class ListParser(html.parser.HTMLParser):
    """Collects (name, is_dir) from the original firmware's /filelist table."""

    def __init__(self):
        super().__init__()
        self.rows, self.cells, self.cell, self.in_td = [], [], "", False

    def handle_starttag(self, tag, attrs):
        if tag == "td":
            self.in_td, self.cell = True, ""

    def handle_endtag(self, tag):
        if tag == "td":
            self.in_td = False
            self.cells.append(self.cell.strip())
        elif tag == "tr":
            if len(self.cells) >= 3 and self.cells[1]:
                self.rows.append((self.cells[1], self.cells[2] == "-"))
            self.cells = []

    def handle_data(self, data):
        if self.in_td:
            self.cell += data


def get(url):
    with urllib.request.urlopen(url, timeout=TIMEOUT) as r:
        return r.read()


def listdir(base, d):
    p = ListParser()
    p.feed(get(f"{base}/filelist?dir={urllib.parse.quote(d)}").decode("utf-8", "replace"))
    return p.rows


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    ip = sys.argv[1]
    base = f"http://{ip}"
    out = sys.argv[2] if len(sys.argv) > 2 else f"stock-backup-{ip.replace(':', '_')}"
    files_dir = os.path.join(out, "files")
    os.makedirs(files_dir, exist_ok=True)

    info = {}
    for name in ("v.json", "space.json"):
        try:
            info[name] = json.loads(get(f"{base}/{name}"))
        except Exception as e:  # noqa: BLE001
            info[name] = f"error: {e}"
    print("device:", info.get("v.json"))
    if not isinstance(info.get("v.json"), dict) or "Ultra" not in str(info["v.json"]):
        print("WARNING: this does not look like a SmallTV-Ultra with the original firmware.")

    queue, count, failed = [(".", "")], 0, 0
    while queue:
        listing, prefix = queue.pop(0)
        for name, is_dir in listdir(base, listing):
            rel = f"{prefix}{name}"
            if is_dir:
                queue.append((rel, rel + "/"))
                continue
            target = os.path.join(files_dir, *rel.split("/"))
            os.makedirs(os.path.dirname(target), exist_ok=True)
            try:
                data = get(f"{base}/{urllib.parse.quote(rel)}")
                with open(target, "wb") as f:
                    f.write(data)
                count += 1
                print(f"  {rel} ({len(data)} B)")
            except Exception as e:  # noqa: BLE001
                failed += 1
                print(f"  FAILED {rel}: {e}")

    with open(os.path.join(out, "device-info.json"), "w", encoding="utf-8") as f:
        json.dump(info, f, indent=2)
    print(f"\n{count} files saved to {os.path.abspath(files_dir)}, {failed} failed")
    print("Note: the original firmware masks the Wi-Fi password in config.json; you re-enter it after a restore.")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
