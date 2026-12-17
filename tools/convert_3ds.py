"""Convert a local TH07 installation into an indexed, ready-to-read 3DS archive."""
import argparse
import io
from PIL import Image
import struct
from pathlib import Path

import numpy as np

from archive import Archive


def tiled(pixels):
    h, w = pixels.shape
    return pixels.reshape(h // 8, 2, 2, 2, w // 8, 2, 2, 2).transpose(
        0, 4, 1, 5, 2, 6, 3, 7).tobytes()


def rgba8(image):
    return np.asarray(image.convert("RGBA"))[:, :, ::-1].copy().view("<u4")[:, :, 0]


def surface(image):
    w, h = image.size
    if not 0 < max(w, h) <= 1024:
        raise ValueError("Invalid surface dimensions")
    padded = np.zeros((max(8, 1 << (h - 1).bit_length()),
                       max(8, 1 << (w - 1).bit_length())), dtype="<u4")
    padded[:h, :w] = rgba8(image)
    return struct.pack("<4sHH", b"GPU1", w, h) + tiled(padded)


def spell_hud(textures, target):
    """Pack only TH06's numbers, labels and outlines. TH07 supplies the backdrop."""
    data = (textures / "boss-spell-hud.bin").read_bytes()
    header = struct.pack("<4s6I", b"TXN2", 512, 512, 512, 512, 0, 0)
    stride = 512 * 4
    if not data.startswith(header) or len(data) != len(header) + 512 * stride:
        raise ValueError("Unexpected boss HUD texture")
    hud = data[len(header):]
    # Copy whole eight-row blocks from the tiled texture.
    atlas = bytearray(64 * stride)
    for source, dest, rows in ((56, 0, 24), (96, 24, 16), (336, 40, 24)):
        atlas[dest * stride:(dest + rows) * stride] = hud[source * stride:(source + rows) * stride]
    target.write_bytes(atlas)


def bundle_art(source, dest):
    dest.mkdir(parents=True, exist_ok=True)
    for name in ("title-wide", "phantasm-wide", "result-wide", "splash"):
        (dest / (name + ".tex")).write_bytes(surface(Image.open(source / (name + ".bmp"))))
    bundle_atlases(source, dest)
    bundle_atlases(source / "en", dest / "en")
    bundle_diagnostics(source, dest)
    image = Image.open(source / "en/phantasm-wide.bmp")
    (dest / "en/phantasm-wide.tex").write_bytes(surface(image))
    loading_art(source, dest)
    (dest / "menu-background.bin").write_bytes(surface(Image.open(source / "menu-background.bmp"))[8:])


def bundle_atlases(source, dest):
    dest.mkdir(exist_ok=True)
    postgame = (source / "postgame.bin").read_bytes()
    pixels = np.frombuffer(postgame, dtype="<u2", offset=5 * 24).reshape(256, 256)
    (dest / "postgame.bin").write_bytes(postgame[:5 * 24] + tiled(pixels))
    for name, layers, dtype in (("records", 2, "<u2"), ("selection", 1, "<u2"), ("practice", 1, "<u2"), ("menu", 1, "<u4")):
        raw = (source / (name + ".bin")).read_bytes()
        size = layers * 512 * 1024 * np.dtype(dtype).itemsize
        header = raw[:-size]
        if name == "records":
            if header[:4] != b"REC1":
                raise ValueError("Expected linear records artwork")
            header = b"REC2" + header[4:]
        pixels = np.frombuffer(raw[-size:], dtype=dtype).reshape(layers, 512, 1024)
        if name == "menu":
            pixels = pixels.byteswap()
        (dest / (name + ".bin")).write_bytes(header + b"".join(map(tiled, pixels)))


def bundle_diagnostics(source, dest):
    # Both languages share the Diagnostics labels.
    from menu_art import DIAGNOSTICS_WIDTH, DIAGNOSTICS_HEIGHT
    raw = (source / "diagnostics.bin").read_bytes()
    size = DIAGNOSTICS_WIDTH * DIAGNOSTICS_HEIGHT * 4
    pixels = np.frombuffer(raw[-size:], dtype="<u4").reshape(DIAGNOSTICS_HEIGHT, DIAGNOSTICS_WIDTH).byteswap()
    (dest / "diagnostics.bin").write_bytes(raw[:-size] + tiled(pixels))


def loading_art(source, dest):
    rgb = np.fromfile(source / "loading.bin", np.uint8).reshape(240, 320, 4).astype("<u2")
    packed = np.zeros((256, 512), dtype="<u2")
    packed[:240, :320] = ((rgb[:, :, 0] >> 3) << 11) | ((rgb[:, :, 1] >> 2) << 5) | (rgb[:, :, 2] >> 3)
    (dest / "loading.bin").write_bytes(tiled(packed))


def tile_images(data, player=False):
    offset = 0
    while offset + 64 <= len(data):
        relative, embedded, following = struct.unpack_from("<III", data, offset + 48)
        if embedded and relative:
            header = offset + relative
            if data[header:header + 4] != b"THTX":
                raise ValueError("Invalid ANM texture")
            fmt, w, h, length = struct.unpack_from("<HHHI", data, header + 6)
            if (fmt in (1, 3, 5) and 8 <= w <= 1024 and 8 <= h <= 1024
                    and not (w & (w - 1) or h & (h - 1))):
                bits = 8 if fmt == 1 else 4
                dtype = "<u4" if fmt == 1 else "<u2"
                if length != w * h * bits // 2:
                    raise ValueError("Unexpected ANM texture size")
                pixels = np.frombuffer(data, dtype=dtype, count=w * h, offset=header + 16)
                # ARGB -> RGBA, then interleave the low three X/Y bits within each tile.
                if player and offset == 0:
                    pixels[pixels >> (bits * 3) == 0] = 0
                rgba = pixels if fmt == 3 else (pixels << bits) | (pixels >> (3 * bits))
                data[header + 16:header + 16 + length] = tiled(rgba.reshape(h, w))
            else:
                raise ValueError(f"Unsupported texture {fmt} {w}x{h}")
            struct.pack_into("<H", data, header + 6, fmt | 0x8000)
        if not following:
            break
        offset += following


def convert(source, target):
    archive = Archive(source)
    names = sorted(name for name in archive.entries if not name.endswith(".wav"))
    write_pack(target, names, archive.read)


def write_pack(target, names, read):
    entries = []
    with target.open("wb") as out:
        out.write(struct.pack("<4sI", b"PCB1", len(names)))
        out.seek(8 + 40 * len(names))
        for name in names:
            data = read(name)
            if name.endswith(".anm"):
                tile_images(data, name.startswith("player"))
            elif name.endswith(".jpg"):
                data = surface(Image.open(io.BytesIO(data)))
            if len(name.encode("ascii")) >= 32:
                raise ValueError(name)
            entries.append(struct.pack("<32sII", name.encode("ascii"), out.tell(), len(data)))
            out.write(data)
        out.seek(8)
        out.writelines(entries)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("output", type=Path, help="SD card 3ds/th07 directory or packed RomFS directory")
    parser.add_argument("--resources", type=Path, default=Path(__file__).resolve().parents[3] /
                        "Local Files/th7-3ds/build/converter-v4/resources")
    args = parser.parse_args()
    from converter.pipeline import convert as prepare_assets
    prepare_assets(args.game, args.output, args.resources, print)
