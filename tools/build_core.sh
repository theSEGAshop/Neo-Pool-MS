#!/bin/sh
# build_core.sh OUTDIR - compiles the pool core into banked .rel files (Master System, SDCC + devkitSMS)
#   bank 1 physics, bank 2 rules + aim, banks 3-6 cpu (split), banks 7-9 modes (split); fxlib + asm go in bank 0
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
O=${1:-$R/obj}
mkdir -p "$O"
CC="sdcc -mz80 -c --max-allocs-per-node 2000 -I$R/core -I$R/gen -I$R/build"
python3 "$R/tools/split_c.py" "$R/core/cpu.c" "$R/gen" 4 > /dev/null
python3 "$R/tools/split_c.py" "$R/core/modes.c" "$R/gen" 3 --keep tri_pos:rack --keep diamond_pos:rack --keep hex_pos:rack > /dev/null
bank() { $CC --codeseg BANK$1 --constseg BANK$1 "$2" -o "$O/$3.rel" 2>&1 | grep -v "EVELYN\|unreachable\|^$" | grep -i "error" && exit 1 || true; }
bank 1 "$R/core/physics.c" physics
bank 2 "$R/core/rules.c" rules
bank 2 "$R/core/aim.c" aim
bank 3 "$R/gen/cpu_1.c" cpu_1
bank 4 "$R/gen/cpu_2.c" cpu_2
bank 5 "$R/gen/cpu_3.c" cpu_3
bank 6 "$R/gen/cpu_4.c" cpu_4
bank 7 "$R/gen/modes_1.c" modes_1
bank 8 "$R/gen/modes_2.c" modes_2
bank 9 "$R/gen/modes_3.c" modes_3
$CC "$R/core/fxlib.c" -o "$O/fxlib.rel" 2>/dev/null
sdasz80 -o "$O/z80math.rel" "$R/core/z80math.s"
sdasz80 -o "$O/z80phys.rel" "$R/core/z80phys.s"
echo "core built in $O"
