"""Extract player poses, option art and frame timing from local TH14 ANMs."""
import json
import struct

import numpy as np


def animation(data, index):
    count = struct.unpack_from("<H", data, 4)[0]
    start = struct.unpack_from("<I", data, 68 + count * 4 + index * 8)[0]
    pos = start
    frames = []
    offsets = {}
    while True:
        opcode, length, time, mask = struct.unpack_from("<HHhH", data, pos)
        if length < 8 or mask:
            raise ValueError("Unexpected player animation instruction")
        if opcode == 300:
            offsets[pos - start] = len(frames)
            sprite = struct.unpack_from("<I", data, pos + 8)[0]
            frames.append((time, sprite))
        elif opcode == 200:
            target, resume = struct.unpack_from("<II", data, pos + 8)
            return dict(frames=frames, end=time, loop=offsets[target], resume=resume)
        elif time >= 0:
            raise ValueError(f"Unexpected player animation opcode {opcode}")
        pos += length


def prepare(private, resources):
    for index, name in enumerate(("reimu", "marisa", "sakuya")):
        data = (private / "player-art" / f"pl{index:02}.anm").read_bytes()
        scripts = [animation(data, i) for i in range(5)]
        header = struct.unpack_from("<I", data, 28)[0]
        if struct.unpack_from("<4s2xHHH", data, header) != (b"THTX", 5, 256, 256):
            raise ValueError(f"Unexpected TH14 player sheet for {name}")
        original = np.frombuffer(data, "<u2", 256 * 256, header + 16).reshape(256, 256)
        pixels = np.zeros((160, 256), dtype="<u2")
        pixels[:144] = original[:144]
        if name == "reimu":
            pixels[144:, :16] = original[144:160, 80:96]  # Red yin-yang, pl00 sprite 40
        elif name == "marisa":
            pixels[144:, :16] = original[160:176, 96:112]  # Green orb, pl01 sprite 44
        else:
            pixels[144:, :128] = original[144:160, 128:]
            pixels[144:, 128:] = original[160:176, 128:]
            scripts.append(animation(data, 12))
        (resources / f"{name}.rgba4").write_bytes(pixels.tobytes())
        (resources / f"{name}.json").write_text(json.dumps(scripts), encoding="ascii")
