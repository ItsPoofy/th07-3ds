"""Extract the updater's UI files from the published Windows converter."""
import argparse
import json
from pathlib import Path

from PyInstaller.archive.readers import CArchiveReader

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("converter", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
config = json.loads(Path(__file__).resolve().parents[1].joinpath("updates.json").read_text())
archive = CArchiveReader(str(args.converter))
entries = {name.replace("\\", "/"): name for name in archive.toc}
for name in config["assets"]:
    target = args.output / name
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(archive.extract(entries["resources/bundled-assets/" + name]))
(args.output / "asset-version.txt").write_text(f"TH07-3DS assets {config['format']}\n", encoding="ascii")
