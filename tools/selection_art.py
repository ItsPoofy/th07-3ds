"""Build native selection labels with TH06's supersampling and shadow settings."""
from pathlib import Path
from struct import pack
import sys

from PIL import Image, ImageFont, ImageFilter, ImageOps
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "th06-3ds/tools"))
from render_ui_label import mask_for
from ui_text_styles import STYLES

LEVELS = [
    ("入門", "Easy Level", "シューティングゲームが苦手な方向け"),
    ("普通", "Normal Level", "シューティングゲームが普通な方向け"),
    ("難関", "Hard Level", "アーケードでシューティングをやる方向け"),
    ("驚異", "Lunatic Level", "奇特な方向け"),
    ("流風", "Extra Level", "通るべきで無い道"),
    ("幻想", "Phantasm Level", "予定された無秩序"),
]
PROFILES = [
    ("中", "中", "3", "小", "敵弾とのあたり判定が小さい", "喰らいボム有効時間が長い"),
    ("速", "中", "2", "大", "アイテム最高得点の位置が低い", "アイテムの取得範囲が広い"),
    ("中", "速", "4", "中", "かすり有効範囲が大きい", "ミス時のCherry減少率が少ない"),
]
SAMPLES = STYLES["menu_row"].samples
FILTER = Image.Resampling.LANCZOS


def label(root, text, size, width, color="white", latin=False):
    if text == "Liú Fēng" or (text.isascii() and text.strip("?")):
        latin = True
    path = root / ("georgia.ttf" if latin else "DFKoIn-W4.ttc")
    if text in ("Primer", "Ordinary", "Barrier", "Miracle", "Liú Fēng", "Fantasy", "Regular", "Custom"):
        path = Path("C:/Windows/Fonts/MTCORSVA.TTF")
    font = ImageFont.truetype(str(path), size*SAMPLES, index=0 if latin else 2,
                              layout_engine=ImageFont.Layout.BASIC)
    outer, face = mask_for(text, font, SAMPLES * (2 if size >= 24 else 1))
    bounds = outer.getbbox()
    outer, face = outer.crop(bounds), face.crop(bounds)
    tile = Image.new("RGBA", outer.size, "#080215")
    tile.putalpha(outer)
    if color in ("ice", "red"):
        end = "#f5647f" if color == "red" else "#55d7ff"
        gradient = ImageOps.colorize(Image.linear_gradient("L"), "white", end)
        tile.paste(gradient.resize(tile.size), mask=face)
    else:
        tile.paste(color, (0, 0, *tile.size), face)
    target = min(width-6, round(tile.width/SAMPLES)), round(tile.height/SAMPLES)
    tile = tile.resize(target, FILTER)
    result = Image.new("RGBA", (target[0]+6, target[1]+6))
    shadow = tile.getchannel("A").filter(ImageFilter.GaussianBlur(max(.5, size/26)))
    offset = max(1, round(size/13))
    result.paste((0, 0, 0, 166), (2+offset, 2+offset, 2+offset+tile.width, 2+offset+tile.height), shadow)
    result.alpha_composite(tile, (2, 2))
    return result


