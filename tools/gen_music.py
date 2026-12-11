#!/usr/bin/env python3
"""gen_music.py - Neo-Pool SMS's PSG music (TSS Studios): 10 songs for sms/sound.c's player, and previews.

    gen_music.py [--previews DIR]

Writes sms/music_data.c (a slot-2 data bank) and sms/music.c (the song list, bank 0). With --previews, renders the
first 45 seconds of each song to DIR/NN name.wav through a model of the Master System's PSG that plays the same
bytes the way sms/sound.c does.

Three tone channels (lead, chords/arpeggio, bass) and the noise channel (drums). Each song is built from
sections (intro, A, B, breakdown, A') that are written once as patterns and called; the end loops to A.
"""
import os, sys, math, random, struct, wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCALES = {'major': [0, 2, 4, 5, 7, 9, 11], 'minor': [0, 2, 3, 5, 7, 8, 10], 'dorian': [0, 2, 3, 5, 7, 9, 10],
          'mixo': [0, 2, 4, 5, 7, 9, 10], 'harm': [0, 2, 3, 5, 7, 8, 11]}

# name, bpm, root (0 = C2), scale, progression (scale degrees), drums, lead inst, arp style, swing
SONGS = [
    ('Green Baize Shuffle', 112, 17, 'major', [0, 5, 1, 4], 'swing', 4, 'stab', 1),     # the title theme: jaunty lounge
    ('Chalk Line',          124, 21, 'minor', [0, 5, 3, 4], 'house', 0, 'offbeat', 0),
    ('Side Spin Shuffle',   106, 19, 'dorian', [0, 3, 0, 4], 'funk', 2, 'stab', 1),
    ('Cushion Drift',        84, 16, 'major', [0, 3, 5, 4], 'ambient', 1, 'pad', 0),
    ('Rack Attack',         170, 14, 'minor', [0, 0, 5, 6], 'dnb', 0, 'arp16', 0),
    ('Neon Baulk',          118, 23, 'major', [0, 4, 5, 3], 'pop', 4, 'arp8', 0),
    ('Velvet Cloth',         96, 20, 'dorian', [0, 3, 1, 4], 'swing', 1, 'pad', 1),
    ('Golden Black',        136, 18, 'minor', [0, 5, 2, 6], 'trance', 3, 'arp16', 0),
    ('Kiss Shot',           120, 22, 'mixo', [0, 6, 3, 0], 'disco', 2, 'offbeat', 0),
    ('Last Pot Standing',   140, 16, 'harm', [0, 5, 3, 4], 'rock', 0, 'arp8', 0),
]

