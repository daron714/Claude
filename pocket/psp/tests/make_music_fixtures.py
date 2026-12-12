"""Build a fake MUSIC folder: tagged MP3s with embedded/folder cover art,
UTF-16 tags, ID3v1-only and untagged files. Needs: pip install lameenc mutagen pillow."""
import io, math, struct, sys
from pathlib import Path
import lameenc
from mutagen.id3 import ID3, TIT2, TPE1, TALB, TRCK, APIC, Encoding
from PIL import Image, ImageDraw


def tone(seconds=3, freq=440):
    enc = lameenc.Encoder(); enc.set_bit_rate(64); enc.set_in_sample_rate(44100); enc.set_channels(1); enc.set_quality(7)
    pcm = b"".join(struct.pack("<h", int(8000 * math.sin(2 * math.pi * freq * i / 44100))) for i in range(44100 * seconds))
    return enc.encode(pcm) + enc.flush()


def cover(color, size=600):
    im = Image.new("RGB", (size, size), color); d = ImageDraw.Draw(im)
    for r in range(size // 2, 0, -40): d.ellipse((size / 2 - r, size / 2 - r, size / 2 + r, size / 2 + r), outline=(255, 255, 255))
    b = io.BytesIO(); im.save(b, "JPEG", quality=80); return b.getvalue()


def song(path, title=None, artist=None, album=None, n=None, art=None, enc=Encoding.UTF8, freq=440):
    path.parent.mkdir(parents=True, exist_ok=True); path.write_bytes(tone(freq=freq))
    if title is None: return
    t = ID3(); t.add(TIT2(encoding=enc, text=title)); t.add(TPE1(encoding=enc, text=artist)); t.add(TALB(encoding=enc, text=album))
    if n: t.add(TRCK(encoding=enc, text=f"{n}/9"))
    if art: t.add(APIC(encoding=Encoding.UTF8, mime="image/jpeg", type=3, desc="Cover", data=art))
    t.save(path, v2_version=3)


out = Path(sys.argv[1]) / "MUSIC"
art1 = cover((200, 60, 90))
for i, name in enumerate(["Morning Light", "Coastline", "Paper Planes"], 1):
    song(out / "Harbor Lights" / f"{i:02d} {name}.mp3", name, "The Placeholders", "Harbor Lights", i, art1, freq=330 + 60 * i)
song(out / "Night Drive" / "b.mp3", "Second Exit", "Lumen Fields", "Night Drive", 2, enc=Encoding.UTF16)
song(out / "Night Drive" / "a.mp3", "Café Nocturne", "Lumen Fields", "Night Drive", 1, enc=Encoding.UTF16)
(out / "Night Drive" / "cover.jpg").write_bytes(cover((40, 90, 200)))
v1 = out / "Old Rips" / "track.mp3"; song(v1)
tag = b"TAG" + b"Old Song".ljust(30, b"\0") + b"Retro Band".ljust(30, b"\0") + b"Classics".ljust(30, b"\0") + b"\0" * 35
v1.write_bytes(v1.read_bytes() + tag)
song(out / "Loose Track.mp3")
print("music fixtures in", out)