def centered_card(root, card, name, subtitle, width):
    lines = [label(root, name, 27, width, "ice"), label(root, subtitle, 16, 180, latin=True)]
    # Center the visible outlines, ignoring the offset shadow and transparent padding.
    bounds = [line.getchannel("A").point(lambda a: 255 if a >= 192 else 0).getbbox() for line in lines]
    gap = 1
    y = (card.height - sum(b - t for _, t, _, b in bounds) - gap) // 2
    ink = Image.new("RGBA", card.size)
    for line, (left, top, right, bottom) in zip(lines, bounds):
        ink.alpha_composite(line, ((card.width - left - right) // 2, y - top))
        y += bottom - top + gap
    glow = Image.new("RGBA", card.size, "#9de3ff")
    glow.putalpha(ink.getchannel("A").filter(ImageFilter.GaussianBlur(3)))
    card.alpha_composite(glow)
    card.alpha_composite(ink)
    return card


def difficulty_art(root, stroke, i, jp, en, description, practice=False):
    header = Image.new("RGBA", (254, 68))
    header.alpha_composite(label(root, jp, 40, 168 if len(jp) > 2 else 102, "ice"), (0, 0))
    header.alpha_composite(label(root, en, 24, 218, latin=True), (35, 31))
    yield header.crop(header.getbbox())
    yield label(root, description, 19, 376)
    y = min(i, 4)*96
    card = stroke.crop((0, y, 249, y+93)).resize((224, 47), FILTER)
    if practice or i >= 4:
        card = ImageOps.expand(card, border=(0, 10), fill=0)
        yield centered_card(root, card, jp, en, 135).crop((0, 0, 224, 61))
        return
    text = Image.new("RGBA", card.size)
    text.alpha_composite(label(root, jp, 27, 135 if len(jp) > 2 else 76, "ice"), (16, 0))
    text.alpha_composite(label(root, en, 16, 176, latin=True), (40, 20))
    # Blur into transparent gutters, not against the edge of the row.
    card = ImageOps.expand(card, border=(0, 10), fill=0)
    text = ImageOps.expand(text, border=(0, 10), fill=0)
    halo = Image.new("RGBA", card.size, "#9de3ff")
    halo.putalpha(text.getchannel("A").filter(ImageFilter.GaussianBlur(4)))
    card.alpha_composite(halo)
    card.alpha_composite(text)
    # Retain the full halo and two rows of clear pixels underneath it.
    yield card.crop((0, 0, card.width, card.height - 6))


def artwork(root, english=False):
    stroke = Image.open(root/"title-preview/difficulty-textless.png").convert("RGBA")
    if english:
        from english_art import LEVEL_NAMES, PROFILES_EN, composite
        levels = [(name, LEVELS[i][1], desc) for i, (name, desc) in enumerate(LEVEL_NAMES)]
    else:
        levels = LEVELS
    for i, (jp, en, description) in enumerate(levels):
        yield from difficulty_art(root, stroke, i, jp, en, description)
    for i, values in enumerate(PROFILES_EN if english else PROFILES):
        info = Image.new("RGBA", (252, 130))
        keys = ("Speed", "Focused Speed", "Bombs", "Cherry Loss") if english else (
            "移動速度", "低速時速度", "ボム初期数", "Cherry減少率")
        for j, key in enumerate(keys):
            info.alpha_composite(label(root, key, 14, 120), (0, j*17))
            info.alpha_composite(label(root, values[j], 14, 76 if english else 27, "#fff5c3"), (135, j*17))
        info.alpha_composite(label(root, "Abilities" if english else "特殊能力", 14, 100, "#b7caff"), (0, 70))
        for j in range(2):
            info.alpha_composite(label(root, values[4+j], 14, 248, "#e2ebff"), (0, 89+j*18))
        yield info.crop((0, 0, *info.getbbox()[2:]))
        girl = Image.open(root/f"menu-art/page{i+3}.png").crop((0, 0, 256, 480))
        portrait = Image.new("RGBA", (106, 240))
        shade = girl.resize((192, 360), FILTER)
        shade.putalpha(shade.getchannel("A").point(lambda a: round(.32*a)))
        portrait.alpha_composite(shade, (-84, -26))
        # Dissolve the enlarged shadow into the footer instead of clipping at the name.
        alpha = np.asarray(portrait.getchannel("A"), dtype=float)
        fade = np.clip((239 - np.arange(240)) / 54, 0, 1)
        portrait.putalpha(Image.fromarray((alpha * fade[:, None]).astype(np.uint8)))
        portrait.alpha_composite(girl.resize((102, 191), FILTER), (2, 18))
        yield portrait
    yield Image.open(root/"selection-preview/ascii.png").crop((0, 32, 256, 128))


    # Keep neighbouring portrait pixels out of each shot panel. Downsample
    # in premultiplied alpha with clean, transparent gutters on both sides.
    for page in range(3, 6):
        source = Image.open(root/f"menu-art/page{page}.png").convert("RGBA")
        if english:
            source = composite(root, f"sl_pl0{page-3}")
        for y in (0, 256):
            shot = source.crop((256, y, 512, y+128))
            if not english:
                shot.paste(0, (0, 0, 7, 128))
                shot.paste(0, (251, 0, 256, 128))
            yield shot.resize((174, 87), FILTER)


def selection_prompt(root, japanese, english):
    """Calibrated against the 256x48 Choose Level sprite on title page 7."""
    size = (256, 48)
    lettering = Image.new("RGBA", size)
    for text, path, index, height, anchor, top, stroke in (
        (japanese, "DFKoIn-W4.ttc", 2, 18, 129, 14, 10),
        (english, "georgia.ttf", 0, 12, 218, 30, 12),
    ):
        font = ImageFont.truetype(str(root / path), 96, index=index,
                                  layout_engine=ImageFont.Layout.BASIC)
        border, ink = mask_for(text, font, stroke)
        if index:
            width = round(19.3 * len(text)) - 3
            x = anchor - width // 2
        else:
            width = round(99 * font.getlength(text) / font.getlength("Choose Level."))
            x = anchor - width

        # Fit the entire outlined line with a transparent margin on all sides.
        l, t, r, b = ink.getbbox()
        sx, sy = (r - l) / width, (b - t) / height
        drop = 0 if index else 2
        bounds = (round(l - 3 * sx), round(t - 3 * sy) - drop,
                  round(r + 3 * sx), round(b + 3 * sy) - drop)
        line = ImageOps.colorize(ink, "black", "white")
        line.putalpha(border)
        line = line.crop(bounds).resize((width + 6, height + 6), Image.Resampling.BOX)
        lettering.alpha_composite(line, (x - 3, top - 3))

    # One continuous outer glow behind both lines, including their overlap.
    halo = Image.new("RGBA", size, "#bbffff")
    glow = lettering.getchannel("A").filter(ImageFilter.GaussianBlur(1.5))
    halo.putalpha(glow.point(lambda value: min(255, round(value * 1.75))))
    halo.alpha_composite(lettering)
    return halo


def practice_art(root, english=False):
    import records_art

    labels = """カスタム練習 ステージ 開始地点 場面 フェーズ オプション 練習開始 区間
        最初から 道中 中ボス ボス 通常攻撃 スペルカード フレーム 残機 ボム パワー スコア
        グレイズ 点アイテム 累計点アイテム ステージ点アイテム 桜点 桜点最大値 桜点＋
        スペルボーナス ランク ランク固定 停止するまで繰り返す 区間終了で停止 会話スキップ
        機体偽装 初期設定に戻す オン オフ 選択中 霊符 夢符 魔符 恋符 幻符 時符
        エクストラ ファンタズム 発狂 全展開 第２段階 混沌 履歴 ????????"""
    tiles = {}
    for text in labels.split():
        tiles[text] = label(root, text, 18, 256)
    for i in range(1, 9):
        for prefix in ("通常", "中ボス通常", "ステージ", "前半", "後半", "区間"):
            text = f"{prefix}{i}"
            tiles[text] = label(root, text, 18, 200)
        if i < 4:
            for sister in ("ルナサ", "メルラン", "リリカ"):
                text = f"{sister} 通常{i}"
                tiles[text] = label(root, text, 18, 190)
        if i <= 6:
            tiles[f"STAGE {i}"] = label(root, f"STAGE {i}", 19, 155, latin=True)
    for digit in "0123456789/":
        tiles[digit] = label(root, digit, 18, 28, latin=True)

    def bilingual(jp, en, size, width):
        tile = Image.new("RGBA", (width, 72))
        tile.alpha_composite(label(root, jp, size, width - 14, "ice"), (0, 0))
        tile.alpha_composite(label(root, en, round(size * .63), width - 36, latin=True),
                             (32, round(size * .77)))
        return tile.crop(tile.getbbox())

    tiles["prompt"] = selection_prompt(root, "練習方法を選択すること", "Choose Practice.")
    for i, shot in enumerate(("霊符", "夢符", "魔符", "恋符", "幻符", "時符")):
        color = "red" if i % 2 else "ice"
        tiles[f"shot{i}"] = label(root, f"{shot}  {'AB'[i % 2]}", 20, 122, color)
    stroke = Image.open(root / "title-preview/difficulty-textless.png").convert("RGBA")
    for i, (jp, en, description) in enumerate((
        ("通常練習", "Regular Practice", "ステージを通して練習する方向けです"),
        ("カスタム練習", "Custom Practice", "苦手な場面を練習する方向けです"),
    )):
        tiles[f"title{i}"] = bilingual(jp, en, 35, 276)
        tiles[f"desc{i}"] = label(root, description, 19, 376)
        tiles[f"note{i}"] = label(root, "（スコア記録なし）" if i else "（スコア記録あり）", 16, 192)
        card = stroke.crop((0, 96*i, 249, 96*i + 93)).resize((224, 47), FILTER)
        card = ImageOps.expand(card, border=(0, 10), fill=0)
        tiles[f"mode{i}"] = centered_card(root, card, jp, en, 174)

    masked = difficulty_art(root, stroke, 4, "？？", "????????", "????????")
    for key, tile in zip(("lockedTitle", "lockedDesc", "lockedCard"), masked, strict=True):
        grey = ImageOps.grayscale(tile).convert("RGBA")
        grey.putalpha(tile.getchannel("A"))
        tiles[key] = grey

    if english:
        from english_art import practice
        practice(root, tiles)
    regions, pixels = records_art.pack(tiles, False, 40)
    with (root / "romfs" / ("en" if english else "") / "practice.bin").open("wb") as out:
        out.write(pack("<I", len(regions)))
        out.writelines(regions)
        out.write(pixels)


def build(root, english=False):
    sheet = Image.new("RGBA", (1024, 512))
    tiles = list(artwork(root, english))
    practice_art(root, english)
    regions = [None]*len(tiles)
    heights = [0]*sheet.width
    # Group similar heights so short captions can fill the skyline gaps.
    def priority(pair):
        tile = pair[1]
        if english:
            return tile.height + tile.width * .7
        return round(tile.height / 16) * 16 + tile.width * 0.625

    for index, tile in sorted(enumerate(tiles), key=priority, reverse=True):
        y, x = min((max(heights[x:x+tile.width]), x) for x in range(sheet.width-tile.width+1))
        if y+tile.height > sheet.height:
            raise ValueError("Selection sheet overflow")
        sheet.paste(tile, (x, y))
        regions[index] = pack("<4H", x, y, *tile.size)
        heights[x:x+tile.width] = [y+tile.height]*tile.width
    rgba = np.asarray(sheet, dtype=np.uint16)
    packed = sum(((rgba[:,:,i]+8)//17) << (12-4*i) for i in range(4))
    with (root / "romfs" / ("en" if english else "") / "selection.bin").open("wb") as output:
        output.writelines(regions)
        output.write(packed.astype("<u2").tobytes())
    sheet.save(root / ("english/selection.png" if english else "selection.png"))
