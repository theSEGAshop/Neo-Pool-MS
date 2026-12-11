#!/usr/bin/env python3
"""gen_gfx.py - the Master System graphics for Neo-Pool SMS (TSS Studios).

Writes sms/gfx_data.c (const data, compiled into a slot-2 data bank) and sms/gfx.h, plus
build/gfx_preview.png (the game screen as drawn here).

Screen 256x192 = 32x24 tiles. The physics table (256 x 128 units) is drawn at 7/8 scale: 224 x 112 pixels of
cloth from (16, 40), inside wooden rails; HUD rows 0-3 and 20-23 on navy.
"""
import os, sys
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT_PNG = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'res', 'unscii8.png')

def c6(r, g, b): return (b << 4) | (g << 2) | r          # SMS colour: --BBGGRR

# ---------------------------------------------------------------- palettes
# Indices 0-8 are the table's colours and are the same in both palettes, so a ball's sprite pixels can be masked
# straight onto a table tile, shown with the sprite palette (sms/bgballs.c paints resting balls into the background).
BGPAL = [(0,0,0), (0,2,0), (0,2,1), (0,1,0), (2,0,0), (2,1,0), (3,2,1), (2,2,2),
         (3,3,3), (0,0,1), (0,0,2), (3,3,3), (3,3,0), (2,2,2), (3,1,1), (1,3,1)]
NAVY, NAVY2, WHITE_T, YEL_T, GREY_T, RED_T, GRN_T = 9, 10, 11, 12, 13, 14, 15
SPRPAL = BGPAL[:9] + [(3,3,0), (0,0,3), (3,0,0), (2,0,2), (3,1,0), (0,3,0), (0,0,0)]
S_MAR, S_TAN, S_GREY, S_WHITE = 4, 6, 7, 8
S_YEL, S_BLUE, S_RED, S_PURP, S_ORA, S_GRN, S_BLACK = 9, 10, 11, 12, 13, 14, 15
S_CYAN = S_WHITE                                         # the cue's tip

def rgb(p): return tuple(v * 85 for v in p)

def tile_bytes(px):                     # 64 palette indices -> 32 bytes (4 bitplanes per row)
    out = []
    for y in range(8):
        for plane in range(4):
            b = 0
            for x in range(8):
                if (px[y * 8 + x] >> plane) & 1: b |= 0x80 >> x
            out.append(b)
    return out

# ---------------------------------------------------------------- the table screen (palette indices)
W, H = 256, 192
scr = [[NAVY] * W for _ in range(H)]
# argyle-ish navy carpet behind the HUD (as the Mega Drive's menus)
for y in range(H):
    for x in range(W):
        if ((x + y) % 16 == 0) or ((x - y) % 16 == 0): scr[y][x] = NAVY2
def rect(x0, y0, x1, y1, c):
    for y in range(max(0, y0), min(H, y1)):
        for x in range(max(0, x0), min(W, x1)): scr[y][x] = c
