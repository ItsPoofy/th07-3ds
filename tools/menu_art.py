"""Build Japanese menu art with the TH06 supersampled label renderer."""
from io import BytesIO
import json
from pathlib import Path
from struct import pack
import sys

from PIL import Image, ImageFilter, ImageEnhance, ImageFont

from archive import Archive
from hud_art import first_texture, hud_tiles

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "th06-3ds/tools"))
from render_ui_label import mask_for

# TouhouCtr::Log categories, in Diagnostics page order.
LOG_CATEGORIES = ("Error", "Startup", "Lifecycle", "Scene", "Frame", "GPU", "Texture", "Memory", "Audio", "Input",
                  "Replay", "Timing")
DIAGNOSTICS_WIDTH, DIAGNOSTICS_HEIGHT = 512, 256
MAIN = ("Start", "Extra Start", "Practice Start", "Replay", "Score", "Music Room", "Option")
OPTIONS = ("Gameplay", "Controls", "Display", "Audio", "Content", "Language", "Player Sprites", "Reset Defaults", "Player", "SlowMode", "PoC", "Catch Up",
           "Toggle Fire", "Toggle Focus", "Key Config", "Screen Mode", "Focus Hitbox",
           "Quick Info", "Boss Bar", "FPS Counter", "Rank Display", "BGM", "SFX", "Back", "Sound Effect", "Allow 200%")
# The Diagnostics page has its own sheet; the menu sheet is nearly full.
DIAGNOSTICS = ("Diagnostics", "Performance Log", *(name + " Log" for name in LOG_CATEGORIES), "Error", "Gameplay Bug Fixes")
CONTROLS = ("Shot", "Bomb", "Slow", "Pause", "Skip", "Back")
VALUES = ("English", "日本語", "Always", "Max Power Only", "Top", "Top Alt", "Original", "Modern", "New", "OG", "On", "Off", "%", *"0123456789")
KEYS = ("START", "Press Key", "A", "B", "X", "Y", "L", "R")



def render_button(text, font, glow):
    # TH07 uses a flat white face with a narrow outline and a soft colored halo.
    scale = 3
    outer, inner = mask_for(text, font, scale)
    bounds = outer.getbbox()
    outer = outer.crop(bounds)
    inner = inner.crop(bounds)
    pad = 5 * scale
    size = (outer.width + 2 * pad, outer.height + 2 * pad)
    silhouette = Image.new("L", size)
    silhouette.paste(outer, (pad, pad))
    if text == "fps":
        image = Image.new("RGBA", size, (255, 255, 255, 0))
        image.paste("black", (pad, pad, pad + outer.width, pad + outer.height), outer)
        image.paste("white", (pad, pad, pad + inner.width, pad + inner.height), inner)
        return image.resize((round(size[0] / scale), round(size[1] / scale)), Image.Resampling.LANCZOS)
    image = Image.new("RGBA", size, glow)
    image.putalpha(silhouette.filter(ImageFilter.GaussianBlur(2 * scale)))
    image.paste("black", (pad, pad, pad + outer.width, pad + outer.height), outer)
    image.paste("white", (pad, pad, pad + inner.width, pad + inner.height), inner)
    return image.resize((round(size[0] / scale), round(size[1] / scale)), Image.Resampling.LANCZOS)


