"""Build the private RomFS for the SDL3 port."""
import argparse
from PIL import Image
from pathlib import Path
import shutil
from fontTools.ttLib import TTCollection
from menu_art import build, build_diagnostics
import selection_art
import records_art
import english_art
import title_surfaces


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("game", type=Path)
    parser.add_argument("fonts", type=Path)
    parser.add_argument("--menu-font",type=Path)
    parser.add_argument("--private",type=Path,default=Path(__file__).resolve().parents[3]/"Local Files/th7-3ds")
    args = parser.parse_args()
    root = args.private/"romfs"
    root.mkdir(exist_ok=True,parents=True)
    fonts = {"gothic": next(args.fonts.rglob("DFLgs9.ttc"))}
    collection = args.menu_font or next(args.fonts.rglob("*DFPPOP1-SB*.ttc"))
    fonts["pop"] = args.private / "DFPPOP1-SB.ttf"
    with TTCollection(collection) as faces:
        face = next(font for font in faces.fonts if font["name"].getDebugName(1) == "DFPPOP1-SB")
        face.save(fonts["pop"])
    for name in ["th07.dat"]:
        source = args.game/name
        dest = root/name
        if not dest.exists() or dest.stat().st_mtime_ns != source.stat().st_mtime_ns:
            shutil.copy2(source,dest)
    shutil.copy2(fonts["gothic"],root/"dialogue.ttc")
    focus = args.private.parent / "th6-3ds/assets/pc/ui"
    for name in ("focus-th20.bin", "focus-dot.bin"):
        shutil.copy2(focus / name, root / name)
    shutil.copy2(focus.parent / "textures/boss-lifebar.bin", root / "boss-lifebar.bin")
    title_surfaces.build(args.private)
    for name in ("title", "result"):
        image = Image.open(args.private / f"menu-art/{name}-wide.png").convert("RGB")
        if image.size != (800, 480):
            raise ValueError(f"Expected an 800x480 {name} backdrop")
        image.save(root / f"{name}-wide.bmp")
    build(root, fonts)
    build_diagnostics(root, fonts)
    selection_art.build(args.private)
    records_art.build(args.private)
    english_art.build(args.private)


if __name__ == "__main__":
    main()
