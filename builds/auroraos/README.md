# AuroraOS native build

The AuroraOS backend is a native EasyRPG Player target. It uses the official
AuroraOS app runtime (AURC container), the ARM946E-S toolchain, native screen
and input APIs, Aurora filesystem calls, and the PCM sound service.

## Automated build

The repository includes an Actions workflow for this target. It prepares the
ARM946E-S static dependencies, builds liblcf from its current upstream `master` branch (needed for the Maniac save fields used by this Player revision),
compiles the C++17 Player, and packages `EasyRPG.bin` as an AuroraOS
C-SDK app. A successful workflow publishes the app as an artifact.

For a manual build, use a devkitPro devkitARM environment and the AuroraOS
source checkout (for `sdk/aurcc.py` and its runtime). The dependency helper
builds static zlib, libpng, fmt and pixman for ARM946E-S; do not substitute the
normal 3DS ARMv6K portlibs.

```sh
export AURORA_SDK=/path/to/AuroraOS/sdk
export AURORA_PORTLIBS="$PWD/builds/auroraos/portlibs"
export PKG_CONFIG_PATH="$AURORA_PORTLIBS/lib/pkgconfig:$AURORA_PORTLIBS/share/pkgconfig"

bash ./builds/auroraos/build_portlibs.sh

cmake -S . -B build-auroraos -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=builds/auroraos/arm946e-s-toolchain.cmake \
  -DPLAYER_TARGET_PLATFORM=AuroraOS \
  -DAURORA_SDK="$AURORA_SDK" \
  -DAURORA_PORTLIBS="$AURORA_PORTLIBS" \
  -DPLAYER_WITH_FREETYPE=OFF \
  -DPLAYER_WITH_LHASA=OFF \
  -DPLAYER_WITH_NLOHMANN_JSON=OFF \
  -DPLAYER_ENABLE_TESTS=OFF \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" \
  -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"

cmake --build build-auroraos --target easyrpg-player-bin
```

The output is `build-auroraos/easyrpg-player.bin`. Copy it to
`SD:/Aurora/Apps/C/`; AuroraOS creates the app data directory `SD:/Aurora/Apps/C/EasyRPG/` on first launch.
Place each complete RPG Maker 2000/2003 game folder directly inside `SD:/Aurora/Apps/C/EasyRPG/`. Each game folder should contain `RPG_RT.ldb` and `RPG_RT.lmt`; the in-app browser lists those folders.

## Current target profile and limitations

- The first liblcf build disables ICU to keep the memory footprint manageable.
  It consequently supports Windows-1252 text only. Japanese and other legacy
  encodings still require a compact conversion solution.
- liblcf XML support, FreeType/HarfBuzz, LZH archives and nlohmann JSON are
  disabled in this profile. Standard binary RPG Maker 2000/2003 game data is
  the intended input.
- Display layout and bottom-screen behavior are being held unchanged while the related OFF port work is completed.
- Audio is decoded in bounded chunks into mono PCM WAV files and loaded into
  Aurora's separate 10 MB sound pool. Tracks/effects are limited to an 8 MB
  budget. The SDK does not provide streaming callbacks, a true pause/seek API,
  stereo balance or mid-track pitch changes.
- This profile is a compilation target; a packaged binary must still pass the
  Actions build and then be tested on an Old 3DS before it can be described as
  a working release.
