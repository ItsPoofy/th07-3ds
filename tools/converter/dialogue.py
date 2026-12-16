"""Prepare the TH07 dialogue strips once, indexed by MSG instruction offset."""
import struct
from convert_3ds import tiled, rgba8
import numpy as np
from PIL import Image, ImageDraw, ImageFont


def dialogue_font(folder, english):
    return ImageFont.truetype(str(folder / "dialogue.ttc"), 26 if english else 28,
                              layout_engine=ImageFont.Layout.BASIC)


def build(archive, dest, english=False):
    font = dialogue_font(dest.parent if english else dest, english)
    for stage in range(1, 9):
        data = archive.read(f"msg{stage}.dat")
        offset = struct.unpack_from("<I", data, 4)[0]
        filename = f"msg{stage}-252.bin" if english else f"msg{stage}.bin"
        with (dest / filename).open("wb") as output:
            while offset < len(data):
                _, opcode, size = struct.unpack_from("<HBB", data, offset)
                if opcode in (3, 8):
                    speaker, line = struct.unpack_from("<HH", data, offset + 4)
                    text = data[offset + 8:offset + 4 + size].split(b"\0")[0].decode("utf8" if english else "cp932")
                    # The PC intro is right aligned in a 256 px sprite.
                    width = 256 if opcode == 8 else 320
                    pixels = width * 2
                    if english and font.getlength(text) > pixels - 8:
                        raise ValueError(f"English strip too wide: {text}")
                    image = Image.new("RGBA", (pixels, 30))
                    draw = ImageDraw.Draw(image)
                    x = 2 if opcode == 3 else pixels - round(font.getlength(text)) - 3
                    color = "#ffe8f0" if speaker else "#e8f0ff"
                    draw.text((max(2, x), 15), text, font=font, anchor="lm", fill=color,
                              stroke_width=2, stroke_fill="black")
                    image = image.resize((width, 15), Image.Resampling.LANCZOS)
                    rgba = np.array(image, dtype=np.uint16)
                    # Match TextHelper's gradual tint toward the base of the letters.
                    for y in range(15):
                        channels = slice(1, 3) if speaker else slice(0, 2)
                        divisor = 72 if speaker else 54
                        rgba[y, :, channels] -= rgba[y, :, channels] * y // divisor
                    strip = Image.new("RGBA", (320, 16))
                    strip.paste(Image.fromarray(rgba.astype(np.uint8)))
                    output.write(struct.pack("<I", offset))
                    output.write(tiled(rgba8(strip)))
                offset += 4 + size
