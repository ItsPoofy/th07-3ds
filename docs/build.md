# Build from source

## Build the 3DSX

Install [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the `3ds-dev` group, the 3DS portlibs for FreeType, JPEG, PNG, bzip2, and zlib, CMake, Ninja, and Python 3. Install the Python build dependencies with `python -m pip install Pillow certifi`. CMake fetches Mbed TLS 3.6.8 and verifies its SHA-256. Set `BUNBUNMARU_TLS_ARCHIVE` to a local archive for offline builds. Set `DEVKITPRO` and `DEVKITARM` to your SDK directories.

Clone the repository with Prismriver, Bunbunmaru, SDL3, SDL3_image, and SDL3_ttf submodules.

```sh
git clone --recurse-submodules https://github.com/ItsPoofy/th07-3ds.git
cd th07-3ds
```

On Windows, run these commands from PowerShell at the repository root. The build directory sits outside the checkout.

```powershell
cmake -S . -B ../th07-build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/Windows3DS.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build ../th07-build
```

Copy `../th07-build/th07.3dsx` to the SD card and follow the [installation instructions](../README.md#installation).

## Package the CIA

Install [makerom v0.18.4](https://github.com/3DSGuy/Project_CTR/releases/tag/makerom-v0.18.4) and [bannertool](https://github.com/Epicpkmn11/bannertool/releases). After the standard build, run the following command.

```powershell
python tools/package_cia.py ../th07-build --makerom /path/to/makerom --bannertool /path/to/bannertool
```

The output is `../th07-build/th07.cia`. Its title ID is `000400000F707000`.

## Game assets

The standard build reads converted assets from `/3ds/th07/assets/`. The converter takes `th07.dat` and `thbgm.dat` from your PC installation.

For a local test build with embedded assets, configure a separate build directory and point `TH07_ASSET_DIR` at the folder created by the converter.

```powershell
cmake -S . -B ../th07-integrated -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/Windows3DS.cmake -DCMAKE_BUILD_TYPE=Release -DTH07_EMBED_ASSETS=ON "-DTH07_ASSET_DIR=C:/path/to/assets"
cmake --build ../th07-integrated
```

The resulting `th07-integrated.3dsx` contains game data. Keep it private.

## Converter resources

Install the 3DS JPEG, PNG and zlib portlibs. CMake fetches OpenDSP. For an offline build, set `FETCHCONTENT_SOURCE_DIR_OPENDSP` to the matching checkout.

Run the desktop converter on the original Japanese game files first. Use its freshly generated assets folder to build the conversion index, audio parameters and supplemental resources. From the repository root, run this command before compiling the game.

```sh
python external/Prismriver/cmake/converter_resources.py 7 tools ORIGINAL_GAME_DIRECTORY CONVERTED_ASSETS_DIRECTORY build/converter/converter.bin
```

Run the following command from the game repository to prepare the download and record its size and SHA-256 in `updates.json`. Rebuild the game after changing the download.

```sh
python external/Prismriver/cmake/package_converter.py build/converter
```

Upload `build/th07-converter.bin` to the same release as the CIA and 3DSX. Both builds verify the download before conversion.
