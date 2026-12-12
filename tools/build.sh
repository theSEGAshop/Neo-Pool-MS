#!/bin/sh
# build.sh - builds Neo-Pool SMS (out/neopool_sms.sms). Needs SDCC 4.2+ and devkitSMS's SMSlib, crt0 and makesms
# in build/. Code banks (slot 1): 1 physics, 2 rules+aim, 3-6 cpu, 7-9 modes, 10 ui, 11 play, 12 net, 14 background balls, 15 aim guide;
# data banks (slot 2): 16 graphics, 17.. music.
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
O=$R/obj; B=$R/build
mkdir -p "$O" "$R/out"
if [ ! -f "$R/adapter/npsm_proto.h" ]; then        # the link protocol, shared with the adapter, lives in MD-Link
  echo "build.sh: adapter/ is missing. Copy the adapter's code in from MD-Link first:" >&2
  echo "  git clone --depth 1 https://github.com/theSEGAshop/MD-Link ../md-link && sh ../md-link/tools/install.sh adapter" >&2
  exit 1
fi
[ "$NOCORE" = 1 ] || "$R/tools/build_core.sh" "$O" > /dev/null
python3 "$R/tools/gen_gfx.py" "$R/res/unscii8.png" > /dev/null
python3 "$R/tools/gen_music.py" > /dev/null
CC="sdcc -mz80 -c $SDBG --max-allocs-per-node 2000 -I$R/core -I$R/gen -I$R/build -I$R/sms"
q() { tee "$O/.cc.log" | grep -v "EVELYN\|unreachable\|^$\|warning 85\|warning 110\|warning 126\|info 218\|^'" || true
     if grep -q " error " "$O/.cc.log"; then echo "build.sh: compile error" >&2; exit 1; fi; }
$CC "$R/sms/main.c" -o "$O/main.rel" 2>&1 | q
$CC "$R/sms/sound.c" -o "$O/sound.rel" 2>&1 | q
$CC "$R/sms/music.c" -o "$O/music.rel" 2>&1 | q
$CC --constseg BANK17 "$R/sms/music_data.c" -o "$O/music_data.rel" 2>&1 | q
$CC --codeseg BANK10 --constseg BANK10 "$R/sms/ui.c" -o "$O/ui.rel" 2>&1 | q
$CC $DBG --codeseg BANK11 --constseg BANK11 "$R/sms/play.c" -o "$O/play.rel" 2>&1 | q
$CC --codeseg BANK15 --constseg BANK15 "$R/sms/guide.c" -o "$O/guide.rel" 2>&1 | q
$CC --codeseg BANK14 --constseg BANK14 "$R/sms/bgballs.c" -o "$O/bgballs.rel" 2>&1 | q
$CC --codeseg BANK12 --constseg BANK12 "$R/sms/netglue.c" -o "$O/netglue.rel" 2>&1 | q
sdcc -mz80 -c --max-allocs-per-node 200 --codeseg BANK13 --constseg BANK13 -I$R/core "$R/core/net.c" -o "$O/net.rel" 2>&1 | q
$CC "$R/sms/net_sms.c" -o "$O/net_sms.rel" 2>&1 | q
sdasz80 -o "$O/smslink.rel" "$R/sms/smslink.s"
$CC --constseg BANK16 "$R/sms/gfx_data.c" -o "$O/gfx_data.rel" 2>&1 | q
EXTRA=${EXTRA_RELS:-}
L=""; for n in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do L="$L -Wl-b_BANK$n=0x$(printf %x $n)4000"; done
for n in 16 17 18 19 20 21 22 23; do L="$L -Wl-b_BANK$n=0x$(printf %x $n)8000"; done
sdcc -o "$O/nps.ihx" -mz80 $SDBG --no-std-crt0 --data-loc 0xC000 $L \
  "$B/crt0_sms.rel" "$O/main.rel" "$O/sound.rel" "$O/music.rel" "$O/fxlib.rel" "$O/z80math.rel" "$O/z80phys.rel" "$O/net_sms.rel" "$O/smslink.rel" $EXTRA "$B/SMSlib.lib" \
  "$O/physics.rel" "$O/rules.rel" "$O/aim.rel" "$O/cpu_1.rel" "$O/cpu_2.rel" "$O/cpu_3.rel" "$O/cpu_4.rel" \
  "$O/modes_1.rel" "$O/modes_2.rel" "$O/modes_3.rel" "$O/ui.rel" "$O/play.rel" "$O/bgballs.rel" "$O/guide.rel" "$O/netglue.rel" "$O/net.rel" "$O/gfx_data.rel" "$O/music_data.rel" 2>&1 | grep -v "No definition of area" || true
if grep -q "Undefined Global" "$O/nps.map"; then grep "Undefined Global" "$O/nps.map" >&2; exit 1; fi
"$B/makesms" "$O/nps.ihx" "$R/out/neopool_sms.sms" | grep -i "info\|warn\|err"
