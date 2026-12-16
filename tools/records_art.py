"""Build the dual-screen records atlas from the prepared TH07 artwork."""

from pathlib import Path
import re
import struct
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps, ImageChops
from archive import Archive

tiles = {}


def add(key, image):
    tiles[key] = image.convert("RGBA")


def label(key, value, size, limit=320):
    path = root / ("DFPPOP1-SB.ttf" if value.isascii() else "romfs/dialogue.ttc")
    if re.fullmatch(r"card[0-9]+", key) and value.isascii():
        path = Path("C:/Windows/Fonts/arialnb.ttf")
    font = ImageFont.truetype(str(path), size * 3, layout_engine=ImageFont.Layout.BASIC)
    image = Image.new("RGBA", (int(font.getlength(value)) + 24, size * 6))
    ImageDraw.Draw(image).text(
        (9, size * 3),
        value,
        font=font,
        anchor="lm",
        fill="white",
        stroke_width=3,
        stroke_fill="#100a1b",
    )
    image = image.crop(image.getbbox())
    add(
        key,
        image.resize(
            (min(limit, round(image.width / 3)), round(image.height / 3)),
            Image.Resampling.LANCZOS,
        ),
    )


def backgrounds():
    menu = root / "menu-art"
    result = Image.open(menu / "result-wide.png").resize(
        (400, 240), Image.Resampling.LANCZOS
    )
    replay = (
        Image.open(menu / "select00.jpg")
        .resize((400, 300), Image.Resampling.LANCZOS)
        .crop((0, 30, 400, 270))
    )
    branches = (
        Image.open(root / "title-02.png")
        .resize((320, 240), Image.Resampling.LANCZOS)
        .convert("L")
    )
    for key, top, dark, light in [
        ("result", result, "#140a10", "#8e5c63"),
        ("replay", replay, "#080621", "#504abb"),
    ]:
        add(key, top)
        texture = ImageOps.colorize(branches, dark, light)
        echo = (
            top.crop((0, 0, 240, 180))
            .resize((320, 240), Image.Resampling.LANCZOS)
            .convert("RGB")
        )
        add(key + "Lower", ImageChops.screen(texture, echo.point(lambda p: p * 0.37)))
    for i in range(3):
        image = Image.open(menu / f"page{i + 3}.png").crop((0, 0, 256, 480))
        add(f"hero{i}", image.resize((128, 240), Image.Resampling.LANCZOS))
    add(
        "logo",
        Image.open(art / "result00-2.png")
        .crop((2, 114, 234, 161))
        .resize((145, 29), Image.Resampling.LANCZOS),
    )
    add(
        "repLogo",
        Image.open(art / "title01-8.png")
        .crop((0, 0, 256, 32))
        .resize((179, 22), Image.Resampling.LANCZOS),
    )
    diff = Image.open(art / "result00-1.png").convert("RGBA")
    for i in range(6):
        x, y = 95 * (i % 2), 50 * (i // 2)
        tile = diff.crop((x, y, 256 if x else 95, y + 47))
        # Preserve the common baseline and leave room for descenders such as the y in Easy.
        left, _, right, _ = tile.getbbox()
        tile = tile.crop((left, 0, right, 46))
        add(
            f"level{i}",
            tile.resize((round(tile.width * 25 / 46), 25), Image.Resampling.LANCZOS),
        )
    ascii_sheet = Image.open(root / "selection-preview/ascii.png")
    for i in range(32, 127):
        x, y = i % 16 * 16, i // 16 * 16
        add(f"g{i}", ascii_sheet.crop((x, y, x + 16, y + 16)))


def labels():
    for i, name in enumerate(["博麗 霊夢", "霧雨 魔理沙", "十六夜 咲夜"]):
        label(f"name{i}", name, 14)
    for i, name in enumerate(["霊符", "夢符", "魔符", "恋符", "幻符", "時符"]):
        label(f"shot{i}", name, 14)
    for i, name in enumerate(
        ["Easy", "Normal", "Hard", "Lunatic", "Extra", "Phantasm", "全難易度"]
    ):
        label(f"diff{i}", name, 11)
    for i, name in enumerate(
        ["霊夢 A", "霊夢 B", "魔理沙 A", "魔理沙 B", "咲夜 A", "咲夜 B", "合計"]
    ):
        label(f"short{i}", name, 11, 44)
    for i, name in enumerate(
        [
            "総起動時間",
            "総プレイ時間",
            "プレイ回数",
            "クリア回数",
            "コンティニュー",
            "プラクティス",
            "リトライ回数",
        ]
    ):
        label(f"stat{i}", name, 12)
    for key, value in zip(
        [
            "cards",
            "stats",
            "back",
            "prev",
            "next",
            "play",
            "all",
            "unknown",
            "none",
            "slow",
            "normal",
            "skip",
            "boss",
        ],
        [
            "御札戦歴",
            "総合成績",
            "戻る",
            "前頁",
            "次頁",
            "再生",
            "全主人公合計",
            "？？？？？",
            "リプレイがありません",
            "処理落ち率",
            "通常",
            "処理落ち",
            "ボスまで",
        ],
    ):
        label(key, value, 14)
    for value in [
        "Rank",
        "No",
        "Name",
        "Score",
        "St",
        "Date",
        "Slow",
        "Cnt",
        "Continue",
        "Difficulty",
        "Player",
        "Shot Type",
        "Spell Card",
        "Captured",
        "Attempts",
        "Rate",
        "Max Bonus",
        "Stage",
        "Last Score",
        "Replay",
        "All",
        "Easy",
        "Norm",
        "Hard",
        "Luna",
        "Ex",
        "Ph",
    ]:
        label(value, value, 11)
    archive = Archive(root / "romfs/th07.dat")
    cards = {}
    for stage in range(1, 9):
        data = archive.read(f"ecldata{stage}.ecl")
        for match in re.finditer(rb"\x5a\x00\x40\x00", data):
            start = match.start() + 12
            index = struct.unpack_from("<H", data, start - 2)[0]
            cards[index] = (
                bytes(b ^ 170 for b in data[start : start + 48])
                .split(b"\0")[0]
                .decode("cp932")
            )
    for i in range(141):
        label(f"card{i}", cards[i], 12, 210)


def pack(images, opaque, key_bytes=16, width=1024, height=512):
    sheet = Image.new("RGBA", (width, height))
    heights = np.zeros(width, dtype=int)
    regions = []
    for key, tile in sorted(images.items(), key=lambda pair: -pair[1].height):
        w, h = tile.size
        rows = np.lib.stride_tricks.sliding_window_view(heights, w).max(axis=1)
        x = int(rows.argmin())
        y = int(rows[x])
        if y + h > height:
            raise ValueError(f"Atlas overflow at {key}")
        sheet.paste(tile, (x, y))
        heights[x : x + w] = y + h
        regions.append(struct.pack(f"<{key_bytes}s4H", key.encode(), x, y, w, h))
    rgba = np.asarray(sheet, dtype=np.uint16)
    if opaque:
        pixels = (
            ((rgba[:, :, 0] >> 3) << 11)
            | ((rgba[:, :, 1] >> 2) << 5)
            | (rgba[:, :, 2] >> 3)
        )
    else:
        pixels = sum(((rgba[:, :, i] + 8) // 17) << (12 - 4 * i) for i in range(4))
    print(len(regions), "tiles,", heights.max(), "rows")
    return regions, pixels.astype("<u2").tobytes()


def build(private, english=False):
    global root, art
    root = private
    art = root / "records-preview"
    tiles.clear()
    backgrounds()
    labels()
    if english:
        from english_art import records
        records(root, label, add)
    from menu_art import render_button
    from hud_art import first_texture
    if english:
        from english_art import composite
        skills = composite(root, "result03")
    else:
        archive = Archive(root / "romfs/th07.dat")
        skills = first_texture(archive, "result00.anm", page=3)
    add("skills", skills.crop((0, 0, 256, 204)).resize((192, 153), Image.Resampling.LANCZOS))
    pop = ImageFont.truetype(str(root / "DFPPOP1-SB.ttf"), 63, layout_engine=ImageFont.Layout.BASIC)
    for key, text in (("save", "Save replay?"), ("replace", "Overwrite replay?"),
                      ("yes", "Yes"), ("no", "No")):
        add(key, render_button(text, pop, "#bbccff"))
    postgame = {key: tiles.pop(key) for key in ("skills", "save", "replace", "yes", "no")}
    regions, pixels = pack(postgame, False, width=256, height=256)
    output_dir = root / "romfs" / ("en" if english else "")
    (output_dir / "postgame.bin").write_bytes(b"".join(regions) + pixels)
    backdrops = {
        key: tiles.pop(key)
        for key in ("result", "resultLower", "replay", "replayLower")
    }
    backgrounds_meta, rgb = pack(backdrops, True)
    labels_meta, rgba = pack(tiles, False)
    with (root / "romfs" / ("en" if english else "") / "records.bin").open("wb") as output:
        output.write(b"REC1")
        output.writelines(backgrounds_meta)
        output.writelines(labels_meta)
        output.write(rgb)
        output.write(rgba)


if __name__ == "__main__":
    build(Path(sys.argv[1]).resolve())
