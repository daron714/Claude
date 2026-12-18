"""Build a fake memory stick (ISO, CSO, PS1/emulator/app EBOOTs) for testing the library scanner.

Usage: python make_fixtures.py OUTDIR      (needs: pip install pycdlib pillow)
All titles and icons are invented placeholders.
"""
import io, struct, sys, zlib
from pathlib import Path
import pycdlib
from PIL import Image, ImageDraw, ImageFont


def sfo(entries):
    keys, data, index = b"", b"", b""
    for k, v in entries.items():
        raw = v.encode() + b"\0"
        padded = raw + b"\0" * ((-len(raw)) % 4)
        index += struct.pack("<HHIII", len(keys), 0x0204, len(raw), len(padded), len(data))
        keys += k.encode() + b"\0"
        data += padded
    keys += b"\0" * ((-len(keys)) % 4)
    kstart = 20 + len(index)
    return b"\0PSF" + struct.pack("<IIII", 0x101, kstart, kstart + len(keys), len(entries)) + index + keys + data


def icon(title, color):
    im = Image.new("RGB", (144, 80), color)
    d = ImageDraw.Draw(im)
    for i in range(80):
        d.line((0, i, 144, i), fill=tuple(max(0, c - i) for c in color))
    try:
        f = ImageFont.truetype("/usr/share/fonts/opentype/inter/Inter-Bold.otf", 15)
    except OSError:
        f = ImageFont.load_default()
    d.text((10, 50), title, font=f, fill=(255, 255, 255))
    b = io.BytesIO(); im.save(b, "PNG"); return b.getvalue()


def make_iso(path, title, disc_id, color):
    iso = pycdlib.PyCdlib()
    iso.new(interchange_level=3)
    iso.add_directory("/PSP_GAME")
    for name, blob in (("PARAM.SFO", sfo({"CATEGORY": "UG", "DISC_ID": disc_id, "TITLE": title})),
                       ("ICON0.PNG", icon(title, color))):
        iso.add_fp(io.BytesIO(blob), len(blob), f"/PSP_GAME/{name};1")
    iso.write(str(path)); iso.close()


def iso_to_cso(src, dst, block=2048):
    raw = Path(src).read_bytes()
    n = (len(raw) + block - 1) // block
    blocks, index, pos = [], [], 24 + (n + 1) * 4
    for i in range(n):
        chunk = raw[i * block:(i + 1) * block].ljust(block, b"\0")
        c = zlib.compressobj(9, zlib.DEFLATED, -15); comp = c.compress(chunk) + c.flush()
        if len(comp) >= block: index.append(pos | 0x80000000); blocks.append(chunk)
        else: index.append(pos); blocks.append(comp)
        pos += len(blocks[-1])
    index.append(pos)
    hdr = b"CISO" + struct.pack("<IQIBB2x", 24, len(raw), block, 1, 0)
    Path(dst).write_bytes(hdr + struct.pack(f"<{n + 1}I", *index) + b"".join(blocks))


def make_pbp(path, title, category, color):
    s, ic = sfo({"CATEGORY": category, "TITLE": title}), icon(title, color)
    sections = [s, ic, b"", b"", b"", b"", b"\x7fELF fake", b""]
    off, offs = 40, []
    for sec in sections: offs.append(off); off += len(sec)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"\0PBP" + struct.pack("<I8I", 0x10000, *offs) + b"".join(sections))


out = Path(sys.argv[1]); (out / "ISO" / "Racing").mkdir(parents=True, exist_ok=True)
make_iso(out / "ISO" / "Skyline Drift.iso", "Skyline Drift", "TEST00001", (230, 90, 60))
make_iso(out / "tmp.iso", "Tiny Knights", "TEST00002", (60, 140, 220))
iso_to_cso(out / "tmp.iso", out / "ISO" / "Racing" / "Tiny Knights.cso"); (out / "tmp.iso").unlink()
make_iso(out / "ISO" / "Orbital Golf.iso", "Orbital Golf", "TEST00003", (70, 170, 110))
make_pbp(out / "PSP/GAME/NEONH/EBOOT.PBP", "Neon Harbor", "ME", (150, 70, 200))
make_pbp(out / "PSP/GAME/NESEMU/EBOOT.PBP", "NES Emulator", "MG", (200, 50, 50))
make_pbp(out / "PSP/GAME/GBAEMU/EBOOT.PBP", "gpSP Kai (GBA)", "MG", (90, 90, 160))
make_pbp(out / "PSP/GAME/MUSIC/EBOOT.PBP", "Music Player", "MG", (40, 160, 160))
make_pbp(out / "PSP/GAME/Pocket/EBOOT.PBP", "Pocket", "MG", (0, 0, 0))     # must be skipped

# ROMs (contents are junk; only names and folders matter) and RetroArch with a few cores
def touch(rel, data=b"\0" * 64):
    f = out / rel; f.parent.mkdir(parents=True, exist_ok=True); f.write_bytes(data)
touch("ROMS/NES/Super Plumber (USA) [!].nes")
touch("ROMS/NES/Another Quest.nes")
touch("ROMS/Game Boy Advance/Pocket Quest (Europe).gba")
art = Image.new("RGB", (300, 420), (200, 60, 120)); b = io.BytesIO(); art.save(b, "PNG")
touch("ROMS/Game Boy Advance/Pocket Quest (Europe).png", b.getvalue())   # box art beside the ROM
touch("ROMS/Sega Genesis/Hedge Run.bin")                                 # .bin: console from folder
touch("ROMS/Nintendo - Super Nintendo Entertainment System/Star Pilot (USA).sfc")
touch("ROMS/Arcade/fightr.zip")
touch("ROMS/unsorted.zip")                                               # no folder hint: skipped
touch("ROMS/NES/notes.txt")                                              # not a ROM
touch("PSP/GAME/NESEMU/ROMS/Castle Hop.nes")                             # ROM inside an emulator folder
make_pbp(out / "PSP/GAME/RetroArch/EBOOT.PBP", "RetroArch", "MG", (60, 60, 60))
for core in ("fceumm_libretro.PBP", "snes9x_libretro.PBP", "snes9x2005_libretro.PBP", "snes9x2002_libretro.PBP", "gpsp_libretro.PBP"):
    touch(f"PSP/GAME/RetroArch/CORES/{core}")
(out / "PSP/GAME/Pocket").mkdir(parents=True, exist_ok=True)
(out / "PSP/GAME/Pocket/config.txt").write_text("bridge=1.2.3.4\nemu.arcade=ms0:/PSP/GAME/FBA/EBOOT.PBP\n")
print("fixtures in", out)
