#!/usr/bin/env python3
"""split_c.py - split a big C file into parts that each fit a 16 KB Master System code bank.

    split_c.py SRC.c OUTDIR NPARTS [--public NAME,NAME...] [--keep A:B ...]

Every top-level item of SRC.c is kept in order:
  - preprocessor lines, typedefs, prototypes  -> OUTDIR/<base>_split.h (shared by every part)
  - file-scope variables                       -> defined in part 1, extern in the header
  - static const data                          -> into the header as static const (each part gets its own copy,
                                                  in its own bank, since a part can only read its own bank)
  - functions                                  -> parts 1..N, in order, by source size
A function called from another part, or public (not static in SRC.c), is made BANKED (SDCC __banked: a call
through the bank-switching trampoline). Static functions become plain globals so the parts can see them.
A function whose address is taken stays in the same part as the function that takes it (--keep forces A with B).
"""
import re, sys, os

def tokens_top(src):
    """split source into top-level items: (kind, text). kind: pp, item"""
    items = []; i = 0; n = len(src); cur = []; depth = 0
    def flush(kind='item'):
        t = ''.join(cur).strip()
        if t: items.append((kind, t))
        cur.clear()
    line_start = True
    while i < n:
        c = src[i]
        if depth == 0 and line_start and c == '#':
            # preprocessor line (with continuations)
            flush()
            j = i
            while True:
                k = src.find('\n', j)
                if k < 0: k = n; break
                if src[k-1] == '\\': j = k + 1; continue
                break
            items.append(('pp', src[i:k])); i = k + 1; line_start = True; continue
        if src.startswith('/*', i):
            k = src.find('*/', i) + 2; cur.append(src[i:k]); i = k; continue
        if src.startswith('//', i):
            k = src.find('\n', i); k = n if k < 0 else k; cur.append(src[i:k]); i = k; continue
        if c in '"\'':
            j = i + 1
            while src[j] != c:
                j += 2 if src[j] == '\\' else 1
            cur.append(src[i:j+1]); i = j + 1; line_start = False; continue
        cur.append(c)
        if c == '{': depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                # end of a function body? (an initializer ends with ';' instead)
                t = strip_comments(''.join(cur))
                head = t[:t.find('{')]
                if '=' not in head and '(' in head:
                    flush()
        elif c == ';' and depth == 0:
            flush()
        if c == '\n': line_start = True
        elif not c.isspace(): line_start = False
        i += 1
    flush()
    return items

def strip_comments(t):
    t = re.sub(r'/\*.*?\*/', ' ', t, flags=re.S)
    return re.sub(r'//[^\n]*', ' ', t)

def func_name(t):
    s = strip_comments(t)
    head = s[:s.find('{')] if '{' in s else s
    m = re.search(r'(\w+)\s*\([^()]*(\([^()]*\)[^()]*)*\)\s*$', head.strip())
    return m.group(1) if m else None

