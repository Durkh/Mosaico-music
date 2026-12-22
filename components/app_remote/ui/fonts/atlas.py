"""Regenerate atlas.bin with Pillow and fontTools after changing bundled fonts."""

from pathlib import Path
import struct
from fontTools.ttLib import TTFont
from PIL import ImageFont, Image

root = Path(__file__).parent
Image.new("RGB", (480, 480), "#090815").save(root.parent / "blank.png")
faces = ["DejaVuSans-Bold.ttf", "EBGaramond08-Regular.ttf", "DejaVuSans.ttf"]
maps = [TTFont(root / face).getBestCmap() for face in faces]
fonts = [ImageFont.truetype(str(root / face), size) for face, size in zip(faces, [43, 28, 27])]
glyphs = bytearray()
index = bytearray()
points = [*range(32, 384), *range(880, 1120), *range(0x2010, 0x2028), *range(0xFB00, 0xFB05), 0xFFFD]
for family in [0, 1]:
    for cp in points:
        face = family if cp in maps[family] else 2
        if cp not in maps[face]:
            continue
        f = fonts[face]
        mask, (x, y) = f.getmask2(chr(cp), anchor="ls", mode="L")
        w, h = mask.size
        index.extend(
            struct.pack(
                "<IIbbBBBB", family * 65536 + cp, len(glyphs), x, y, w, h, round(f.getlength(chr(cp)) * 4), f.size
            )
        )
        data = bytes(mask) + b"\0"
        glyphs.extend((a & 240) | (b >> 4) for a, b in zip(data[::2], data[1::2]))
(root / "atlas.bin").write_bytes(struct.pack("<I", len(index) // 14) + index + glyphs)
