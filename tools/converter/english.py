"""Apply English thcrap resources before tiling the affected TH07 assets."""
from collections import Counter
import json
from pathlib import Path
import struct
import re

import numpy as np
from PIL import Image, ImageFont, ImageDraw

from convert_3ds import write_pack, rgba8, tiled
from converter import dialogue, music_room


# A 252px strip at 1.4x fills the top-screen dialogue area, including the outline.
DIALOGUE_WIDTH = 252 * 2 - 8


def wrap_dialogue(lines, font):
    # Preserve authored breaks where possible. Minimize row count first, then
    # balance the widths so the final row is not a single trailing word.
    def wrap(text):
        words = text.split()
        widths = [font.getlength(word) for word in words]
        space = font.getlength(" ")
        best = [(0, 0, [])]
        for end in range(1, len(words) + 1):
            choices = []
            width = 0
            for start in reversed(range(end)):
                width += widths[start]
                if width > DIALOGUE_WIDTH:
                    break
                count, cost, rows = best[start]
                choices.append((count + 1, cost + (DIALOGUE_WIDTH - width) ** 2,
                                rows + [" ".join(words[start:end])]))
                width += space
            if not choices:
                raise ValueError(f"Dialogue word exceeds strip width: {words[end - 1]}")
            best.append(min(choices))
        return best[-1][2] or [""]

    rows = [row for line in lines for row in (wrap(line) if font.getlength(line) > DIALOGUE_WIDTH else [line])]
    if len(rows) > 3:
        rows = wrap(" ".join(lines))
    if len(rows) > 3:
        raise ValueError(f"Dialogue exceeds three rows: {lines}")
    return rows


def translate_script(data, patch, font):
    # MSG entries can alias the same script. Rebuild each physical script once.
    count = struct.unpack_from("<I", data)[0]
    offsets = struct.unpack_from(f"<{count}I", data, 4)
    scripts = {offsets[int(i)]: boxes for i, boxes in patch.items()}
    starts = sorted(set(offsets))
    output = data[:starts[0]]
    relocated = {}
    for start, end in zip(starts, starts[1:] + [len(data)]):
        relocated[start] = len(output)
        boxes = scripts.get(start, {})
        seen = Counter()
        pos = start
        while pos < end:
            time, opcode, size = struct.unpack_from("<HBB", data, pos)
            following = pos + 4 + size
            if opcode not in (3, 8):
                output.extend(data[pos:following])
            else:
                speaker, line = struct.unpack_from("<HH", data, pos + 4)
                if not line:
                    group = str(time) if opcode == 3 else f"{time}_h{speaker}"
                    key = f"{group}_{seen[group]}"
                    seen[group] += 1
                    lines = boxes[key]["lines"]
                    # Remove popup annotations before measuring visible dialogue.
                    lines = [re.sub(r"<i\$([^>]+)>", r"\1", text).partition("\x14")[0].rstrip()
                             for text in lines]
                    if opcode == 3:
                        lines = wrap_dialogue(lines, font)
                    for index, text in enumerate(lines):
                        encoded = text.encode("utf8") + b"\0"
                        encoded += bytes(-len(encoded) % 4)
                        output.extend(struct.pack("<HBBHH", time, opcode, len(encoded) + 4, speaker, index))
                        output.extend(encoded)
            pos = following
        if sum(seen.values()) != len(boxes):
            raise ValueError(f"Unmatched dialogue at {start}")
    struct.pack_into(f"<{count}I", output, 4, *(relocated[o] for o in offsets))
    return output


def translate_ending(data, patch):
    output = bytearray()
    for index, line in enumerate(data.splitlines(keepends=True)):
        if line.startswith(b"@") or line == b"\0\n":
            output.extend(line)
        elif str(index) in patch:
            for text in patch[str(index)]["lines"]:
                text = re.sub(r"<c\$([^$]*)\$[^>]*>", r"\1", text)
                text = text.partition("\x14")[0].replace("\u3000", "  ")
                if len(text.encode("utf8")) >= 128 or "@" in text:
                    raise ValueError(text)
                output.extend(text.encode("utf8") + b"\0\n")
    return output


