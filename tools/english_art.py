"""Build English 3DS atlases from the private thcrap exports and layered masters."""
from functools import cache
import json
from pathlib import Path
import shutil

from PIL import Image, ImageFont, ImageFilter, ImageOps
from psd_tools import PSDImage

import menu_art
import records_art
import selection_art
from selection_art import label, mask_for, FILTER

HUD_NAMES = ("Reimu Hakurei", "Marisa Kirisame", "Sakuya Izayoi", "Cirno", "Letty Whiterock",
             "Chen", "Alice Margatroid", "Lily White", "Prismriver Sisters", "Youmu Konpaku",
             "Yuyuko Saigyouji", "Ran Yakumo", "Yukari Yakumo")
HUD_TITLES = ("Shrine Maiden of Paradise", "Ordinary Black Magician", "Scarlet Devil Maid",
              "Ice Fairy", "What Winter Left Behind", "Black Cat of Ill Omen",
              "Seven-Colored Puppeteer", "Spring Herald", "Poltergeist Sisters",
              "Half-Phantom Gardener", "Ghost of Hakugyokurou", "Shikigami of a Shikigami",
              "Mastermind of Spiriting Away")
LEVEL_NAMES = (("Primer", "For those who aren't very good at shooting games."),
               ("Ordinary", "For those who are good at shooting games."),
               ("Barrier", "For those who play shooting games at the arcade."),
               ("Miracle", "For those who are praiseworthy."),
               ("Liú Fēng", "The road that shouldn't be taken."),
               ("Fantasy", "Planned chaos."))
PROFILES_EN = (
    ("Medium", "Medium", "3", "Low", "Smaller hitbox", "Longer deathbomb window"),
    ("Fast", "Medium", "2", "High", "Lower point of collection", "Wider item collection range"),
    ("Medium", "Fast", "4", "Medium", "Wider graze range", "Less Cherry lost on a miss"),
)
SHOTS = ("Spirit", "Dream", "Magic", "Love", "Illusion", "Time")


@cache
def composite(root, name):
    # The sl_pl00 master has Sakuya visible. Use the published siblings.
    if name in ("sl_pl00", "sl_pl01"):
        return Image.open(root / f"english/th07/data/title/{name}.png").convert("RGBA")
    if name == "sl_pl02":
        name = "sl_pl00"
    source = next((root / "THPatch PSD").glob(f"*-{name}.psd"))
    return PSDImage.open(source).topil().convert("RGBA")


