"""Prepare wide title surfaces before packaging the two language sets."""
import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter


def splash(source):
    image = Image.open(source).convert("RGB")
    pixels = np.asarray(image)
    # The red channel separates the dark violet mark from the gray subtitle.
    logo = pixels[418:465, 470:750].astype(float)
    opacity = np.clip((150 - logo[:, :, 0]) / 136, 0, 1)
    mask = np.zeros(pixels.shape[:2], dtype=np.uint8)
    mask[418:477, 470:797] = (pixels[418:477, 470:797, 1] < 179) * 255
    mask = cv2.dilate(mask, np.ones((7, 7), np.uint8))
    base = Image.fromarray(cv2.inpaint(pixels, mask, 6, cv2.INPAINT_TELEA))
    alpha = Image.fromarray(np.uint8(opacity * 255))
    base.paste((104, 66, 143), (470, 405, 750, 452), alpha.filter(ImageFilter.GaussianBlur(2)))
    base.paste((24, 0, 44), (470, 405, 750, 452), alpha)
    font = ImageFont.truetype("C:/Windows/Fonts/GOTHIC.TTF", 80)
    caption = "Project Shrine Maiden."
    bounds = font.getbbox(caption)
    ink = Image.new("L", (bounds[2] - bounds[0], bounds[3] - bounds[1]))
    ImageDraw.Draw(ink).text((-bounds[0], -bounds[1]), caption, font=font, fill=255)
    ink = ink.resize((266, 19), Image.Resampling.LANCZOS)
    base.paste((79, 70, 98), (520, 457, 786, 476), ink)
    return base


def phantasm(source):
    image = Image.open(source).convert("RGB")
    if image.size != (640, 480):
        raise ValueError("Expected the original Phantasm unlock screen")
    # Scale both complete elements uniformly and keep the gap around the title.
    wide = Image.new("RGB", (800, 480), "black")
    for top, bottom, y in ((112, 328, 48), (360, 472, 335)):
        band = image.crop((0, top, 640, bottom))
        wide.paste(band.resize((800, band.height * 5 // 4), Image.Resampling.LANCZOS), (0, y))
    return wide


def build(root):
    art = root / "menu-art"
    romfs = root / "romfs"
    (romfs / "en").mkdir(exist_ok=True)
    splash(art / "th07logo-wide.png").save(romfs / "splash.bmp")
    phantasm(art / "phantasm.jpg").save(romfs / "phantasm-wide.bmp")
    phantasm(root / "english/th07/phantasm.jpg").save(romfs / "en/phantasm-wide.bmp")
