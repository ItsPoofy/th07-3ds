"""Prepare a TH07 installation without modifying the source files."""
from pathlib import Path
import io
import subprocess
import wave
import numpy as np
from converter import sfx_pcm, music_room, dialogue, english
import shutil
import struct
import tempfile

from archive import Archive
from convert_3ds import convert as pack, tile_images

CHARACTERS = ("reimu", "marisa", "sakuya")
VERSION = b"TH07-3DS assets 9\n"


def variants(archive, dest, resources):
    for index, name in enumerate(CHARACTERS):
        filename = f"player{index:02}.anm"
        data = bytearray(archive.read(filename))
        offset = struct.unpack_from("<I", data, 48)[0]
        if struct.unpack_from("<4s2xHHH", data, offset) != (b"THTX", 5, 256, 256):
            raise ValueError(f"Unexpected player sheet in {filename}")
        frames = (resources / (name + ".rgba4")).read_bytes()
        if len(frames) != 11 * 32 * 48 * 2:
            raise ValueError(f"Invalid sprite data for {name}")
        for style in ("old", "new"):
            folder = dest / "variants" / f"{name}-{style}" / "textures"
            folder.mkdir(parents=True)
            if style == "new":
                # Only replace the four idle and seven banking frames.
                # TH07's movement scripts mirror the bank for the other direction.
                for frame in range(11):
                    x = (frame if frame < 4 else frame - 4) * 32
                    y = 0 if frame < 4 else 48
                    for row in range(48):
                        pos = offset + 16 + 2 * ((y + row) * 256 + x)
                        start = (48 * frame + row) * 64
                        data[pos:pos+64] = frames[start:start+64]
            prepared = data.copy()
            tile_images(prepared, player=True)
            (folder / filename).write_bytes(prepared)


def convert(source, output, resources, report):
    source, output = Path(source).resolve(), Path(output).resolve()
    if source == output or source.is_relative_to(output) or output.is_relative_to(source):
        raise ValueError("Keep the converter and game folders separate.")
    if output.exists():
        raise ValueError("An assets folder already exists beside the converter. Rename or move it first.")
    game, music = source / "th07.dat", source / "thbgm.dat"
    if not game.is_file() or not music.is_file():
        raise ValueError("Select the folder containing th07.dat and thbgm.dat.")
    with tempfile.TemporaryDirectory(prefix="th07-convert-", dir=output.parent) as tmp:
        dest = Path(tmp) / "romfs"
        report("Checking game data and music…")
        archive = Archive(game)
        if not {"player00.anm", "player01.anm", "player02.anm", "thbgm.fmt"} <= archive.entries.keys():
            raise ValueError("This archive is not a complete TH07 installation.")
        report("Preparing textures…")
        shutil.copytree(resources / "bundled-assets", dest)
        prepare_audio(archive, music, dest / "audio", resources, report)
        report("Preparing dialogue and Music Room…")
        dialogue.build(archive, dest)
        music_room.build(archive, dest, resources)
        english.build(archive, dest / "en", resources)
        pack(game, dest / "th07.pack")
        report("Installing player sprites…")
        variants(archive, dest, resources)
        (dest / "asset-version.txt").write_bytes(VERSION)
        dest.rename(output)



def prepare_audio(archive, music, output, resources, report):
    output.mkdir()
    fmt = archive.read("thbgm.fmt")
    with tempfile.TemporaryDirectory(dir=output.parent.parent) as folder, music.open("rb") as source:
        if struct.unpack("<3I", source.read(12)) != (0x5641575a, 1, 0x700):
            raise ValueError("Unexpected TH07 music archive version.")
        tracks = set()
        for pos in range(0, len(fmt) - 51, 52):
            if not fmt[pos]:
                break
            raw, start, _, intro, length, codec, channels, rate, _, align, bits = struct.unpack_from(
                "<16s4IHHIIHH", fmt, pos)
            name = raw.split(b"\0")[0].decode("ascii")
            if (not name.startswith("th07_") or not name.endswith(".wav") or
                    not name[5:-4].isalnum() or name in tracks or
                    (codec, channels, align, bits) != (1, 2, 4, 16) or
                    intro >= length or intro % 4 or length % 4 or start + length > music.stat().st_size):
                raise ValueError("Invalid track in TH07 music archive.")
            tracks.add(name)
            path = Path(folder) / name
            source.seek(start)
            with wave.open(str(path), "wb") as wav:
                wav.setparams((2, 2, rate, 0, "NONE", ""))
                wav.writeframes(source.read(length))
            path.with_suffix(".pos").write_bytes(struct.pack("<II", intro // 4, length // 4))
        if len(tracks) != 20:
            raise ValueError("Incomplete TH07 soundtrack.")
        report("Encoding 20 stereo tracks as DSP-ADPCM…")
        subprocess.run([resources / "PrepareAudio.exe", folder, folder, output],
                       check=True, creationflags=subprocess.CREATE_NO_WINDOW)
        if any(not (output / name).with_suffix(".ndsp").is_file() for name in tracks):
            raise ValueError("Missing encoded music track.")
    report("Preparing PCM16 sound effects…")
    for name in archive.entries:
        if not name.endswith(".wav"):
            continue
        with wave.open(io.BytesIO(archive.read(name))) as wav:
            pcm = wav.readframes(wav.getnframes())
            if wav.getsampwidth() == 1:
                pcm = ((np.frombuffer(pcm, dtype=np.uint8).astype("<i2") - 128) << 8).tobytes()
            elif wav.getsampwidth() != 2:
                raise ValueError(f"Unsupported sample width in {name}")
            data = sfx_pcm.encode(pcm, wav.getframerate(), wav.getnchannels())
            (output / Path(name).name).with_suffix(".pcm").write_bytes(data)