def chord_notes(scale, degree, root, octave=2):
    s = SCALES[scale]
    return [root + 12 * octave + s[(degree + k) % 7] + 12 * ((degree + k) // 7) for k in (0, 2, 4)]

class Pat:
    """a channel's events: (note or None, length in steps)"""
    def __init__(self): self.ev = []
    def add(self, n, l): self.ev.append((n, l))

def drums(style, bar, fill):
    """16 steps: drum code or None (0 kick, 1 snare, 2 closed hat, 3 open hat, 4 crash)"""
    d = [None] * 16
    if style in ('house', 'disco', 'trance'):
        for s in range(0, 16, 4): d[s] = 0
        for s in range(2, 16, 4): d[s] = 3 if style != 'trance' else 2
        if style == 'disco':
            for s in (1, 5, 9, 13): d[s] = 2
        if style == 'house': d[4] = d[12] = 1
        if style == 'trance': d[4] = d[12] = 1
    elif style == 'funk':
        for s in range(0, 16, 2): d[s] = 2
        d[0] = 0; d[6] = 0; d[10] = 0; d[4] = 1; d[12] = 1; d[15] = 2
    elif style == 'dnb':
        for s in range(0, 16, 2): d[s] = 2
        d[0] = 0; d[10] = 0; d[4] = 1; d[12] = 1; d[7] = 1
    elif style == 'pop':
        for s in range(0, 16, 2): d[s] = 2
        d[0] = 0; d[8] = 0; d[4] = 1; d[12] = 1
    elif style == 'rock':
        for s in range(0, 16, 2): d[s] = 2
        d[0] = 0; d[6] = 0; d[8] = 0; d[4] = 1; d[12] = 1
    elif style == 'swing':
        for s in (0, 6, 8, 14): d[s] = 2
        d[0] = 0; d[4] = 1; d[12] = 1
    elif style == 'ambient':
        d[0] = 0; d[10] = 3
    if bar == 0 and style not in ('ambient',): d[0] = 4
    if fill:
        for s in range(12, 16): d[s] = 1
    return d

def melody(rng, scale, root, prog, bars, inst_range=(3, 4)):
    """a motif of 2 bars, answered and varied: returns per bar a list of (step, length, note)"""
    s = SCALES[scale]
    rhythms = [[0, 3, 6, 8, 10, 12], [0, 2, 4, 6, 10, 12, 14], [0, 4, 6, 7, 8, 12], [0, 3, 4, 8, 11, 12, 14],
               [0, 2, 3, 6, 8, 12], [0, 6, 8, 10, 14]]
    r1, r2 = rng.choice(rhythms), rng.choice(rhythms)
    def bar_line(rh, deg, seed_dir):
        out = []
        pos = rng.randrange(0, 5)
        for i, st in enumerate(rh):
            nxt = rh[i + 1] if i + 1 < len(rh) else 16
            # stay near chord tones on strong steps
            if st % 4 == 0: cand = [deg, deg + 2, deg + 4]
            else: cand = [pos - 1, pos + 1, pos + seed_dir]
            pos = rng.choice(cand)
            pos = max(-3, min(9, pos))
            octv = 4 + pos // 7
            note = root + 12 * octv + s[pos % 7] - 12
            out.append((st, nxt - st, note))
        return out
    a = [bar_line(r1, prog[0], 1), bar_line(r2, prog[1], -1)]
    b = [bar_line(r1, prog[2], 1), bar_line(rng.choice(rhythms), prog[3], -1)]
    lines = []
    for k in range(bars):
        src = (a + b)[k % 4]
        if k >= 4 and k % 4 == 3:        # the 8th bar ends on the root, held
            src = src[:-1] + [(src[-1][0], 16 - src[-1][0], root + 12 * 3)]
        lines.append(src)
    return lines

def build_song(idx, name, bpm, root, scale, prog, dstyle, inst, arp, swing):
    rng = random.Random(1000 + idx * 77)
    step = max(3, round(3600 / (bpm * 4)))          # frames per 16th note at 60 Hz
    sec = {}
    # ---- bass: per bar, the chord's root, in a genre pattern
    def bass_bar(deg, k):
        r = chord_notes(scale, deg, root, 1)[0]
        p = []
        if dstyle in ('house', 'trance', 'disco'): pat = [(2, 2, r), (6, 2, r + 12), (10, 2, r), (14, 2, r + 12)] if dstyle != 'disco' else [(0, 2, r), (2, 2, r + 12)] * 1 + [(4, 2, r), (6, 2, r + 12), (8, 2, r), (10, 2, r + 12), (12, 2, r), (14, 2, r + 12)]
        elif dstyle == 'funk': pat = [(0, 3, r), (3, 1, r + 12), (6, 2, r), (10, 1, r + 7), (11, 1, r + 10), (12, 4, r + 12)]
        elif dstyle == 'dnb': pat = [(0, 6, r), (10, 6, r + 7)]
        elif dstyle == 'ambient': pat = [(0, 16, r)]
        elif dstyle == 'swing': pat = [(0, 4, r), (4, 4, r + 4), (8, 4, r + 7), (12, 4, r + 9)]
        else: pat = [(0, 2, r), (2, 2, r), (4, 2, r + 12), (6, 2, r), (8, 2, r), (10, 2, r), (12, 2, r + 12), (14, 2, r + 7)]
        return pat
    # ---- chords: arpeggio or pad
    def chord_bar(deg, k):
        c = chord_notes(scale, deg, root, 3)
        if arp == 'arp16': return [(s, 1, c[(s + k) % 3] + (12 if s % 8 == 7 else 0)) for s in range(16)]
        if arp == 'arp8': return [(s, 2, c[(s // 2) % 3]) for s in range(0, 16, 2)]
        if arp == 'offbeat': return [(s, 2, c[(s // 4) % 3]) for s in (2, 6, 10, 14)]
        if arp == 'stab': return [(0, 3, c[0]), (6, 2, c[1]), (10, 3, c[2]), (14, 2, c[1])]
        return [(0, 8, c[0]), (8, 8, c[2])]                    # pad
    def to_pat(bars_list):
        p = Pat()
        for bar in bars_list:
            t = 0
            for (st, ln, n) in bar:
                if st > t: p.add(None, st - t)
                p.add(n, ln); t = st + ln
            if t < 16: p.add(None, 16 - t)
        return p
    lead_lines = melody(rng, scale, root, prog, 8)
    lead_var = melody(random.Random(2000 + idx), scale, root, [prog[2], prog[3], prog[0], prog[1]], 8)
    bars8 = [prog[k % 4] for k in range(8)]
    pats = {
        'bass8': to_pat([bass_bar(d, k) for k, d in enumerate(bars8)]),
        'chord8': to_pat([chord_bar(d, k) for k, d in enumerate(bars8)]),
        'pad4': to_pat([[(0, 16, chord_notes(scale, d, root, 3)[0])] for d in prog]),
        'lead8': to_pat(lead_lines),
        'leadB8': to_pat(lead_var),
        'rest4': to_pat([[]] * 4),
        'rest8': to_pat([[]] * 8),
        'leadint4': to_pat([[(0, 2, chord_notes(scale, d, root, 4)[0]), (8, 2, chord_notes(scale, d, root, 4)[1])] for d in prog]),
    }
    def drum_pat(nbars, fill_last=True):
        p = Pat()
        for b in range(nbars):
            d = drums(dstyle, b, fill_last and b == nbars - 1)
            t = 0
            for s in range(16):
                if d[s] is not None:
                    if s > t: p.add(None, s - t)
                    nx = s + 1
                    while nx < 16 and d[nx] is None: nx += 1
                    p.add(d[s], nx - s); t = nx
            if t < 16: p.add(None, 16 - t)
        return p
    pats['drum8'] = drum_pat(8)
    pats['drum4'] = drum_pat(4, False)
    # ---- arrangement (per channel: section patterns, with a transpose for the second time round)
    lead_inst = inst
    arr = {
        0: [('rest4', 0), ('lead8', 0), ('leadB8', 0), ('leadint4', 0), ('lead8', 0), ('leadB8', 2)],
        1: [('pad4', 0), ('chord8', 0), ('chord8', 0), ('pad4', 0), ('chord8', 0), ('chord8', 2)],
        2: [('rest4', 0), ('bass8', 0), ('bass8', 0), ('rest4', 0), ('bass8', 0), ('bass8', 2)],
        3: [('drum4', 0), ('drum8', 0), ('drum8', 0), ('rest4', 0), ('drum8', 0), ('drum8', 0)],
    }
    if dstyle == 'ambient': arr[3] = [('rest4', 0), ('drum8', 0), ('rest8', 0), ('rest4', 0), ('drum8', 0), ('drum8', 0)]
    loop_from = 1                                    # the loop goes back to the first A
    insts = {0: lead_inst, 1: 1 if arp in ('pad',) else 2 if arp in ('stab', 'offbeat') else 0, 2: 2 if dstyle not in ('ambient', 'swing') else 0, 3: 0}
    vols = {0: 13, 1: 9 if arp != 'pad' else 10, 2: 12, 3: 11}
    return dict(name=name, step=step, pats=pats, arr=arr, loop_from=loop_from, insts=insts, vols=vols)

def encode_song(song):
    """bytes of one song: 4 stream offsets, the patterns, the 4 streams"""
    out = bytearray(8)
    pat_off = {}
    def enc_pat(p, ch):
        b = bytearray(); cur = None
        for (n, l) in p.ev:
            frames = l * song['step']
            while frames > 0:
                f = min(frames, 111)                 # (0x80 | 112 and up are commands)
                if f != cur: b.append(0x80 | f); cur = f
                b.append(0x60 if n is None else (n if ch == 3 else max(0, min(95, n))))
                frames -= f
                if n is not None and frames > 0: n = None      # a long note's tail: rest (rare)
        b.append(0xF3)
        return b
    used = sorted(set((key, ch) for ch in range(4) for (key, tr) in song['arr'][ch]))
    for key, ch in used:
        pat_off[(key, ch)] = len(out)
        out += enc_pat(song['pats'][key], ch)
    for ch in range(4):
        start = len(out)
        struct.pack_into('<H', out, ch * 2, start)
        s = bytearray([0xF1, song['insts'][ch], 0xF0, song['vols'][ch]])
        loop_at = None
        for i, (key, tr) in enumerate(song['arr'][ch]):
            if i == song['loop_from']: loop_at = len(out) + len(s)
            s += bytes([0xF5, tr & 0xFF])
            o = pat_off[(key, ch)]
            s += bytes([0xF2, o & 255, o >> 8])
        s += bytes([0xF5, 0, 0xF4, loop_at & 255, loop_at >> 8])
        out += s
    return bytes(out)

# ------------------------------------------------------------------ a PSG model playing the bytes like sound.c
PERIOD = [1710,1614,1524,1438,1357,1281,1209,1141,1077,1017,960,906,855,807,762,719,679,641,605,571,539,508,480,453,
          428,404,381,360,339,320,302,285,269,254,240,226,214,202,190,180,170,160,151,143,135,127,120,113,
          107,101,95,90,85,80,76,71,67,64,60,57,53,50,48,45,42,40,38,36,34,32,30,28,27,25,24,22,21,20,19,18,17,16,15,14,13,13,12,11,11,10,9,9,8,8,7,7]
ENVS = [[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15], [0,0,1,1,2,2,2,3,3,3,3,4], [0,2,4,6,8,10,12,15], [3,1,0,0,1,1,2,2,3,3,4,4,5,5,6],
        [0,0,0,0,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15]]
VOLT = [32767 * 10 ** (-0.1 * a) if a < 15 else 0 for a in range(16)]

def render(data, seconds, path, rate=44100):
    class C: pass
    ch = []
    for c in range(4):
        k = C(); k.p = struct.unpack_from('<H', data, c * 2)[0]; k.ret = None; k.len = 8; k.left = 1; k.vol = 12; k.inst = 0
        k.env = 0; k.tr = 0; k.note = None; ch.append(k)
    def step(c):
        k = ch[c]; k.left -= 1
        if k.left: return
        while True:
            b = data[k.p]; k.p += 1
            if b < 0x60:
                k.left = k.len; k.env = 0
                k.note = b if c == 3 else max(0, min(95, b + k.tr)); return
            if b == 0x60: k.left = k.len; k.note = None; return
            if b & 0x80 and b < 0xF0: k.len = b & 0x7F; continue
            if b == 0xF0: k.vol = data[k.p]; k.p += 1
            elif b == 0xF1: k.inst = data[k.p]; k.p += 1
            elif b == 0xF2: o = data[k.p] | data[k.p + 1] << 8; k.ret = k.p + 2; k.p = o
            elif b == 0xF3: k.p = k.ret
            elif b == 0xF4: k.p = data[k.p] | data[k.p + 1] << 8
            elif b == 0xF5: t = data[k.p]; k.tr = t - 256 if t > 127 else t; k.p += 1
            else: k.left = 255; k.note = None; return
    phase = [0.0] * 3; lfsr = 0x4000; ncount = 0.0; nout = 0
    samples = []
    spf = rate / 60.0; acc = 0.0
    clock = 3579545 / 16
    for frame in range(int(seconds * 60)):
        for c in range(4): step(c)
        att = [15] * 4; per = [1] * 3; nrate = 0x10
        for c in range(4):
            k = ch[c]
            if k.note is None: continue
            e = ENVS[min(k.inst, 4)]
            drop = e[min(k.env, len(e) - 1)]
            if c == 3:
                d = k.note; v = k.vol - k.env * (1 if d in (3, 4) else 4 if d == 2 else 2)
                k.env += 1
                if v <= 0: continue
                att[3] = 15 - v; nrate = 0x40 if d == 0 else 0x20 if d == 1 else 0x10
                continue
            if k.env + 1 < len(e): k.env += 1
            att[c] = min(15, 15 - k.vol + drop); per[c] = PERIOD[k.note]
        acc += spf; n = int(acc); acc -= n
        for i in range(n):
            s = 0.0
            for c in range(3):
                if att[c] < 15:
                    f = clock / (2 * per[c]) / rate
                    phase[c] = (phase[c] + f) % 1.0
                    s += VOLT[att[c]] * (1 if phase[c] < 0.5 else -1)
            if att[3] < 15:
                ncount += clock / nrate / rate
                while ncount >= 1:
                    ncount -= 1
                    bit = (lfsr ^ (lfsr >> 3)) & 1; lfsr = (lfsr >> 1) | (bit << 14); nout = lfsr & 1
                s += VOLT[att[3]] * (1 if nout else -1) * 0.7
            samples.append(max(-32767, min(32767, int(s * 0.3))))
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
        w.writeframes(struct.pack('<%dh' % len(samples), *samples))

def main():
    songs = [build_song(i, *s) for i, s in enumerate(SONGS)]
    blobs = [encode_song(s) for s in songs]
    total = sum(len(b) for b in blobs)
    assert total < 16384, total
    with open(os.path.join(ROOT, 'sms', 'music_data.c'), 'w') as f:
        f.write('/* music_data.c - generated by tools/gen_music.py. Do not edit. (a slot-2 data bank) */\n')
        for i, b in enumerate(blobs):
            f.write('/* %s */\nconst unsigned char song_%d[%d] = {\n' % (SONGS[i][0], i, len(b)))
            for k in range(0, len(b), 16): f.write('    ' + ','.join('0x%02X' % v for v in b[k:k + 16]) + ',\n')
            f.write('};\n')
    with open(os.path.join(ROOT, 'sms', 'music.c'), 'w') as f:
        f.write('/* music.c - generated by tools/gen_music.py: the song list (bank 0). Do not edit. */\n')
        f.write('#include "common.h"\n#include "sound.h"\n')
        for i in range(len(blobs)): f.write('extern const unsigned char song_%d[];\n' % i)
        f.write('static const unsigned char *const songs[%d] = { %s };\n' % (len(blobs), ', '.join('song_%d' % i for i in range(len(blobs)))))
        f.write('const char *const song_names[%d] = { %s };\n' % (len(blobs), ', '.join('"%s"' % s[0].upper() for s in SONGS)))
        f.write('static uint8_t next_song = 1;\n')
        f.write('void music_title(void) { snd_play(BANK_MUSIC, songs[0]); }\n')
        f.write('void music_game(void) { snd_play(BANK_MUSIC, songs[next_song]); if (++next_song >= %d) next_song = 1; }\n' % len(blobs))
    print('songs', len(blobs), 'bytes', total, [len(b) for b in blobs])
    if '--previews' in sys.argv:
        d = sys.argv[sys.argv.index('--previews') + 1]
        os.makedirs(d, exist_ok=True)
        for i, b in enumerate(blobs):
            p = os.path.join(d, '%02d %s.wav' % (i + 1, SONGS[i][0]))
            render(b, 45, p)
            print('preview', p)

main()
