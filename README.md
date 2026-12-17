# Touhou 7 for the 3DS

<img src="tools/icon/icon.png" width="48" height="48" alt="Touhou 7 icon" />

Touhou 7 for the 3DS is a port of **Touhou Youyoumu ~ Perfect Cherry Blossom** for Old and New Nintendo 3DS and 2DS systems. It builds on [some100/th07](https://github.com/some100/th07).

## Features

- Start Custom Practice at a stage section, boss attack, spell card or specific frame.
- Play in the original 4:3 layout or choose one of two layouts with a larger playfield on the top screen.
- Choose the original or new player sprites.
- Remap controls and set shooting and focus to toggle on a button press.
- Use the Point of Collection at any power level or only at full power.
- Show circular boss health bars, a focus hitbox indicator, rank and frame rate.
- Play in Japanese or English, including dialogue, endings, spell names and Music Room commentary.

See [new features and settings](docs/features.md).

## Screenshots

<p align="center">
  <img src="docs/screenshots/title.png" width="260" alt="Perfect Cherry Blossom title screen" />
  <img src="docs/screenshots/stage-1.png" width="260" alt="Reimu facing Cirno in Stage 1 on Normal difficulty" />
  <img src="docs/screenshots/stage-4.png" width="260" alt="Stage 4 on Normal difficulty with the bottom-screen HUD" />
</p>

<p align="center">
  <img src="docs/screenshots/original-8x.png" width="260" alt="Stage 1 in Original mode with the 4:3 playfield and HUD" />
</p>

Screenshots taken in Azahar at 3× internal resolution for the first row and 8× for Original mode.

## Requirements

- A homebrew-enabled 3DS or 2DS.
- The original Japanese **Perfect Cherry Blossom 1.00b** with unmodified `th07.dat` and `thbgm.dat` files.
- A Windows PC to run the asset converter.
- DSP firmware dumped on your console for audio. See [3DS Hacks Guide](https://3ds.hacks.guide/finalizing-setup.html).

## Installation

1. Download `TH07-Asset-Converter.exe` and either `th07.3dsx` or `th07.cia` from the [latest release](https://github.com/ItsPoofy/th07-3ds/releases/latest). Put the converter in a writable folder on your PC, separate from the game folder.
2. Run it and select the folder containing `th07.dat` and `thbgm.dat`.
3. Wait for **Assets ready**. The converter creates an `assets` folder beside the executable.
4. Copy that folder to `/3ds/th07/assets/` on your SD card. You can also transfer files wirelessly with [FTPD](https://github.com/mtheall/ftpd).

Choose how to launch the game.

- **Homebrew Launcher:** Copy `th07.3dsx` to `/3ds/th07/`.
- **HOME Menu:** Install `th07.cia` with FBI from your SD card, or choose **Remote Install > Scan QR Code** in FBI and scan the code below.

[![Download the latest CIA with FBI](docs/download-cia-qr.png)](https://github.com/ItsPoofy/th07-3ds/releases/latest/download/th07.cia)

To play in English, go to **Option > Content > Language**, select **English**, and return to the title screen.

## Updates

Open **Option > Check for Updates** and press A to install. The updater downloads the `.bin` files and `bunbunmaru.txt` automatically. If a download stops, check again to resume it.

## Controls

| Input | Default action |
| --- | --- |
| D-pad / Circle Pad | Move |
| A | Shoot / confirm |
| B | Bomb / back |
| L | Focus |
| X | Skip dialogue |
| START | Pause |

Change bindings in **Option > Controls > Key Config**.

## Reporting bugs

Report problems in [Issues](https://github.com/ItsPoofy/th07-3ds/issues). Include your console model or emulator version, the build you used, and the steps to reproduce the problem. For crashes, attach `/3ds/th07/startup.txt` and a Luma crash dump if available.

## Building from source

Touhou 7 uses [Prismriver](https://github.com/ItsPoofy/Prismriver), the 3DS game engine shared with Touhou 6, for bullet updates, stage rendering, menus and HUDs.

See the [build instructions](docs/build.md) for the 3DSX.

## Credits

- ZUN / Team Shanghai Alice (original game)
- [some100/th07](https://github.com/some100/th07) (Touhou 7 decompilation and portable engine)
- ItsPoofy (3DS port)
- [thprac](https://github.com/touhouworldcup/thprac) (Custom Practice reference)
- [Touhou Patch Center](https://www.thpatch.net/wiki/Th07/Images/en) (English translation and artwork)
- [GensokyoClub/th06](https://github.com/GensokyoClub/th06) and [GensokyoClub/th08](https://github.com/GensokyoClub/th08) (shared engine references and LZSS decompression)
- EstexNT ([MSVC port of the var_order pragma](https://gist.github.com/EstexNT/e98a1384b906a3eedaaa3eeb7e58cd9d))