def build(root, fonts, english=False):
    loading = Image.open(root.parent / "menu-art/loading.png").convert("RGBA")
    (root / "loading.bin").write_bytes(loading.resize((320, 240)).tobytes())
    archive = Archive(root / "th07.dat")
    title = Image.open(BytesIO(archive.read("title00.jpg"))).convert("RGB")
    background = title.crop((375,55,635,440)).resize((320,240),Image.Resampling.LANCZOS)
    background = ImageEnhance.Brightness(background.filter(ImageFilter.GaussianBlur(3))).enhance(.68)
    sheet = Image.new("RGBA",(1024,512))
    background.save(root / "menu-background.bmp")
    pop = ImageFont.truetype(str(fonts["pop"]), 63, layout_engine=ImageFont.Layout.BASIC)
    compact = ImageFont.truetype(str(fonts["pop"]), 48, layout_engine=ImageFont.Layout.BASIC)
    tiles = list(hud_tiles(archive, fonts, render_button, english))
    version = json.loads((Path(__file__).resolve().parents[1] / "updates.json").read_text())["version"]
    tiles.append(("version", render_button("Version " + version.removesuffix(".0"), compact, "#ffbbee")))
    tiles.append(("Check for Updates", render_button("Check for Updates", pop, "#bbccff")))
    backdrop = Image.open(root.parent / "title-02.png")
    swish = Image.open(root.parent / "title-swish.png")
    tiles.append(("title-backdrop", backdrop.resize((320, 240), Image.Resampling.LANCZOS)))
    tiles.append(("title-swish", swish.resize((225, 39), Image.Resampling.LANCZOS)))
    # etama.anm page 1, falling weather script 23 selects sprite 47.
    weather = first_texture(archive, "etama.anm", page=1)
    tiles.append(("title-snow", weather.crop((64, 176, 96, 208))))
    for labels, color in ((MAIN, "#ffbbee"), (OPTIONS, "#bbccff"),
                          (VALUES, "#bbffcc")):
        for text in labels:
            tiles.append((text, render_button(text, pop, color)))
    for labels, color in ((CONTROLS, "#ffbbbb"), (KEYS, "#bbffcc")):
        for text in labels:
            tiles.append(("key:" + text, render_button(text, compact, color)))
    for text in ("Press any button", "Paused", "Resume", "Return to Title", "Restart", "Are you sure?",
                 "Yes", "No", "Continue?", "Continue", "Game Over"):
        tiles.append((text, render_button(text, pop, "#bbccff")))
    from selection_art import label
    if english:
        for text in ("Back in", "Retry Spell Card", "Practice Settings"):
            tiles.append((text, render_button(text, compact, "#bbccff")))
    else:
        for char in dict.fromkeys("秒後に設定画面へ戻りますスペルカード再挑戦練習タイトルる"):
            tiles.append(("practice:" + char, label(root.parent, char, 14, 24)))
    entries = pack_tiles(sheet, tiles)
    if english:
        root = root / "en"
    write_atlas(root / "menu.bin", sheet, entries)
    sheet.save(root.parent/"menu.png")


def build_diagnostics(root, fonts):
    """Write the Diagnostics page labels, which both languages share, to diagnostics.bin."""
    pop = ImageFont.truetype(str(fonts["pop"]), 63, layout_engine=ImageFont.Layout.BASIC)
    sheet = Image.new("RGBA", (DIAGNOSTICS_WIDTH, DIAGNOSTICS_HEIGHT))
    tiles = [(text, render_button(text, pop, "#bbffcc" if text == "Error" else "#bbccff")) for text in DIAGNOSTICS]
    write_atlas(root / "diagnostics.bin", sheet, pack_tiles(sheet, tiles))


def write_atlas(path, sheet, entries):
    with path.open("wb") as file:
        file.write(pack("<I",len(entries)))
        file.writelines(entries)
        file.write(sheet.tobytes())


def pack_tiles(sheet, tiles):
    """Paste tiles into sheet, largest first, and return their atlas entries."""
    occupied = [0] * sheet.height
    entries = []
    for text, tile in sorted(tiles, key=lambda pair: pair[1].size[::-1], reverse=True):
        mask = (1 << tile.width) - 1
        best = None
        for y in range(sheet.height - tile.height + 1):
            if y and occupied[y] == occupied[y - 1]:
                continue
            blocked = 0
            for line in occupied[y:y + tile.height]:
                blocked |= line
            x = 0
            while blocked & (mask << x):
                x = (blocked & (mask << x)).bit_length()
            if x + tile.width <= sheet.width:
                remaining = blocked >> (x + tile.width)
                gap = (remaining & -remaining).bit_length() - 1 if remaining else sheet.width - x - tile.width
                candidate = (gap, y, x)
                if best is None or candidate < best:
                    best = candidate
        if best is None:
            raise ValueError(f"Label sheet overflow at {text}")
        _, y, x = best
        sheet.paste(tile,(x,y))
        entries.append(pack("<32s4H",text.encode(),x,y,*tile.size))
        for line in range(y, y + tile.height):
            occupied[line] |= mask << x
    return entries
