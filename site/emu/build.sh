#!/bin/sh
# build.sh - builds the browser's Master System emulator (Genesis Plus GX + the Neo-Pool adapter in port 2).
#
#   sh emu/build.sh web    [gpgx-dir]   -> emu/out/nps_emu.js + nps_emu.wasm  (needs emcc)
#   sh emu/build.sh native [gpgx-dir]   -> emu/out/nps_emu.so (for tests/emu_sms_test.c; needs gcc, zlib)
#
# gpgx-dir: a Genesis Plus GX checkout; without one it is cloned at the commit below and patched
# (gpgx_link.patch: port B's handlers, here the Master System adapter). Run from the repository's top folder.
set -e
GPGX_COMMIT=2499cd3e3d1d8b7d0130d8b2825adb4cc608b2c0
MODE=${1:-web}
HERE=$(cd "$(dirname "$0")" && pwd)
G=${2:-$HERE/gpgx}
if [ ! -d "$G/core" ]; then
    git clone https://github.com/ekeeke/Genesis-Plus-GX.git "$G"
    git -C "$G" checkout -q $GPGX_COMMIT
fi
if ! grep -q SYSTEM_NPLINK "$G/core/input_hw/input.h"; then
    git -C "$G" apply --ignore-whitespace "$HERE/gpgx_link.patch"
fi
OUT=$HERE/out
mkdir -p "$OUT"
INC="-I$HERE -I$G/core -I$G/core/z80 -I$G/core/m68k -I$G/core/sound -I$G/core/sound/minimp3 -I$G/core/input_hw \
     -I$G/core/cart_hw -I$G/core/cart_hw/svp -I$G/core/cd_hw -I$G/core/ntsc"
DEF="-DLSB_FIRST -DUSE_32BPP_RENDERING -DMAXROMSIZE=4194304"
SRC=""
for f in $(cat "$HERE/core_sources.txt"); do SRC="$SRC $G/$f"; done
SRC="$SRC $HERE/emu_sms.c $HERE/smsadapter.c $HERE/../adapter/npsm.c $HERE/../adapter/bridge.c $HERE/../adapter/chan.c $HERE/../adapter/link/link.c"

if [ "$MODE" = native ]; then
    gcc -O2 -fPIC -shared -std=gnu11 -w $DEF $INC $SRC -o "$OUT/nps_emu.so" -lz -lm
    echo "built $OUT/nps_emu.so"
    exit 0
fi

FUNCS='["_emu_load","_emu_frame","_emu_reset","_emu_video","_emu_width","_emu_height","_emu_audio","_emu_ram","_emu_room","_emu_link_status","_emu_inbox","_emu_inbox_from","_emu_in_box","_malloc","_free"]'
emcc -O3 -std=gnu11 -w $DEF $INC $SRC -o "$OUT/nps_emu.js" \
     -sUSE_ZLIB=1 -sMODULARIZE=1 -sEXPORT_NAME=NpsEmu -sALLOW_MEMORY_GROWTH=1 -sENVIRONMENT=web,node \
     -sEXPORTED_FUNCTIONS="$FUNCS" -sEXPORTED_RUNTIME_METHODS='["HEAPU8","HEAP16","stringToUTF8"]'
echo "built $OUT/nps_emu.js and nps_emu.wasm"
