#!/usr/bin/env python3
# prof3.py profile.txt obj/nps.map [N [obj/nps.cdb]] - per-function time from smsrun -prof (slot-1 addresses carry their bank)
import sys, re, bisect, collections
syms = []
for l in open(sys.argv[2]):
    m = re.match(r'\s+([0-9A-F]{8})\s+(_\S+)\s', l)
    if m: syms.append((int(m.group(1), 16), m.group(2)))
if len(sys.argv) > 4:
    for l in open(sys.argv[4]):
        m = re.match(r'L:(?:F|G\$)(\S+?)\$(\S+?)\$0\$0:([0-9A-F]+)$', l.strip())
        if m: syms.append((int(m.group(3), 16), m.group(1) + '.' + m.group(2)))
syms.sort(); keys = [a for a, _ in syms]
tot = collections.Counter(); allc = 0
for l in open(sys.argv[1]):
    a, c = l.split(); a = int(a, 16); c = int(c); allc += c
    i = bisect.bisect_right(keys, a) - 1
    tot[syms[i][1] if i >= 0 else '?'] += c
for n, c in tot.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 30):
    print('%6.2f%% %s' % (100.0 * c / allc, n))
