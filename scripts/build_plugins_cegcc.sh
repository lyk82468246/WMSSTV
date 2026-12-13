#!/usr/bin/env sh
# build_plugins_cegcc.sh -- Build experimental ARMv7-A / VFPv3-D16 plugin via CeGCC
# Strictly enforces -mfloat-abi=softfp, -mfpu=vfpv3-d16 (d0-d15 only), and CE 5.00 subsystem.
set -eu

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT_DIR="$REPO_ROOT/build/out/ARMV4I/Release"
mkdir -p "$OUT_DIR"

PATH="/opt/cegcc/bin:/opt/mingw32ce/bin:$PATH"
export PATH

CC=""
for cand in arm-mingw32ce-gcc arm-wince-mingw32ce-gcc; do
    if command -v "$cand" >/dev/null 2>&1; then
        CC="$cand"
        break
    fi
done

if [ -z "$CC" ]; then
    echo "ERROR: CeGCC (arm-mingw32ce-gcc / arm-wince-mingw32ce-gcc) not found in PATH." >&2
    exit 2
fi

echo "Building wmsstv_dsp_armv6.dll using $CC ..."
"$CC" \
    -march=armv6 -mfloat-abi=soft -mno-unaligned-access -mword-relocations \
    -fno-math-errno -fno-zero-initialized-in-bss -fno-common -fno-builtin \
    -O3 -Wall -Wextra -DNDEBUG -D_WIN32_WCE=0x500 -DUNDER_CE \
    -I"$REPO_ROOT/src" \
    -shared -nostdlib -Wl,--entry=DllMain \
    -Wl,-T,"$REPO_ROOT/plugins/dsp_armv7/wince_dll.ld" \
    "$REPO_ROOT/plugins/dsp_armv6/dsp_armv6.c" \
    "$REPO_ROOT/plugins/dsp_armv6/dsp_armv6.def" \
    -o "$OUT_DIR/wmsstv_dsp_armv6.dll" \
    -lgcc -Wl,--subsystem,wince:5.00 -Wl,--strip-all

python3 "$REPO_ROOT/scripts/fix_cegcc_pe.py" "$OUT_DIR/wmsstv_dsp_armv6.dll"
echo "Built: $OUT_DIR/wmsstv_dsp_armv6.dll"

echo "Building wmsstv_dsp_armv7.dll using $CC ..."
"$CC" \
    -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -mno-unaligned-access -mword-relocations \
    -fno-math-errno -fno-zero-initialized-in-bss -fno-common -fno-builtin \
    -O3 -Wall -Wextra -DNDEBUG -D_WIN32_WCE=0x500 -DUNDER_CE \
    -I"$REPO_ROOT/src" \
    -shared -nostdlib -Wl,--entry=DllMain \
    -Wl,-T,"$REPO_ROOT/plugins/dsp_armv7/wince_dll.ld" \
    "$REPO_ROOT/plugins/dsp_armv7/dsp_armv7.c" \
    "$REPO_ROOT/plugins/dsp_armv7/dsp_armv7.def" \
    -o "$OUT_DIR/wmsstv_dsp_armv7.dll" \
    -lgcc -Wl,--subsystem,wince:5.00 -Wl,--strip-all

python3 "$REPO_ROOT/scripts/fix_cegcc_pe.py" "$OUT_DIR/wmsstv_dsp_armv7.dll"
echo "Built: $OUT_DIR/wmsstv_dsp_armv7.dll"
