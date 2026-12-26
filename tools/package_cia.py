"""Package the asset-free ELF for a homebrew-enabled Nintendo 3DS."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import wave

parser = argparse.ArgumentParser()
parser.add_argument('build', type=Path)
parser.add_argument('--makerom', default='makerom')
parser.add_argument('--bannertool', default='bannertool')
parser.add_argument('--banner-audio', type=Path, help='Stereo WAV for the HOME Menu')
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
build = args.build.resolve()
port = json.loads((root/'updates.json').read_text())
major, minor, patch = map(int, port['version'].split('.'))
version = major << 10 | minor << 4 | patch
with tempfile.TemporaryDirectory(prefix='th07-banner-') as temporary:
    audio = args.banner_audio
    if audio is None:
        # Allow asset-free builds without a private soundtrack.
        audio = Path(temporary)/'silence.wav'
        with wave.open(str(audio), 'wb') as wav:
            wav.setparams((2, 2, 32000, 3200, 'NONE', 'not compressed'))
            wav.writeframes(bytes(12800))
    with wave.open(str(audio), 'rb') as wav:
        if wav.getnchannels() != 2 or wav.getsampwidth() != 2 or not 0 < wav.getnframes() <= 3 * wav.getframerate():
            raise ValueError('Expected up to three seconds of stereo PCM16 banner audio.')
    subprocess.run([args.bannertool, 'makebanner', '-i', str(root/'packaging/banner.png'),
                    '-a', str(audio), '-o', str(build/'th07.bnr')], check=True)
converter = build/'converter'
spec = root/'packaging/th07.rsf'
if (converter/'converter.bin').is_file():
    if set(converter.iterdir()) != {converter/'converter.bin'}:
        raise ValueError('Only converter.bin may be included in the converter RomFS')
    # makerom builds the CIA's IVFC hash levels from the directory.
    settings = spec.read_text(encoding='utf8')
    spec = build/'converter.rsf'
    spec.write_text(settings + '\nRomFs:\n  RootPath: "' + converter.as_posix() + '"\n', encoding='utf8')
subprocess.run([args.makerom, '-f', 'cia', '-o', str(build/'th07.cia'), '-rsf', str(spec),
                '-target', 't', '-elf', str(build/'th07.elf'), '-icon', str(build/'th07.smdh'),
                '-banner', str(build/'th07.bnr'), '-ver', str(version)], check=True)
with (build/'th07.cia').open('rb') as cia:
    header, _, _, certificates, ticket, tmd_size = struct.unpack('<IHHIII', cia.read(20))
    tmd = sum((size + 63) & ~63 for size in (header, certificates, ticket))
    cia.seek(tmd + 0x18c)
    title = int.from_bytes(cia.read(8), 'big')
    cia.seek(tmd + 0x1dc)
    if title != int(port['title'], 0) or int.from_bytes(cia.read(2), 'big') != version:
        raise ValueError('Unexpected CIA title or version. Use makerom v0.18.4.')

    # The app:4 preset overrides the service list in the RSF. Check both
    # the program and its access descriptor in the finished CIA.
    content = tmd + ((tmd_size + 63) & ~63)
    cia.seek(content + 0x100)
    if cia.read(4) != b'NCCH':
        raise ValueError('Missing NCCH header')
    for offset in (0x250, 0x650):
        cia.seek(content + 0x200 + offset)
        services = {cia.read(8).rstrip(b'\0') for _ in range(34)}
        missing = {b'ac:u', b'soc:U', b'ps:ps', b'am:net'} - services
        if missing:
            raise ValueError(f'Missing updater services: {sorted(missing)}')
print(build/'th07.cia')
