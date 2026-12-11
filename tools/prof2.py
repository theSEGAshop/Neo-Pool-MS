import sys,re,bisect
# prof2.py profile.txt file.cdb file.map [N]  - per-function (statics too) and per-C-line hot spots
prof=[(int(a,16),int(c)) for a,c in (l.split() for l in open(sys.argv[1]))]
fn=[];cl=[]
for l in open(sys.argv[2]):
    m=re.match(r'L:(F|G\$)(\S+?)\$0\$0:([0-9A-F]+)',l)
    if m: fn.append((int(m.group(3),16),m.group(2)))
    m=re.match(r'L:C\$(\S+?)\$(\d+)\$\S*:([0-9A-F]+)',l)
    if m: cl.append((int(m.group(3),16),m.group(1)+':'+m.group(2)))
for l in open(sys.argv[3]):
    m=re.match(r'\s+([0-9A-F]{8})\s+(_\S+|__\S+)\s',l)
    if m and int(m.group(1),16)<0xC000: fn.append((int(m.group(1),16),m.group(2)))
fn.sort(); cl.sort()
fk=[a for a,_ in fn]; ck=[a for a,_ in cl]
tf={};tl={};T=sum(c for _,c in prof)
for a,c in prof:
    i=bisect.bisect_right(fk,a)-1; n=fn[i][1] if i>=0 else '?'; tf[n]=tf.get(n,0)+c
    j=bisect.bisect_right(ck,a)-1; m=cl[j][1] if j>=0 else '?'; tl[m]=tl.get(m,0)+c
N=int(sys.argv[4]) if len(sys.argv)>4 else 20
for n,c in sorted(tf.items(),key=lambda x:-x[1])[:N]: print('%6.2f%% %s'%(100*c/T,n))
print('-- lines')
for n,c in sorted(tl.items(),key=lambda x:-x[1])[:N]: print('%6.2f%% %s'%(100*c/T,n))
