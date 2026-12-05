#!/usr/bin/env bash
# Build the small static library set used by the AuroraOS ARM946E-S target.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TOOLCHAIN="$ROOT/builds/auroraos/arm946e-s-toolchain.cmake"
DEPS_SRC="$ROOT/builds/auroraos/.deps-src"
DEPS_BUILD="$ROOT/builds/auroraos/.deps-build"
PREFIX="${AURORA_PORTLIBS:-$ROOT/builds/auroraos/portlibs}"
JOBS="${JOBS:-2}"

: "${DEVKITPRO:?DEVKITPRO must be set by the devkitPro environment}"
DEVKITARM="${DEVKITARM:-$DEVKITPRO/devkitARM}"
export DEVKITARM
export PATH="$DEVKITARM/bin:$DEVKITPRO/tools/bin:$PATH"
export AURORA_PORTLIBS="$PREFIX"
export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig:$PREFIX/share/pkgconfig"
export PKG_CONFIG_LIBDIR="$PKG_CONFIG_PATH"

for tool in arm-none-eabi-gcc arm-none-eabi-g++ arm-none-eabi-ar cmake ninja meson pkg-config; do
  command -v "$tool" >/dev/null 2>&1 || {
    echo "Required build tool not found: $tool" >&2
    exit 2
  }
done

mkdir -p "$DEPS_SRC" "$DEPS_BUILD" "$PREFIX"

fetch_tarball() {
  local name="$1" url="$2" folder="$3"
  if [[ ! -f "$folder/CMakeLists.txt" && ! -f "$folder/meson.build" ]]; then
    local archive="$DEPS_SRC/$name.tar.gz"
    mkdir -p "$folder"
    echo "Downloading $name..."
    curl --fail --location --retry 3 "$url" -o "$archive"
    tar -xzf "$archive" --strip-components=1 -C "$folder"
  fi
}

cmake_install() {
  local name="$1" source="$2"; shift 2
  local build="$DEPS_BUILD/$name"
  cmake -S "$source" -B "$build" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
    -DAURORA_PORTLIBS="$PREFIX" \
    -DCMAKE_PREFIX_PATH="$PREFIX" \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DBUILD_SHARED_LIBS=OFF \
    -DCMAKE_POSITION_INDEPENDENT_CODE=OFF \
    "$@"
  cmake --build "$build" --parallel "$JOBS"
  cmake --install "$build"
}

fetch_tarball zlib-v1.3.1 \
  https://github.com/madler/zlib/archive/refs/tags/v1.3.1.tar.gz \
  "$DEPS_SRC/zlib"
cmake_install zlib "$DEPS_SRC/zlib" \
  -DZLIB_BUILD_EXAMPLES=OFF \
  -DZLIB_BUILD_TESTING=OFF

# zlib 1.3.1's CMake install target is named libzlib.a, while downstream
# consumers (including libpng and CMake's FindZLIB) expect libz.a.
if [[ -f "$PREFIX/lib/libzlib.a" && ! -e "$PREFIX/lib/libz.a" ]]; then
  ln -s libzlib.a "$PREFIX/lib/libz.a"
fi

fetch_tarball fmt-10.2.1 \
  https://github.com/fmtlib/fmt/archive/refs/tags/10.2.1.tar.gz \
  "$DEPS_SRC/fmt"
cmake_install fmt "$DEPS_SRC/fmt" \
  -DFMT_DOC=OFF -DFMT_TEST=OFF -DFMT_INSTALL=ON

fetch_tarball libpng-1.6.47 \
  https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.47.tar.gz \
  "$DEPS_SRC/libpng"
cmake_install libpng "$DEPS_SRC/libpng" \
  -DPNG_SHARED=OFF -DPNG_STATIC=ON \
  -DPNG_TESTS=OFF -DPNG_TOOLS=OFF \
  -DZLIB_ROOT="$PREFIX" \
  -DZLIB_INCLUDE_DIR="$PREFIX/include" \
  -DZLIB_LIBRARY="$PREFIX/lib/libz.a"

fetch_tarball pixman-0.44.2 \
  https://github.com/X11Libre/mirror.fdo.pixman/archive/refs/tags/pixman-0.44.2.tar.gz \
  "$DEPS_SRC/pixman"

# In Pixman 0.44.2 this helper's local values were declared as int even
# though the called function accepts int32_t*. On ARM EABI, int32_t is long
# int (still 32-bit), so GCC correctly diagnoses the pointer types as
# incompatible. Keep the locals identical to the API types.
PIXMAN_INLINES="$DEPS_SRC/pixman/pixman/pixman-inlines.h"
sed -i \
  -e 's/int width1 = \*width, left_pad1, right_pad1;/int32_t width1 = *width, left_pad1, right_pad1;/' \
  -e 's/int width2 = \*width, left_pad2, right_pad2;/int32_t width2 = *width, left_pad2, right_pad2;/' \
  "$PIXMAN_INLINES"

