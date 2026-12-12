#!/bin/sh
# Builds release/Pocket-PSP.zip (unzip onto the memory stick) and
# release/Pocket-Bridge.zip (for the computer). Run after building the EBOOT.
set -e
cd "$(dirname "$0")"
mkdir -p release
python3 - <<'PY'
import os, subprocess, zipfile
from pathlib import Path

def add(z, src, arc, mode=0o644):
    info = zipfile.ZipInfo(arc, date_time=(2026, 1, 1, 0, 0, 0))
    info.external_attr = (0o100000 | mode) << 16
    info.compress_type = zipfile.ZIP_DEFLATED
    z.writestr(info, Path(src).read_bytes())

def add_dir(z, arc):
    info = zipfile.ZipInfo(arc.rstrip("/") + "/", date_time=(2026, 1, 1, 0, 0, 0))
    info.external_attr = (0o40755 << 16) | 0x10
    z.writestr(info, b"")

CONSOLES = ["NES", "SNES", "N64", "Game Boy", "Game Boy Color", "Game Boy Advance", "Genesis",
            "Master System", "Game Gear", "TurboGrafx-16", "Neo Geo Pocket", "WonderSwan",
            "Atari 2600", "Atari 7800", "Atari Lynx", "Arcade"]

with zipfile.ZipFile("release/Pocket-PSP.zip", "w") as z:
    for f in sorted(Path("dist").rglob("*")):
        if f.is_file():
            add(z, f, str(f.relative_to("dist")))
    for d in ["ISO", "MUSIC", "ROMS"] + [f"ROMS/{c}" for c in CONSOLES]:
        add_dir(z, d)
    z.writestr(zipfile.ZipInfo("ROMS/README.txt", date_time=(2026, 1, 1, 0, 0, 0)),
        "Put each console's ROMs in its folder. Subfolders are fine.\r\n"
        "Pocket also understands RetroArch-style names like \"Nintendo - Super Nintendo Entertainment System\".\r\n"
        ".zip/.7z/.bin files are only listed when they're inside a console's folder.\r\n"
        "Box art: a .png or .jpg with the same name as the ROM, next to it.\r\n")

files = subprocess.run(["git", "ls-files", "bridge"], capture_output=True, text=True, check=True).stdout.split()
with zipfile.ZipFile("release/Pocket-Bridge.zip", "w") as z:
    for f in files:
        add(z, f, f, 0o755 if f.endswith((".sh",)) or f.endswith("setup.py") else 0o644)
    add(z, "INSTALL.md", "INSTALL.md"); add(z, "README.md", "README.md")
for name in ("Pocket-PSP.zip", "Pocket-Bridge.zip"):
    p = Path("release") / name
    print(f"{p}  {p.stat().st_size // 1024} KB")
PY