def spell_strips(dest, cards):
    bombs = (
        'Spirit Sign "Fantasy Seal -Spread-"', 'Spirit Sign "Fantasy Seal -Concentrate-"',
        'Dream Sign "Evil-Sealing Circle"', 'Dream Sign "Duplex Barrier"',
        'Magic Sign "Stardust Reverie"', 'Magic Sign "Milky Way"',
        'Love Sign "Non-Directional Laser"', 'Love Sign "Master Spark"',
        'Illusion Sign "Indiscriminate"', 'Illusion Sign "Killing Doll"',
        'Time Sign "Perfect Square"', 'Time Sign "Private Square"',
    )
    font = ImageFont.truetype(str(dest.parent / "dialogue.ttc"), 26)
    with (dest / "spells.bin").open("wb") as file:
        for i, name in enumerate([cards[str(i)] for i in range(141)] + list(bombs)):
            width = round(font.getlength(name)) + 8
            text = Image.new("RGBA", (width, 32))
            color = "#fff0f0" if i < 141 else "#f0f0ff"
            ImageDraw.Draw(text).text((4, 15), name, font=font, anchor="lm", fill=color,
                                      stroke_width=2, stroke_fill="black")
            width = min(312, width // 2)
            strip = Image.new("RGBA", (320, 16))
            strip.paste(text.resize((width, 16), Image.Resampling.LANCZOS),
                        (320 - width if i < 141 else 0, 0))
            file.write(struct.pack("<I", width))
            file.write(tiled(rgba8(strip)))


def regular_score_digits(target):
    # Only the first ten cells change. The bonus and both pixel fade banks stay intact.
    shifts = (8, 4, 0, 12)  # ARGB4444 in RGBA channel order
    for digit in range(10):
        cell = target[48:64, digit * 16:(digit + 1) * 16]
        rgba = np.stack([((cell >> shift) & 15) * 17 for shift in shifts], axis=-1)
        glyph = Image.fromarray(rgba.astype(np.uint8)).resize((8, 8), Image.Resampling.LANCZOS)
        channels = np.asarray(glyph, dtype="<u2") >> 4
        target[:8, digit * 8:(digit + 1) * 8] = sum(
            channels[:, :, i] << shift for i, shift in enumerate(shifts))


def translate_texture(data, resources):
    pos = 0
    while True:
        name = pos + struct.unpack_from("<I", data, pos + 28)[0]
        offset, embedded, following = struct.unpack_from("<III", data, pos + 48)
        if embedded and offset:
            path = data[name:data.index(0, name)].decode("ascii")
            replacement = resources / Path(path).name
            if replacement.exists():
                header = pos + offset
                fmt, width, height, length = struct.unpack_from("<HHHI", data, header + 6)
                image = Image.open(replacement).convert("RGBA")
                pixels = np.asarray(image, dtype="<u4")
                if fmt not in (1, 5):
                    raise ValueError(path)
                bits = 8 if fmt == 1 else 4
                dtype = "<u4" if fmt == 1 else "<u2"
                target = np.frombuffer(data, dtype=dtype, count=width*height,
                                       offset=header + 16).reshape(height, width)
                packed = sum((pixels[:, :, c] >> (8 - bits)) << (bits * i)
                             for i, c in enumerate((2, 1, 0, 3)))
                if replacement.stem in ("ascii", "ename", "stg6enm2"):
                    # Partial patch sheets retain the original sprites outside the edited cells.
                    if replacement.stem == "ascii":
                        target[16:32, 224:256] = 0
                        target[224:240, 96:144] = 0
                    elif replacement.stem == "ename":
                        target[112:128, :96] = 0
                    else:
                        target[160:208, :208] = 0
                else:
                    target[:image.height] = 0
                view = target[:image.height, :image.width]
                mask = pixels[:, :, 3] != 0
                view[mask] = packed[mask]
            if path in ("data/ascii/ascii.png", "data/ascii/asciis.png"):
                header = pos + offset
                fmt, width, height, length = struct.unpack_from("<HHHI", data, header + 6)
                if (fmt, width, height, length) != (5, 256, 256, 256 * 256 * 2):
                    raise ValueError(f"Unexpected score atlas format: {path}")
                target = np.frombuffer(data, dtype="<u2", count=width * height,
                                       offset=header + 16).reshape(height, width)
                regular_score_digits(target)
        if not following:
            return data
        pos += following


def title_pages(archive, dest, source):
    # The title animation remains live across settings changes. Only its pixels change.
    data = archive.read("title01.anm")
    pos = 0
    for page in range(8):
        offset, _, following = struct.unpack_from("<III", data, pos + 48)
        if page in (0, 6, 7):
            header = pos + offset
            name = {0: "title02", 6: "sl_pltx", 7: "sl_text"}[page]
            fmt, w, h, size = struct.unpack_from("<HHHI", data, header + 6)
            image = Image.open(source / (name + ".png")).convert("RGBA")
            if fmt != 5 or image.size != (w, h):
                raise ValueError(name)
            original = np.frombuffer(data, dtype="<u2", count=w*h, offset=header+16).reshape(h, w)
            japanese = (original << 4) | (original >> 12)
            pixels = np.asarray(image, dtype="<u2") >> 4
            english = sum(pixels[:, :, i] << (12 - 4*i) for i in range(4))
            for folder, texture in ((dest.parent, japanese), (dest, english)):
                (folder / (name + ".bin")).write_bytes(tiled(texture))
        pos += following


def build(archive, dest, resources):
    source = resources / "english"

    def read_json(name):
        return json.loads((source / name).read_text(encoding="utf8"))

    title_pages(archive, dest, source)
    font = dialogue.dialogue_font(dest.parent, True)
    scripts = {}
    for stage in range(1, 9):
        name = f"msg{stage}.dat"
        scripts[name] = translate_script(archive.read(name), read_json(name + ".jdiff"), font)

    class Messages:
        def read(self, name):
            return scripts[name]

    dialogue.build(Messages(), dest, english=True)
    titles = read_json("themes.js")
    comments = read_json("musiccmt.js")
    tracks = [(titles[f"th07_{i:02}"], comments[str(i)][1:]) for i in range(1, 21)]
    music_room.build(archive, dest, resources, tracks)
    for path in source.glob("*.end.jdiff"):
        scripts[path.stem] = translate_ending(archive.read(path.stem), read_json(path.name))
    names = ["staff01.anm", "ascii.anm", "front.anm", "music00.anm", "stg6enm.anm"]
    names.extend(f"std{i}txt.anm" for i in range(1, 9))
    names.extend(scripts)
    cards = read_json("spells.js")
    spell_strips(dest, cards)

    def read(name):
        if name in scripts:
            return scripts[name]
        return translate_texture(archive.read(name), source)

    write_pack(dest / "th07.pack", names, read)
