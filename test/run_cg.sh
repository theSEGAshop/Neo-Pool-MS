#!/bin/sh
# run_cg.sh MODE LEVEL NSHOT FRAMES - CPU v CPU on the Z80 vs the PC
set -e
B=/home/claude/nps/build; O=/home/claude/nps/obj; cd /home/claude/nps/test
M=$1; L=$2; N=$3; F=${4:-200000}
sdcc -mz80 -c -DMODE=$M -DLEVEL=$L -DNSHOT=$N -I$B -I../core cg_sms.c -o cg_sms.rel 2>/dev/null
sdcc -o cg.ihx -mz80 --no-std-crt0 --data-loc 0xC000 -Wl-b_BANK1=0x14000 -Wl-b_BANK2=0x24000 -Wl-b_BANK3=0x34000 -Wl-b_BANK4=0x44000 -Wl-b_BANK5=0x54000 -Wl-b_BANK6=0x64000 -Wl-b_BANK7=0x74000 -Wl-b_BANK8=0x84000 -Wl-b_BANK9=0x94000 \
  $B/crt0_sms.rel cg_sms.rel $O/fxlib.rel $O/z80math.rel $O/z80phys.rel $B/SMSlib.lib $O/physics.rel $O/rules.rel $O/aim.rel $O/cpu_1.rel $O/cpu_2.rel $O/cpu_3.rel $O/cpu_4.rel $O/modes_1.rel $O/modes_2.rel $O/modes_3.rel
$B/makesms cg.ihx cg.sms | grep -i "warn\|error\|used" || true
printf "R $((F-1)) D000 160\nR $((F-1)) D100 6\n" > /tmp/cg.txt
../tools/smsrun cg.sms $F /tmp/cg.txt -o /tmp/o > /tmp/cgz.txt
./cg_pc $M $L 0 $N > /tmp/cgp.txt
python3 - <<'PY'
z=open('/tmp/cgz.txt').read().split('\n')
b=[int(x,16) for x in z[0].split(':')[1].split()]
w=['%08X'%(b[i]|b[i+1]<<8|b[i+2]<<16|b[i+3]<<24) for i in range(0,len(b),4)]
t=[int(x,16) for x in z[1].split(':')[1].split()]
n=t[0]|t[1]<<8; n = n-65536 if n>32767 else n
done=(t[2]|t[3]<<8)==0xBEEF; fr=t[4]|t[5]<<8
p=open('/tmp/cgp.txt').read().split()
pn=int(p[1]); ph=p[2:]
ok=sum(1 for i in range(min(pn,max(n,0))) if w[i]==ph[i])
print('z80 shots',n,'done',done,'frames',fr,'(%.1f s/shot)'%(fr/60/max(n,1)),'| pc shots',pn,'| matching',ok)
PY
