"""Pack the PC front panel and Japanese sidebar lettering into the 3DS UI atlas."""
from struct import iter_unpack, unpack_from

from PIL import Image, ImageFont

NAMES = (
    "博麗霊夢", "霧雨魔理沙", "十六夜咲夜",
    "チルノ", "レティ", "橙", "アリス", "リリーホワイト", "プリズムリバー",
    "魂魄妖夢", "西行寺幽々子", "八雲藍", "八雲紫",
)
TITLES = (
    "楽園の素敵な巫女", "普通の黒魔術師", "紅魔館のメイド",
    "氷の妖精", "冬の忘れ物", "凶兆の黒猫", "七色の人形使い",
    "春の忘れ物", "騒霊三姉妹", "半分幻の庭師", "幽冥楼閣の亡霊少女",
    "すきま妖怪の式の式", "神隠しの主犯",
)
LABELS = ("Easy", "Normal", "Hard", "Lunatic", "Extra", "Phantasm",
          "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6",
          "Extra Stage", "Phantasm Stage", "MAX", "fps")


def first_texture(archive, name, *, page=0):
    data = archive.read(name)
    for _ in range(page):
        data = data[unpack_from("<I", data, 56)[0]:]
    offset = unpack_from("<I", data, 48)[0]
    fmt, width, height, length = unpack_from("<HHHI", data, offset + 6)
    pixels = bytes(data[offset + 16:offset + 16 + length])
    if fmt == 5:
        pixels = bytes(((value >> shift) & 15) * 17
                       for value, in iter_unpack("<H", pixels)
                       for shift in (0, 4, 8, 12))
    elif fmt != 1:
        raise ValueError(f"Unsupported texture format in {name}")
    return Image.frombytes("RGBA", (width, height), pixels, "raw", "BGRA")


def hud_tiles(archive, fonts, render_button, english=False):
    front = first_texture(archive, "front.anm")
    ascii_sheet = first_texture(archive, "ascii.anm")
    if english:
        from english_art import HUD_NAMES, HUD_TITLES, composite
        front = composite(fonts["pop"].parent, "front")
    yield "panel", front
    # The lower strips are blank until the PC game writes the enemy name.
    yield "hud:Cherry", front.crop((14, 25, 84, 49)).resize((56, 18), Image.Resampling.LANCZOS)
    yield "hud:Rank", render_button("Rank", ImageFont.truetype(str(fonts["pop"]), 36), "#bbccff")
    yield "figures", ascii_sheet.crop((0, 48, 160, 64))
    yield "slash", ascii_sheet.crop((240, 32, 256, 48))
    yield "decimal", ascii_sheet.crop((224, 32, 240, 48))
    for index, title in enumerate(TITLES):
        font = ImageFont.truetype(str(fonts["gothic"]), 33)
        tile = render_button(HUD_TITLES[index] if english else title, font, "#32152a")
        if tile.width > 102:
            tile = tile.resize((102, tile.height), Image.Resampling.LANCZOS)
        yield "hud:" + title, tile
    for name in NAMES + LABELS:
        japanese = name in NAMES
        font = ImageFont.truetype(str(fonts["gothic" if japanese else "pop"]),
                                  54 if japanese else 42)
        text = HUD_NAMES[NAMES.index(name)] if japanese and english else name
        tile = render_button(text, font, "#230c19" if japanese else "#bbccff")
        if tile.width > 102:
            tile = tile.resize((102, tile.height), Image.Resampling.LANCZOS)
        yield "hud:" + name, tile
