#!/bin/sh
set -e
# rebuild physics + benchmark ROM, run it, print per shot results
B=/home/claude/nps/build; cd /home/claude/nps/test
gcc -O2 -I../core -o mod_bench ref_bench.c ../core/physics.c && ./mod_bench > /tmp/ref.txt; cat /tmp/ref.txt
sdcc -mz80 -c --debug --max-allocs-per-node 2000 -I../core ../core/physics.c -o physics.rel 2>/dev/null
sdasz80 -o z80math.rel ../core/z80math.s; sdcc -mz80 -c --max-allocs-per-node 2000 -I../core ../core/fxlib.c -o fxlib.rel 2>/dev/null; sdasz80 -o z80phys.rel ../core/z80phys.s; sdcc --debug -o bench.ihx -mz80 --no-std-crt0 --data-loc 0xC000 $B/crt0_sms.rel sms_bench.rel physics.rel fxlib.rel z80math.rel z80phys.rel $B/SMSlib.lib && $B/makesms bench.ihx bench.sms >/dev/null
printf 'R 29999 D800 48\n' > /tmp/rb.txt
../tools/smsrun bench.sms 30000 /tmp/rb.txt -o /tmp/o | python3 -c "
import sys
l=sys.stdin.read().split(':')[1].split(); b=[int(x,16) for x in l]
w=[(b[i]|b[i+1]<<8|b[i+2]<<16|b[i+3]<<24) for i in range(0,len(b),4)]
ref=[l.split()[-1] for l in open('/tmp/ref.txt')]
for s in range(4): print('shot',s,'steps',w[s*3],'hash %08X'%w[s*3+1], 'OK' if '%08X'%w[s*3+1]==ref[s] else 'MISMATCH','f/step %.2f'%(w[s*3+2]/max(1,w[s*3])))"
