"""Package the TH07 folder picker and converter resources on Windows."""
from pathlib import Path
import argparse
import subprocess
import sys
import shutil

from prepare_sprites import prepare
import original_bars
import english_art
import menu_art
import title_surfaces
from convert_3ds import bundle_art, spell_hud
from converter import music_room

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--private", type=Path, default=root.parents[1]/"Local Files/th7-3ds")
private = parser.parse_args().private.resolve()
work = private / "build/converter-v4"
resources = work / "resources"
bundled = resources / "bundled-assets"
bundled.mkdir(parents=True, exist_ok=True)
title_surfaces.build(private)
menu_art.build(private / "romfs", {"pop": private / "DFPPOP1-SB.ttf", "gothic": private / "romfs/dialogue.ttc"})
menu_art.build_diagnostics(private / "romfs", {"pop": private / "DFPPOP1-SB.ttf"})
english_art.build(private)
english_art.prepare_resources(private, resources)
bundle_art(private / "romfs", bundled)
spell_hud(private.parent / "th6-3ds/assets/pc/textures", bundled / "spell-hud.bin")
original_bars.build(private, bundled)
for name in ("boss-lifebar.bin", "dialogue.ttc", "focus-dot.bin", "focus-th20.bin"):
    shutil.copy2(private/"romfs"/name, bundled/name)
shutil.copytree(root/"tools/converter/audio", resources, dirs_exist_ok=True)
music_room.controls(private / "DFPPOP1-SB.ttf", private.parent / "th6-3ds/assets/pc/data",
                    resources / "music-controls.png")
prepare(private, resources)
subprocess.run([sys.executable, "-m", "PyInstaller", "--noconfirm",
                "--onefile", "--windowed", "--name", "TH07-Asset-Converter",
                "--paths", str(root/"tools"), "--paths", str(root/"tools/converter"),
                "--add-data", str(resources)+";resources",
                "--distpath", str(private/"dist"), "--workpath", str(work),
                "--specpath", str(work), str(root/"tools/converter/app.py")], check=True)
