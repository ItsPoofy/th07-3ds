"""Install modern poses in unused TH07 sprite slots, preserving shots and bombs."""
import json
import struct


def encode_script(animation):
    script = bytearray()
    for time, sprite in animation["frames"]:
        if sprite < 24:
            slot = 20 + sprite
        elif 46 <= sprite <= 61:
            slot = 44 + sprite - 46
        else:
            raise ValueError(f"Unexpected modern player sprite {sprite}")
        script.extend(struct.pack("<HHhHI", 3, 12, time, 0, slot))
    script.extend(struct.pack("<HHhHII", 4, 16, animation["end"], 0,
                              animation["loop"] * 12, animation["resume"]))
    script.extend(struct.pack("<H6x", 0xffff))
    return script


def modern_player(data, resources, name):
    count, script_count = struct.unpack_from("<II", data)
    texture = struct.unpack_from("<I", data, 48)[0]
    if (struct.unpack_from("<4s2xHHHI", data, texture) != (b"THTX", 5, 256, 256, 131072)
            or len(data) != texture + 16 + 131072):
        raise ValueError(f"Unexpected player sheet for {name}")
    pixels = (resources / f"{name}.rgba4").read_bytes()
    animations = json.loads((resources / f"{name}.json").read_text(encoding="ascii"))
    if len(pixels) != 256 * 160 * 2:
        raise ValueError(f"Unexpected modern player sheet for {name}")

    # Keep TH07's entire texture in the upper half. IDs 20-63 are unused.
    sprites = [(20 + i, 1 + i % 8 * 32, 257 + i // 8 * 48, 30, 46) for i in range(24)]
    scripts = {i: encode_script(animations[i]) for i in range(5)}
    if name == "sakuya":
        sprites.extend((44 + i, i * 16, 400, 16, 16) for i in range(16))
        scripts[128] = scripts[129] = encode_script(animations[5])

    # Expanding the sprite offset table shifts all original entry-relative pointers.
    shift = 4 * len(sprites)
    table = 64 + count * 4
    result = data[:table] + bytearray(shift) + data[table:texture]
    struct.pack_into("<I", result, 0, count + len(sprites))
    struct.pack_into("<I", result, 16, 512)
    for field in (28, 36):
        value = struct.unpack_from("<I", data, field)[0]
        if value:
            struct.pack_into("<I", result, field, value + shift)
    for i in range(count):
        field = 64 + i * 4
        offset = struct.unpack_from("<I", data, field)[0] + shift
        struct.pack_into("<I", result, field, offset)
        sprite = struct.unpack_from("<I", result, offset)[0]
        if 20 <= sprite < 64:
            raise ValueError(f"Player sprite slot {sprite} is occupied")
        if sprite == 128 and name != "sakuya":
            # Existing left and right option scripts supply the rotation.
            struct.pack_into("<4f", result, offset + 4, 0, 400, 16, 16)
    for i, sprite in enumerate(sprites):
        struct.pack_into("<I", result, table + i * 4, len(result))
        result.extend(struct.pack("<I4f", *sprite))
    for i in range(script_count):
        field = table + shift + i * 8
        number, offset = struct.unpack_from("<II", result, field)
        if number in scripts:
            offset = len(result)
            result.extend(scripts[number])
        else:
            offset += shift
        struct.pack_into("<I", result, field + 4, offset)

    struct.pack_into("<I", result, 48, len(result))
    header = data[texture:texture + 16]
    struct.pack_into("<HI", header, 10, 512, 256 * 512 * 2)
    result.extend(header)
    result.extend(data[texture + 16:])
    result.extend(pixels)
    result.extend(bytes(256 * 96 * 2))
    return result
