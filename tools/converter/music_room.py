"""Render TH07's track list and liner notes at 3DS screen size."""
import struct
import textwrap

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

# The dialogue face lacks these Latin glyphs. Keep its 16-pixel advance and
# outline the accents together with the base letters at 3x resolution.
BASE_LETTERS = str.maketrans("èāōș~", "eaos ")


def english_line(text, font, color, shadow, width):
    mask = Image.new("L", (width * 3, 42))
    draw = ImageDraw.Draw(mask)
    draw.text((3, 21), text.translate(BASE_LETTERS), font=font, anchor="lm", fill=255)
    for i, char in enumerate(text):
        x = 3 + i * 16
        if char in "āō":
            draw.rectangle((x + 1, 8, x + 14, 11), fill=255)
        elif char == "è":
            draw.polygon([(x + 1, 6), (x + 7, 6), (x + 12, 12), (x + 8, 12)], fill=255)
        elif char == "ș":
            draw.polygon([(x + 6, 35), (x + 11, 35), (x + 10, 39),
                          (x + 5, 41), (x + 7, 38)], fill=255)
        elif char == "~":
            draw.text((x, 32), "~", font=font, anchor="lm", fill=255)
    image = Image.new("RGBA", mask.size, shadow)
    image.putalpha(mask.filter(ImageFilter.MaxFilter(7)))
    image.paste(color, (0, 0, *mask.size), mask)
    return image.resize((width, 14), Image.Resampling.LANCZOS)


def wrap_notes(lines, font):
    # English patch line breaks target the PC text box. Preserve paragraph breaks.
    columns = int((296 * 3 - 6) // font.getlength("M"))
    paragraphs = "\n".join(lines).split("\n\n")
    for index, paragraph in enumerate(paragraphs):
        if index:
            yield ""
        yield from textwrap.wrap(" ".join(paragraph.split()), columns, break_on_hyphens=False)


def lettering(text, font, color, shadow, width):
    image = Image.new("RGBA", (width * 3, 42))
    draw = ImageDraw.Draw(image)
    draw.text((3, 21), text, font=font, anchor="lm", fill=color, stroke_width=3, stroke_fill=shadow)
    return image.resize((width, 14), Image.Resampling.LANCZOS)


def controls(font_path, reference, output):
    font = ImageFont.truetype(str(font_path), 34)
    image = Image.new("RGBA", (320, 30))
    for i, label in enumerate(("<< PREV", "PAUSE", "NEXT >>", "PLAY")):
        width = round(font.getlength(label) / 3) + 3
        if width > 80:
            raise ValueError(label)
        image.paste(lettering(label, font, "white", "black", width), (80 * i + (80 - width) // 2, 0))
    for i, char in enumerate("0123456789:-"):
        image.paste(lettering(char, font, "white", "black", 9), (i * 9, 14))
    # Same 12-pixel interior strips and alpha plane as TH06 MusicControls.
    gauge = Image.open(reference / "ascii.png").convert("RGBA")
    gauge.putalpha(Image.open(reference / "ascii_a.png").convert("L"))
    image.paste(gauge.crop((18, 128, 30, 144)), (120, 14))
    image.paste(gauge.crop((2, 128, 14, 144)), (136, 14))
    image.save(output)


def build(archive, dest, resources, translations=None):
    sheet = Image.new("RGBA", (1024, 1024))
    sheet.paste(Image.open(resources / "music-controls.png"), (0, 0))
    fonts = dest.parent if translations else dest
    font = ImageFont.truetype(str(fonts / "dialogue.ttc"), 32)
    entries = archive.read("musiccmt.txt").decode("cp932").split("@")[1:]
    if len(entries) != 20:
        raise ValueError("Incomplete Music Room track listing")
    row = 6
    records = bytearray()

    def add(image):
        nonlocal row
        if (row // 3 + 1) * 14 > sheet.height:
            raise ValueError("Music Room text exceeds the atlas")
        sheet.paste(image, (row % 3 * 320, row // 3 * 14))
        row += 1

    for index, entry in enumerate(entries):
        path, title, *lines = entry.rstrip().splitlines()
        if translations:
            title, lines = translations[index]
            lines = wrap_notes(lines, font)
        first = row
        title_row = lettering(f"{index + 1:2}.", font, "#c0e0ff", "#302080", 266)
        if not translations and font.getlength(title) > 241 * 3:
            raise ValueError(f"Track title too wide: {title}")
        render = english_line if translations else lettering
        measured = title.translate(BASE_LETTERS) if translations else title
        width = max(244, round(font.getlength(measured) / 3) + 3)
        heading = render(title, font, "#c0e0ff", "#302080", width)
        title_row.paste(heading.resize((244, 14), Image.Resampling.LANCZOS), (22, 0))
        add(title_row)
        for line in lines:
            if translations:
                add(english_line(line, font, "#ffe0c0", "#300000", 296))
                continue
            # Preserve Japanese PC line breaks within the lower screen margins.
            width = max(296, round(font.getlength(line) / 3) + 3)
            text = lettering(line, font, "#ffe0c0", "#300000", width)
            add(text.resize((296, 14), Image.Resampling.LANCZOS))
        records.extend(struct.pack("<32sHH", path.encode("ascii"), first, row - first - 1))
    rgba = np.asarray(sheet, dtype="<u2") >> 4
    pixels = (rgba[:, :, 0] << 12) | (rgba[:, :, 1] << 8) | (rgba[:, :, 2] << 4) | rgba[:, :, 3]
    tiled = pixels.reshape(128, 2, 2, 2, 128, 2, 2, 2).transpose(0, 4, 1, 5, 2, 6, 3, 7)
    (dest / "music-room.bin").write_bytes(records + tiled.tobytes())