def main():
    src_path, outdir, nparts = sys.argv[1], sys.argv[2], int(sys.argv[3])
    public_extra = set(); keep = []
    args = sys.argv[4:]
    for k, a in enumerate(args):
        if a == '--public': public_extra |= set(args[k+1].split(','))
        if a == '--keep': keep.append(tuple(args[k+1].split(':')))
    base = os.path.splitext(os.path.basename(src_path))[0]
    src = open(src_path).read()
    items = tokens_top(src)
    funcs = []        # (name, text, static)
    header = []       # header lines
    vardefs = []      # file-scope variable definitions (for part 1)
    order = []
    for kind, t in items:
        if kind == 'pp':
            header.append(t); continue
        s = strip_comments(t).strip()
        is_func = s.endswith('}') and '(' in s[:s.find('{')] and '=' not in s[:s.find('{')]
        if is_func:
            name = func_name(t)
            static = bool(re.match(r'(\s|/\*.*?\*/)*static\b', t, flags=re.S))
            funcs.append([name, t, static])
            order.append(('f', len(funcs) - 1))
            continue
        if re.match(r'static\s+const\b', s) or re.match(r'typedef\b|struct\b[^=]*\{|enum\b', s) or (s.endswith(');') and '=' not in s):
            header.append(t); continue
        # a file-scope variable
        if re.match(r'static\b', s):
            t2 = re.sub(r'^(\s*(/\*.*?\*/\s*)*)static\s+', r'\1', t, flags=re.S)
        else:
            t2 = t
        vardefs.append(t2)
        decl = strip_comments(t2).strip()
        decl = re.sub(r'\s*=.*;$', ';', decl, flags=re.S)
        header.append('extern ' + decl)
    # static names become globals: give them the file's name as a prefix, so two split files can't clash
    statics = [f[0] for f in funcs if f[2]]
    for v in vardefs:
        if False: pass
    svars = []
    for kind, t in items:
        s0 = strip_comments(t).strip() if kind != 'pp' else ''
        m = re.match(r'static\s+(?!const\b)[\w\s\*]*?\b(\w+)\s*(\[[^\]]*\])?\s*(=|;)', s0)
        if m and not s0.endswith('}'): svars.append(m.group(1))
    ren = {n: '%s_%s' % (base, n) for n in statics + svars}
    def rename(t):
        for a, b in ren.items():
            t = re.sub(r'(?<![\.>\w])%s\b' % re.escape(a), b, t)
        return t
    funcs = [[ren.get(f[0], f[0]), rename(f[1]), f[2]] for f in funcs]
    vardefs = [rename(v) for v in vardefs]
    header = [rename(t) for t in header]
    names = {f[0] for f in funcs}
    # parts by size
    total = sum(len(f[1]) for f in funcs)
    part = {}
    acc = 0
    for f in funcs:
        p = min(nparts - 1, int(acc * nparts / total))
        part[f[0]] = p
        acc += len(f[1])
    # address taken: keep with the user
    addr = set()
    for f in funcs:
        body = strip_comments(f[1])
        for nm in names:
            if nm == f[0]: continue
            for m in re.finditer(r'(?<![\.>\w])%s\b(?!\s*\()' % re.escape(nm), body):
                part[nm] = part[f[0]]; addr.add(nm)
    for a, b in keep: part[ren.get(a, a)] = part[ren.get(b, b)]
    # cross-part calls
    banked = set(f[0] for f in funcs if not f[2]) | public_extra
    far = set()      # address-taken functions also called from another part: those calls go through a wrapper
    for f in funcs:
        body = strip_comments(f[1])
        body = body[body.find('{'):]
        for m in re.finditer(r'\b(\w+)\s*\(', body):
            nm = m.group(1)
            if nm in names and part[nm] != part[f[0]]:
                if nm in addr: far.add(nm)
                else: banked.add(nm)
    banked -= addr
    for f in funcs:
        for nm in far:
            if part[nm] != part[f[0]]:
                f[1] = re.sub(r'(?<![\.>\w])%s(\s*\()' % re.escape(nm), nm + r'__far\1', f[1])
    os.makedirs(outdir, exist_ok=True)
    hname = '%s_split.h' % base
    with open(os.path.join(outdir, hname), 'w') as h:
        h.write('/* %s - generated by tools/split_c.py from %s: shared by its parts. Do not edit. */\n' % (hname, os.path.basename(src_path)))
        h.write('#ifndef %s_SPLIT_H\n#define %s_SPLIT_H\n' % (base.upper(), base.upper()))
        for t in header: h.write(t + '\n')
        h.write('\n/* every function of %s */\n' % os.path.basename(src_path))
        for f in funcs:
            s = strip_comments(f[1])
            proto = s[:s.find('{')].strip()
            proto = re.sub(r'^static\s+', '', proto)
            proto = re.sub(r'^inline\s+', '', proto)
            proto = re.sub(r'__attribute__\s*\(\(.*?\)\)\s*', '', proto)
            h.write(proto + (' BANKED' if f[0] in banked else '') + ';\n')
        for nm in sorted(far):
            f = next(x for x in funcs if x[0] == nm)
            s0 = strip_comments(f[1]); proto = s0[:s0.find('{')].strip()
            proto = re.sub(r'^(static|inline)\s+', '', proto)
            h.write(proto.replace(nm + '(', nm + '__far(', 1) + ' BANKED;\n')
        h.write('#endif\n')
    for p in range(nparts):
        with open(os.path.join(outdir, '%s_%d.c' % (base, p + 1)), 'w') as o:
            o.write('/* %s_%d.c - generated by tools/split_c.py from %s (part %d of %d, one code bank). Do not edit. */\n' % (base, p + 1, os.path.basename(src_path), p + 1, nparts))
            o.write('#include "%s"\n\n' % hname)
            if p == 0:
                for v in vardefs: o.write(v + '\n')
            for f in funcs:
                if part[f[0]] != p: continue
                t = re.sub(r'^(\s*(/\*.*?\*/\s*)*)static\s+', r'\1', f[1], flags=re.S)
                t = re.sub(r'^(\s*(/\*.*?\*/\s*)*)inline\s+', r'\1', t, flags=re.S)
                if f[0] in banked:
                    # BANKED after the parameter list
                    k = t.find('{', t.find(f[0]))
                    t = t[:k].rstrip() + ' BANKED\n' + t[k:]
                o.write(t + '\n\n')
                if f[0] in far:     # the banked wrapper for calls from other parts
                    s0 = strip_comments(f[1]); proto = s0[:s0.find('{')].strip()
                    proto = re.sub(r'^(static|inline)\s+', '', proto)
                    params = re.search(r'\((.*)\)\s*$', proto, flags=re.S).group(1)
                    pnames = [re.findall(r'(\w+)\s*(?:\[[^\]]*\])?\s*$', x.strip())[0] for x in params.split(',') if x.strip() and x.strip() != 'void']
                    ret = '' if proto.startswith('void ') else 'return '
                    o.write(proto.replace(f[0] + '(', f[0] + '__far(', 1) + ' BANKED { %s%s(%s); }\n\n' % (ret, f[0], ', '.join(pnames)))
    print('parts:', {p: [n for n in part if part[n] == p] for p in range(nparts)})
    print('banked:', sorted(banked))

main()
