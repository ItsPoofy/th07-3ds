"""Prepare the converter's player-only frame strips from local assets."""
from pathlib import Path
import struct

import numpy as np
from PIL import Image


def prepare(private, resources):
    repo = Path(__file__).resolve().parents[2]
    variants = repo / "th06-3ds/tools/converter/resources/bundled-assets/variants"
    for index, name in enumerate(("reimu", "marisa", "sakuya")):
        if index < 2:
            path = variants / (name+"-new") / "textures" / f"player{index:02}.anm.bin"
            data = path.read_bytes()
            if struct.unpack_from("<4s6I", data) != (b"TXN2", 256, 256, 256, 256, 4, 0):
                raise ValueError(f"Unexpected layout for {path}")
            tiles = np.frombuffer(data, "<u2", 65536, 28).reshape(32,32,2,2,2,2,2,2)
            rgba = tiles.transpose(0,2,4,6,1,3,5,7).reshape(256,256)
            pixels = (rgba >> 4) | (rgba << 12)
            idle, bank = range(4), range(7)
        else:
            sheet = Image.open(private / "player-art/player/pl02/pl02.png").convert("RGBA")
            r,g,b,a = (np.asarray(sheet, dtype=np.uint16) >> 4).transpose(2,0,1)
            pixels = (a << 12) | (r << 8) | (g << 4) | b
            idle, bank = (0,2,4,6), (0,1,2,3,4,6,7)
        with (resources / (name+".rgba4")).open("wb") as out:
            for top, columns in ((0, idle), (48, bank)):
                for col in columns:
                    frame = pixels[top:top+48, col*32:col*32+32]
                    out.write(frame.astype("<u2").tobytes())
