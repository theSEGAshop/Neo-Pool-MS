#!/bin/sh
# build_wasm.sh - the browser emulator with plain clang (wasm32-wasi + wasi-libc; no Emscripten needed):
#   sh emu/build_wasm.sh [gpgx-dir]  ->  emu/out/nps_emu.wasm  (nps_emu.js, the page's loader, is in web/)
# Ubuntu: apt install clang lld wasi-libc libclang-rt-18-dev-wasm32
set -e
GPGX_COMMIT=2499cd3e3d1d8b7d0130d8b2825adb4cc608b2c0
HERE=$(cd "$(dirname "$0")" && pwd)
G=${1:-$HERE/gpgx}
if [ ! -d "$G/core" ]; then
    git clone https://github.com/ekeeke/Genesis-Plus-GX.git "$G"
    git -C "$G" checkout -q $GPGX_COMMIT
fi
if ! grep -q SYSTEM_NPLINK "$G/core/input_hw/input.h"; then
    git -C "$G" apply --ignore-whitespace "$HERE/gpgx_link.patch"
fi
OUT=$HERE/out; OBJ=$OUT/wobj
mkdir -p "$OUT" "$OBJ"
Z=$G/core/cd_hw/libchdr/deps/zlib-1.3.1
INC="-I$HERE/wasi_stub -I$HERE -I$G/core -I$G/core/z80 -I$G/core/m68k -I$G/core/sound -I$G/core/sound/minimp3 -I$G/core/input_hw \
     -I$G/core/cart_hw -I$G/core/cart_hw/svp -I$G/core/cd_hw -I$G/core/ntsc -I$Z"
DEF="-DLSB_FIRST -DUSE_32BPP_RENDERING -DMAXROMSIZE=4194304 -D_WASI_EMULATED_SIGNAL"
CC="clang --target=wasm32-wasi -O2 -std=gnu11 -w -fvisibility=hidden"
SRC=""
for f in $(cat "$HERE/core_sources.txt"); do SRC="$SRC $G/$f"; done
for f in adler32 crc32 inflate inftrees inffast zutil uncompr compress deflate trees; do SRC="$SRC $Z/$f.c"; done
SRC="$SRC $HERE/emu_sms.c $HERE/smsadapter.c $HERE/../adapter/npsm.c $HERE/../adapter/bridge.c $HERE/../adapter/chan.c $HERE/../adapter/link/link.c"
OBJS=""
for f in $SRC; do
    o=$OBJ/$(echo "$f" | md5sum | cut -c1-8)_$(basename "$f" .c).o
    [ -f "$o" ] && [ "$o" -nt "$f" ] || $CC $DEF $INC -c "$f" -o "$o"
    OBJS="$OBJS $o"
done
EXP=""
for f in emu_load emu_frame emu_reset emu_video emu_width emu_height emu_audio emu_ram emu_room emu_link_status \
         emu_inbox emu_inbox_from emu_in_box emu_link_debug malloc free; do EXP="$EXP -Wl,--export=$f"; done
clang --target=wasm32-wasi -O2 -nostartfiles -Wl,--no-entry -Wl,--allow-undefined -Wl,--growable-table \
    -Wl,--initial-memory=33554432 -Wl,--max-memory=268435456 $EXP -Wl,--export=__wasm_call_ctors \
    $OBJS -lwasi-emulated-signal -o "$OUT/nps_emu.wasm"
ls -la "$OUT/nps_emu.wasm"
