import sys,re
# usage: prof.py profile.txt file.map [N]
prof=[l.split() for l in open(sys.argv[1])]
syms=[]
for l in open(sys.argv[2]):
    m=re.match(r'\s+([0-9A-F]{8})\s+(\S+)\s+(\S+)?',l)
    if m:
        a=int(m.group(1),16)
        if a<0xC000: syms.append((a,m.group(2)))
syms.sort()
import bisect
keys=[a for a,_ in syms]
tot={}
total=0
for a,c in prof:
    a=int(a,16); c=int(c); total+=c
    i=bisect.bisect_right(keys,a)-1
    n=syms[i][1] if i>=0 else '?'
    tot[n]=tot.get(n,0)+c
for n,c in sorted(tot.items(),key=lambda x:-x[1])[:int(sys.argv[3]) if len(sys.argv)>3 else 25]:
    print('%6.2f%% %s'%(100*c/total,n))
