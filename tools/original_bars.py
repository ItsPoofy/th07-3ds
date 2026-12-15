"""Prepare TH07's OG frame strips and the PC ASCII cursor for direct GPU upload."""
from PIL import Image, ImageDraw, ImageFont, ImageOps, ImageFilter
from convert_3ds import rgba8, tiled

STAGES = ("第一面", "第二面", "第三面", "第四面", "第五面", "第六面", "追加面", "幻想面")
RANKS = ("入門", "普通", "難関", "驚異", "流風", "幻想")


def lettering(text, height, step, font, accent=False):
    # Supersample the engraved lettering before reducing to the 3DS pixel grid.
    scale = 4
    mask = Image.new("L", (20 * scale, height * scale))
    draw = ImageDraw.Draw(mask)
    for i, char in enumerate(text):
        y = (height + (2*i + 1 - len(text)) * step) * scale // 2
        draw.text((10 * scale, y), char, font=font, fill=255, anchor="mm")
    ink = Image.new("RGBA", mask.size)
    border = Image.new("RGBA", mask.size, "#180916")
    border.putalpha(mask.filter(ImageFilter.MaxFilter(7)))
    ink.alpha_composite(border)
    gradient = ImageOps.colorize(Image.linear_gradient("L"), "#fff4d0" if accent else "#fff8fb",
                                 "#ef8ab4" if accent else "#baa1d7").resize(mask.size)
    ink.paste(gradient, mask=mask)
    return ink.resize((20, height), Image.Resampling.LANCZOS)


def build(private, dest):
    # The two 40px strips are precomposed without lettering or frames.
    with Image.open(private / "menu-art/original-bars.png") as background:
        if background.size != (80, 240):
            raise ValueError("Expected two 40x240 OG sidebar backgrounds")
        sheet = Image.new("RGBA", (256, 256))
        sheet.paste(background.convert("RGBA"), (0, 0))

    def font(size):
        return ImageFont.truetype(str(private / "DFKoIn-W4.ttc"), size * 4, index=2)
    clean = sheet.copy()
    sheet.alpha_composite(lettering("東方妖々夢", 240, 22, font(18)), (10, 0))
    for i, label in enumerate(STAGES + RANKS):
        strip = lettering(label, 96, 21, font(16), i >= len(STAGES))
        sheet.alpha_composite(strip, (80 + i % 8 * 20, i // 8 * 96))
    # TH06 TEXT_RIGHT_ARROW (0x7f) uses separate colour and alpha sheets.
    data = private.parent / "th6-3ds/assets/pc/data"
    box = (240, 112, 256, 128)
    cursor = Image.open(data / "ascii.png").convert("RGB").crop(box)
    cursor.putalpha(Image.open(data / "ascii_a.png").convert("L").crop(box))
    sheet.paste(cursor, (80, 192))
    (dest / "original-bars.bin").write_bytes(tiled(rgba8(sheet)))
    sheet.save(private / "hud-preview/original-bars.png")

    latin = ImageFont.truetype(str(private / "georgia.ttf"), 4 * 13)
    clean.alpha_composite(lettering("PERFECT CHERRY BLOSSOM", 240, 10,
                                    ImageFont.truetype(str(private / "georgia.ttf"), 4 * 10)), (10, 0))
    labels = [f"STAGE {i}" for i in range(1, 7)] + ["EXTRA", "PHANTASM"]
    for i, name in enumerate(labels + ["EASY", "NORMAL", "HARD", "LUNATIC", "EXTRA", "PHANTASM"]):
        step = min(15, 90 // len(name))
        clean.alpha_composite(lettering(name, 96, step, latin, i >= 8), (80 + i % 8 * 20, i // 8 * 96))
    clean.paste(cursor, (80, 192))
    (dest / "en/original-bars.bin").write_bytes(tiled(rgba8(clean)))
    clean.save(private / "hud-preview/original-bars-en.png")