def disc(cx, cy, r, c):
    for y in range(int(cy - r - 1), int(cy + r + 2)):
        for x in range(int(cx - r - 1), int(cx + r + 2)):
            if 0 <= x < W and 0 <= y < H and (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 <= r * r: scr[y][x] = c
CX0, CY0, CW, CH = 16, 40, 224, 112          # cloth
# rails: wood, a dark edge and a light top
rect(CX0 - 9, CY0 - 9, CX0 + CW + 9, CY0 + CH + 9, 4)
rect(CX0 - 8, CY0 - 8, CX0 + CW + 8, CY0 + CH + 8, 5)
rect(CX0 - 8, CY0 - 8, CX0 + CW + 8, CY0 - 7, 6)
rect(CX0 - 8, CY0 - 8, CX0 - 7, CY0 + CH + 8, 6)
# cloth, with a faint weave
rect(CX0, CY0, CX0 + CW, CY0 + CH, 1)
for y in range(CY0, CY0 + CH):
    for x in range(CX0, CX0 + CW):
        if (x % 8, y % 8) in ((2, 5), (6, 1)): scr[y][x] = 2
# cushions: 2 pixels of darker green round the cloth
for t in range(2):
    rect(CX0, CY0 + t, CX0 + CW, CY0 + t + 1, 3); rect(CX0, CY0 + CH - 1 - t, CX0 + CW, CY0 + CH - t, 3)
    rect(CX0 + t, CY0, CX0 + t + 1, CY0 + CH, 3); rect(CX0 + CW - 1 - t, CY0, CX0 + CW - t, CY0 + CH, 3)
# pockets (mouth 1.6 ball diameters = 10.5 units = 9.2 pixels)
POCKETS = [(CX0, CY0), (CX0 + CW // 2, CY0 - 1), (CX0 + CW, CY0), (CX0, CY0 + CH), (CX0 + CW // 2, CY0 + CH + 1), (CX0 + CW, CY0 + CH)]
for (x, y) in POCKETS: disc(x, y, 5.6, 0)
# diamonds on the rails
for k in range(1, 8):
    if k == 4: continue
    x = CX0 + CW * k // 8
    for y in (CY0 - 5, CY0 + CH + 4): rect(x - 1, y, x + 1, y + 1, 8)
for k in (1, 2, 3):
    y = CY0 + CH * k // 4
    for x in (CX0 - 5, CX0 + CW + 4): rect(x, y - 1, x + 1, y + 1, 8)
# baulk line and D (English), very faint
bx = CX0 + int(256 / 5 * 7 / 8)
for y in range(CY0 + 2, CY0 + CH - 2):
    if y % 2 == 0: scr[y][bx] = 2

# ---------------------------------------------------------------- font (white and yellow, on navy)
font = Image.open(FONT_PNG).convert('RGB'); F = font.load()
def glyph(ch):
    k = ch - 32
    ox, oy = 2 + (k % 32) * 8, 1 + (k // 32) * 8
    return [[min(F[ox + x, oy + y]) >= 179 for x in range(8)] for y in range(8)]
def font_tiles(fg, bg):
    tiles = []
    for ch in range(32, 96):
        g = glyph(ch); px = []
        for y in range(8):
            for x in range(8):
                px.append(fg if g[y][x] else (0 if (x > 0 and y > 0 and g[y - 1][x - 1]) else bg))
        tiles.append(tile_bytes(px))
    return tiles

# ---------------------------------------------------------------- tiles of the table screen (deduplicated)
tiles = []; index = {}; tmap = []
def add_tile(px):
    b = tuple(tile_bytes(px))
    if b not in index: index[b] = len(tiles); tiles.append(list(b))
    return index[b]
for ty in range(24):
    for tx in range(32):
        px = [scr[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]
        tmap.append(add_tile(px))
TABLE_TILES = len(tiles)
FONT_W = len(tiles); tiles += font_tiles(WHITE_T, NAVY)
FONT_Y = len(tiles); tiles += font_tiles(YEL_T, NAVY)
# HUD pieces: power bar (empty, 1/4 .. full), spin ball
BAR0 = len(tiles)
for n in range(9):            # n pixels of 8 filled
    px = []
    for y in range(8):
        for x in range(8):
            if y in (0, 7): px.append(13)
            elif y in (1, 6): px.append(0)
            else: px.append((14 if x >= 5 else 12) if x < n else 0)
    tiles.append(tile_bytes(px))
SOLID = len(tiles); tiles.append(tile_bytes([NAVY] * 64))
BLACKT = len(tiles); tiles.append(tile_bytes([0] * 64))
# a big logo for the title: "NEO-POOL" drawn 2x from the font, in yellow with a red shadow
LOGO = len(tiles)
logo_txt = 'NEO-POOL'
lw = len(logo_txt) * 16
limg = [[0] * lw for _ in range(16)]
for i, ch in enumerate(logo_txt):
    g = glyph(ord(ch))
    for y in range(8):
        for x in range(8):
            if g[y][x]:
                for dy in range(2):
                    for dx in range(2): limg[y * 2 + dy][i * 16 + x * 2 + dx] = 12
for y in range(15, -1, -1):
    for x in range(lw - 1, -1, -1):
        if limg[y][x] == 12 and y + 1 < 16 and x + 1 < lw and limg[y + 1][x + 1] == 0: limg[y + 1][x + 1] = 14
logo_map = []
for ty in range(2):
    row = []
    for tx in range(lw // 8):
        px = [limg[ty * 8 + y][tx * 8 + x] or NAVY for y in range(8) for x in range(8)]
        b = tuple(tile_bytes(px))
        if b not in index: index[b] = len(tiles); tiles.append(list(b))
        row.append(index[b])
    logo_map.append(row)
assert len(tiles) <= 256, len(tiles)
assert all(c <= 8 or c in (NAVY, NAVY2) for row in scr[CY0 - 9:CY0 + CH + 9] for c in row), 'table colours must be 0-8'

# ---------------------------------------------------------------- sprites
spr = []
def ball_tile(col, stripe=False, black=False):
    px = [0] * 64
    for y in range(8):
        for x in range(8):
            d = (x - 3.5) ** 2 + (y - 3.5) ** 2
            if d <= 3.1 ** 2:
                c = col
                if stripe and (y <= 1 or y >= 6): c = S_WHITE
                if d > 2.4 ** 2 and not black and col != S_WHITE: c = c       # (no outline: the cloth is dark)
                px[y * 8 + x] = c
    if not black: px[2 * 8 + 2] = S_WHITE if col != S_WHITE else S_GREY   # shine
    else: px[2 * 8 + 2] = S_GREY
    return tile_bytes(px)
NUM_COL = [S_WHITE, S_YEL, S_BLUE, S_RED, S_PURP, S_ORA, S_GRN, S_MAR, S_BLACK,
           S_YEL, S_BLUE, S_RED, S_PURP, S_ORA, S_GRN, S_MAR]
for i in range(16):                           # 0-15: the numbered set (9-15 striped)
    spr.append(ball_tile(NUM_COL[i], stripe=i >= 9, black=i == 8))
SPR_ENG_RED = len(spr); spr.append(ball_tile(S_RED))
SPR_ENG_YEL = len(spr); spr.append(ball_tile(S_YEL))
SPR_DOT = len(spr)                            # aim guide dot
px = [0] * 64; px[3 * 8 + 3] = px[3 * 8 + 4] = px[4 * 8 + 3] = px[4 * 8 + 4] = S_WHITE; spr.append(tile_bytes(px))
SPR_GHOST = len(spr)                          # the ghost ball: a ring
px = [0] * 64
for y in range(8):
    for x in range(8):
        d = ((x - 3.5) ** 2 + (y - 3.5) ** 2) ** 0.5
        if 2.3 <= d <= 3.2: px[y * 8 + x] = S_WHITE
spr.append(tile_bytes(px))
SPR_CUE = len(spr)                            # a piece of the cue: a 2x2 dot in tan
px = [0] * 64; px[3 * 8 + 3] = px[3 * 8 + 4] = px[4 * 8 + 3] = px[4 * 8 + 4] = S_TAN; spr.append(tile_bytes(px))
SPR_TIP = len(spr)
px = [0] * 64; px[3 * 8 + 3] = px[3 * 8 + 4] = px[4 * 8 + 3] = px[4 * 8 + 4] = S_CYAN; spr.append(tile_bytes(px))
SPR_SPIN = len(spr)                           # spin marker (red dot) over the HUD's cue ball picture
px = [0] * 64; px[3 * 8 + 3] = px[3 * 8 + 4] = px[4 * 8 + 3] = px[4 * 8 + 4] = S_RED; spr.append(tile_bytes(px))
SPR_BIGCUE = len(spr)                         # the HUD's cue ball picture (16x16 as 2x2 sprites)
big = [[0] * 16 for _ in range(16)]
for y in range(16):
    for x in range(16):
        d = (x - 7.5) ** 2 + (y - 7.5) ** 2
        if d <= 7.2 ** 2: big[y][x] = S_WHITE if d < 6.2 ** 2 else S_GREY
for ty in range(2):
    for tx in range(2):
        spr.append(tile_bytes([big[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]))
SPR_CURSOR = len(spr)                          # menu cursor: a small ball
spr.append(ball_tile(S_RED))

# ---------------------------------------------------------------- write
def carr(name, data, per=16):
    s = 'const unsigned char %s[%d] = {\n' % (name, len(data))
    for i in range(0, len(data), per): s += '    ' + ','.join('0x%02X' % v for v in data[i:i + per]) + ',\n'
    return s + '};\n'
out = os.path.join(ROOT, 'sms')
with open(os.path.join(out, 'gfx_data.c'), 'w') as f:
    f.write('/* gfx_data.c - generated by tools/gen_gfx.py. Do not edit. (a slot-2 data bank) */\n')
    f.write(carr('gfx_bg_tiles', [b for t in tiles for b in t]))
    f.write(carr('gfx_spr_tiles', [b for t in spr for b in t]))
    m = []
    for v in tmap: m += [v & 255, (v >> 8) & 1]
    f.write(carr('gfx_table_map', m))
    f.write(carr('gfx_bg_pal', [c6(*p) for p in BGPAL]))
    f.write(carr('gfx_spr_pal', [c6(*p) for p in SPRPAL]))
    lm = []
    for row in logo_map:
        for v in row: lm += [v & 255, 0]
    f.write(carr('gfx_logo_map', lm))
with open(os.path.join(out, 'gfx.h'), 'w') as f:
    f.write('/* gfx.h - generated by tools/gen_gfx.py. Do not edit. */\n#ifndef GFX_H\n#define GFX_H\n')
    for k, v in [('GFX_BG_TILES', len(tiles)), ('GFX_SPR_TILES', len(spr)), ('GFX_FONT_W', FONT_W), ('GFX_FONT_Y', FONT_Y),
                 ('GFX_BAR0', BAR0), ('GFX_SOLID', SOLID), ('GFX_BLACK', BLACKT), ('GFX_LOGO_W', len(logo_map[0])),
                 ('SPR_ENG_RED', SPR_ENG_RED), ('SPR_ENG_YEL', SPR_ENG_YEL), ('SPR_DOT', SPR_DOT), ('SPR_GHOST', SPR_GHOST),
                 ('SPR_CUE', SPR_CUE), ('SPR_TIP', SPR_TIP), ('SPR_SPIN', SPR_SPIN), ('SPR_BIGCUE', SPR_BIGCUE),
                 ('SPR_CURSOR', SPR_CURSOR), ('CLOTH_X0', CX0), ('CLOTH_Y0', CY0)]:
        f.write('#define %s %d\n' % (k, v))
    for n in ['gfx_bg_tiles', 'gfx_spr_tiles', 'gfx_table_map', 'gfx_bg_pal', 'gfx_spr_pal', 'gfx_logo_map']:
        f.write('extern const unsigned char %s[];\n' % n)
    f.write('#endif\n')
# preview
im = Image.new('RGB', (W, H))
P = im.load()
for y in range(H):
    for x in range(W): P[x, y] = rgb(BGPAL[scr[y][x]])
os.makedirs(os.path.join(ROOT, 'build'), exist_ok=True)
im.resize((W * 3, H * 3), Image.NEAREST).save(os.path.join(ROOT, 'build', 'gfx_preview.png'))
print('bg tiles', len(tiles), '(table', TABLE_TILES, ') sprite tiles', len(spr))
