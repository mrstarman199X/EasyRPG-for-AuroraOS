# AuroraOS build target

This target uses EasyRPG Player's existing C++17 engine with an AuroraOS
native UI, input, filesystem, clock and PCM audio backend. It does **not**
link Citro2D, Horizon services, SDL or the 3DS homebrew runtime.

## Toolchain and libraries

The AuroraOS SDK is the C runtime and app-container provider. Set
`AURORA_SDK` to the SDK directory containing `aurcc.py` and `include/`,
and install devkitARM so both `arm-none-eabi-gcc` and
`arm-none-eabi-g++` are on PATH.

EasyRPG also needs target-built static libraries. Set `AURORA_PORTLIBS` to a
prefix containing ARM946E-S / ARMv5TE builds of:

- liblcf
- Pixman
- libpng and zlib
- fmt

Do not point this at the usual 3DS ARMv6K portlibs: those binaries target a
different CPU architecture. Optional font, archive and compressed-audio
libraries should remain disabled until separately built for ARM946E-S.

The app uses the SDK's own startup/runtime objects and app linker script.
`prepare_runtime.py` compiles those objects using the exact SDK build module;
the C++ engine is linked with devkitARM's C++ runtime and then
`package_app.py` wraps the ELF payload in an AURC container.

## Configure

From the repository root:

```sh
cmake -S . -B build-auroraos -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=builds/auroraos/arm946e-s-toolchain.cmake \
  -DPLAYER_TARGET_PLATFORM=AuroraOS \
  -DAURORA_SDK=/path/to/AuroraOS/sdk \
  -DAURORA_PORTLIBS=/path/to/arm946e-s-prefix \
  -DPLAYER_WITH_FREETYPE=OFF \
  -DPLAYER_WITH_LHASA=OFF \
  -DPLAYER_WITH_NLOHMANN_JSON=OFF \
  -DPLAYER_ENABLE_TESTS=OFF

cmake --build build-auroraos --target easyrpg-player-bin
```

The output is `build-auroraos/easyrpg-player.bin`. Copy it to
`SD:/Aurora/Apps/C/`. The app's private data folder is created by AuroraOS;
put a game containing `RPG_RT.ldb` and `RPG_RT.lmt` in that folder.

## Current platform limits

- The top screen shows the complete game frame; the bottom screen shows an
  enlarged view of the lower half, where RPG Maker message and battle windows
  commonly appear.
- Audio is decoded to mono 22.05 kHz PCM WAV before passing to AuroraOS.
  Tracks/effects must fit the SDK's shared 10 MB sound pool. The SDK has no
  streaming callback, true pause/seek, stereo balance, or mid-track pitch API.
- This is a build path, not a claim that a target binary has been produced or
  tested on hardware yet.