# Pixman also uses its repeat helper with ordinary integer pixel coordinates
# and with 16.16 fixed-point coordinates. ARM EABI's int32_t is long int,
# unlike int, so keep both correctly typed overload-equivalents in C.
python3 - "$PIXMAN_INLINES" <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
source = path.read_text()
signature = """static force_inline pixman_bool_t
repeat (pixman_repeat_t repeat, int *c, int size)
{
    if (repeat == PIXMAN_REPEAT_NONE)
    {
	if (*c < 0 || *c >= size)
	    return FALSE;
    }
    else if (repeat == PIXMAN_REPEAT_NORMAL)
    {
	while (*c >= size)
	    *c -= size;
	while (*c < 0)
	    *c += size;
    }
    else if (repeat == PIXMAN_REPEAT_PAD)
    {
	*c = CLIP (*c, 0, size - 1);
    }
    else /* REFLECT */
    {
	*c = MOD (*c, size * 2);
	if (*c >= size)
	    *c = size * 2 - *c - 1;
    }
    return TRUE;
}"""
fixed = signature.replace(
    "repeat (pixman_repeat_t repeat, int *c, int size)",
    "repeat_fixed (pixman_repeat_t repeat, pixman_fixed_t *c, pixman_fixed_t size)"
)
if "repeat_fixed (pixman_repeat_t repeat" not in source:
    if signature not in source:
        raise SystemExit("Pixman repeat helper source did not match expected 0.44.2 code")
    source = source.replace(signature, signature + "\n\n" + fixed, 1)
source = source.replace(
    "repeat (PIXMAN_REPEAT_NORMAL, &vx,",
    "repeat_fixed (PIXMAN_REPEAT_NORMAL, &vx,"
)
source = source.replace(
    "repeat (PIXMAN_REPEAT_NORMAL, &vy,",
    "repeat_fixed (PIXMAN_REPEAT_NORMAL, &vy,"
)
if "repeat_fixed (PIXMAN_REPEAT_NORMAL, &vx," not in source:
    raise SystemExit("Pixman fixed-point vx calls were not patched")
if "repeat_fixed (PIXMAN_REPEAT_NORMAL, &vy," not in source:
    raise SystemExit("Pixman fixed-point vy calls were not patched")
path.write_text(source)
PY

grep -q 'int32_t width1 = \*width' "$PIXMAN_INLINES"
grep -q 'int32_t width2 = \*width' "$PIXMAN_INLINES"
grep -q 'repeat_fixed (pixman_repeat_t repeat, pixman_fixed_t \*c, pixman_fixed_t size)' "$PIXMAN_INLINES"

CROSS_FILE="$DEPS_BUILD/auroraos-meson-cross.ini"
cat > "$CROSS_FILE" <<EOF
[binaries]
c = '$DEVKITARM/bin/arm-none-eabi-gcc'
ar = '$DEVKITARM/bin/arm-none-eabi-ar'
strip = '$DEVKITARM/bin/arm-none-eabi-strip'
pkg-config = '$(command -v pkg-config)'

[host_machine]
system = 'auroraos'
cpu_family = 'arm'
cpu = 'arm946e-s'
endian = 'little'

[properties]
needs_exe_wrapper = true
pkg_config_libdir = ['$PREFIX/lib/pkgconfig', '$PREFIX/share/pkgconfig']

[built-in options]
c_args = ['-mcpu=arm946e-s', '-march=armv5te', '-marm', '-mthumb-interwork', '-mno-unaligned-access', '-ffunction-sections', '-fdata-sections', '-DPIXMAN_NO_TLS']
c_link_args = ['-mcpu=arm946e-s', '-march=armv5te', '-marm', '-mthumb-interwork']
default_library = 'static'
EOF

meson setup "$DEPS_BUILD/pixman" "$DEPS_SRC/pixman" \
  --cross-file "$CROSS_FILE" \
  --prefix "$PREFIX" --libdir lib --buildtype release \
  -Darm-simd=disabled -Dneon=disabled -Dtests=disabled \
  -Ddemos=disabled -Dgtk=disabled -Dopenmp=disabled \
  -Dlibpng=disabled -Dgnuplot=false
meson compile -C "$DEPS_BUILD/pixman" -j "$JOBS"
meson install -C "$DEPS_BUILD/pixman"

test -f "$PREFIX/lib/libz.a" || {
  echo "zlib static library missing from $PREFIX/lib" >&2; exit 3;
}
test -f "$PREFIX/lib/libfmt.a" || {
  echo "fmt static library missing from $PREFIX/lib" >&2; exit 3;
}
test -f "$PREFIX/lib/pkgconfig/pixman-1.pc" || {
  echo "pixman-1.pc missing from $PREFIX/lib/pkgconfig" >&2; exit 3;
}
compgen -G "$PREFIX/lib/libpng*.a" >/dev/null || {
  echo "libpng static library missing from $PREFIX/lib" >&2; exit 3;
}

echo
echo "AuroraOS port libraries prepared in: $PREFIX"
echo "  zlib, libpng, fmt, pixman"