def practice_prompt():
    font = ImageFont.truetype("C:/Windows/Fonts/PAPYRUS.TTF", 96)
    border, ink = mask_for("Select Practice.", font, 9)
    line = ImageOps.colorize(ink, "black", "white")
    line.putalpha(border)
    line = line.crop(border.getbbox())
    # The four sl_text headers share a 50-pixel "Select" and a 26-pixel face.
    prefix = mask_for("Select", font, 0)[1].getbbox()
    width = round(line.width * 50 / (prefix[2] - prefix[0]))
    line = line.resize((width, 32), FILTER)
    tile = Image.new("RGBA", (256, 48))
    tile.alpha_composite(line, ((256 - line.width) // 2, 8))
    glow = Image.new("RGBA", tile.size, "#75deec")
    glow.putalpha(tile.getchannel("A").filter(ImageFilter.GaussianBlur(2)).point(lambda a: min(255, a * 2)))
    glow.alpha_composite(tile)
    return glow


def practice(root, tiles):
    translations = {
        "カスタム練習": "Custom Practice", "ステージ": "Stage", "開始地点": "Start Point",
        "場面": "Scene", "フェーズ": "Phase", "オプション": "Options", "練習開始": "Start Practice",
        "区間": "Section", "最初から": "From Start", "道中": "Stage Section", "中ボス": "Midboss",
        "ボス": "Boss", "通常攻撃": "Nonspell", "スペルカード": "Spell Card", "フレーム": "Frame",
        "残機": "Lives", "ボム": "Bombs", "パワー": "Power", "スコア": "Score", "グレイズ": "Graze",
        "点アイテム": "Point Items", "累計点アイテム": "Total Point Items", "ステージ点アイテム": "Stage Point Items",
        "桜点": "Cherry", "桜点最大値": "Cherry Max", "桜点＋": "Cherry+",
        "スペルボーナス": "Spell Bonus", "ランク": "Rank", "ランク固定": "Lock Rank",
        "停止するまで繰り返す": "Repeat Until Stopped", "区間終了で停止": "Stop at Section End",
        "会話スキップ": "Skip Dialogue", "機体偽装": "Simulate Shot Type",
        "初期設定に戻す": "Reset Defaults", "オン": "On", "オフ": "Off", "選択中": "Selected",
        "エクストラ": "Extra", "ファンタズム": "Phantasm", "発狂": "Final Phase",
        "全展開": "Full Pattern", "第２段階": "Phase 2", "混沌": "Chaos", "履歴": "History",
        "通常": "Nonspell", "中ボス通常": "Midboss Nonspell", "前半": "First Half", "後半": "Second Half",
        "ルナサ 通常": "Lunasa Nonspell", "メルラン 通常": "Merlin Nonspell", "リリカ 通常": "Lyrica Nonspell",
    }
    translations.update(zip("霊符 夢符 魔符 恋符 幻符 時符".split(), SHOTS))
    for key in tiles:
        if not key.isascii():
            base = key.rstrip("12345678")
            value = translations[base]
            if base != key:
                value += " " + key[len(base):]
            tiles[key] = label(root, value, 16, 224)
    for i, shot in enumerate(SHOTS):
        tiles[f"shot{i}"] = label(root, f"{shot}  {'AB'[i % 2]}", 20, 122, "red" if i % 2 else "ice")
    tiles["prompt"] = practice_prompt()
    stroke = Image.open(root / "title-preview/difficulty-textless.png").convert("RGBA")
    for i, (name, mode, desc, note) in enumerate((
        ("Journey", "Regular Practice", "Practice a complete stage.", "Scores recorded"),
        ("Focus", "Custom Practice", "Practice a specific section or attack.", "Scores not recorded"),
    )):
        title, description, card = selection_art.difficulty_art(root, stroke, i, name, mode, desc, practice=True)
        tiles[f"title{i}"] = title
        tiles[f"desc{i}"] = description
        tiles[f"mode{i}"] = card
        tiles[f"note{i}"] = label(root, note, 16, 192)
    for key, tile in zip(("lockedTitle", "lockedDesc", "lockedCard"),
                         selection_art.difficulty_art(root, stroke, 4, "??", "????????", "????????")):
        grey = ImageOps.grayscale(tile).convert("RGBA")
        grey.putalpha(tile.getchannel("A"))
        tiles[key] = grey


def records(root, render, add):
    add("logo", composite(root, "result02").crop((2, 114, 234, 161)).resize((145, 29), FILTER))
    add("repLogo", composite(root, "replay00").crop((0, 0, 256, 32)).resize((179, 22), FILTER))
    for prefix, width, values in (
        ("name", 82, ("Reimu", "Marisa", "Sakuya")),
        ("shot", 55, SHOTS),
        ("stat", 126, ("Total Time", "Play Time", "Attempts", "Clears", "Continues", "Practice", "Retries")),
        ("short", 44, ("Reimu A", "Reimu B", "Marisa A", "Marisa B", "Sakuya A", "Sakuya B", "Total")),
    ):
        for i, text in enumerate(values):
            render(f"{prefix}{i}", text, 12, width)
    for key, value in {
        "diff6": "All Levels", "cards": "Spell History", "stats": "Statistics", "back": "Back",
        "prev": "Prev", "next": "Next", "play": "Play", "all": "All Characters", "unknown": "?????",
        "none": "No replays found", "slow": "Slowdown", "normal": "Normal", "skip": "Slowdown",
        "boss": "Boss Fight",
    }.items():
        render(key, value, 13)
    cards = json.loads((root / "english/th07/spells.js").read_text(encoding="utf8"))
    for i in range(141):
        render(f"card{i}", cards[str(i)], 11, 200)


def prepare_resources(root, resources):
    target = resources / "english"
    target.mkdir(exist_ok=True)
    patch = root / "english/th07"
    for source in [*patch.glob("*.jdiff"), patch / "musiccmt.js", patch / "spells.js",
                   root / "english/themes.js"]:
        shutil.copy2(source, target / source.name)
    for name in ("front", "std1txt", "title02", "sl_pltx", "sl_text"):
        composite(root, name).save(target / f"{name}.png")
    for source in (patch / "data").rglob("*.png"):
        if source.stem in ("music00", "ename", "pause", "ascii", "stg6enm2", "staff01") or source.stem.startswith("std"):
            if source.stem != "std1txt":
                shutil.copy2(source, target / source.name)


def build(root):
    romfs = root / "romfs"
    (romfs / "en").mkdir(exist_ok=True)
    fonts = {"pop": root / "DFPPOP1-SB.ttf", "gothic": romfs / "dialogue.ttc"}
    menu_art.build(romfs, fonts, english=True)
    selection_art.build(root, english=True)
    records_art.build(root, english=True)


if __name__ == "__main__":
    import sys
    build(Path(sys.argv[1]).resolve())
