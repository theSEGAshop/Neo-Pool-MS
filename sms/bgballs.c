/* bgballs.c - Neo-Pool SMS: balls at rest are painted into the background (a code bank). TSS Studios.
 *
 * The Master System shows at most 8 sprites on a line, so a rack (or any busy table) made of sprites flickers.
 * The background has no such limit. So every ball that isn't moving is drawn into the table's tiles instead:
 * the cells it covers get tiles of their own, made from the table tile with the ball's sprite pixels masked on
 * top, and shown with the sprite palette. gen_gfx.py makes palette indices 0-8 (the table's colours) the same
 * in both palettes, so the table's pixels keep their colours and a ball looks exactly as its sprite does, at
 * exactly the same place: swapping between the two is invisible.
 *
 * play.c calls bg_sync() every frame with where each ball's sprite would go and which balls should be painted.
 * A painted ball that moves (or leaves the table) goes back to being a sprite at once; while the balls roll
 * nothing new is painted, and at the end of the shot they all are. */
#include "common.h"
#include "gfx.h"
#include "bgballs.h"

#define POOL_FIRST 288            /* VRAM tiles for the painted cells: after the sprites' 256-283, before the map (448) */
#define POOL_N     128
#define NO_CELL    0xFFFF

static uint16_t pool_cell[POOL_N];  /* which map cell (y * 32 + x) each pool tile is showing, NO_CELL = free */
static uint8_t bx[16], by[16], bt[16];   /* a painted ball: its 8x8's top-left pixel and its sprite tile */
static uint16_t painted;
static uint16_t dirty[96];
static uint8_t n_dirty;
static uint8_t buf[32];

void bg_reset(void) __banked
{
    for (uint8_t k = 0; k < POOL_N; k++) pool_cell[k] = NO_CELL;
    painted = 0; n_dirty = 0;
}

uint16_t bg_painted(void) __banked { return painted; }

static void mark(uint8_t i)
{
    const uint8_t x0 = (uint8_t)(bx[i] >> 3), x1 = (uint8_t)((uint8_t)(bx[i] + 7) >> 3);
    const uint8_t y0 = (uint8_t)(by[i] >> 3), y1 = (uint8_t)((uint8_t)(by[i] + 7) >> 3);
    for (uint8_t y = y0; y <= y1; y++)
        for (uint8_t x = x0; x <= x1; x++) {
            const uint16_t c = (uint16_t)(y * 32 + x);
            uint8_t k = 0;
            while (k < n_dirty && dirty[k] != c) k++;
            if (k == n_dirty && n_dirty < 96) dirty[n_dirty++] = c;
        }
}

/* one map cell: the table's own tile, or a tile of its own with the painted balls over it */
static void compose(uint16_t cell)
{
    const uint8_t cx = (uint8_t)((cell & 31) << 3), cy = (uint8_t)((cell >> 5) << 3);
    const uint16_t base = (uint16_t)(gfx_table_map[cell * 2] | ((uint16_t)(gfx_table_map[cell * 2 + 1] & 1) << 8));
    bool any = false;
    uint16_t pm = painted;
    for (uint8_t i = 0; pm; i++, pm >>= 1) {
        if (!(pm & 1)) continue;
        const int8_t dx = (int8_t)(bx[i] - cx), dy = (int8_t)(by[i] - cy);
        if (dx <= -8 || dx >= 8 || dy <= -8 || dy >= 8) continue;
        if (!any) {
            const uint8_t *s = gfx_bg_tiles + base * 32;
            for (uint8_t k = 0; k < 32; k++) buf[k] = s[k];
            any = true;
        }
        const uint8_t *sp = gfx_spr_tiles + (uint16_t)bt[i] * 32;
        for (uint8_t r = 0; r < 8; r++) {
            const int8_t ty = (int8_t)(dy + r);
            if (ty < 0 || ty >= 8) continue;
            const uint8_t *p = sp + r * 4;
            uint8_t m = (uint8_t)(p[0] | p[1] | p[2] | p[3]);
            uint8_t q0 = p[0], q1 = p[1], q2 = p[2], q3 = p[3];
            if (dx > 0) { m >>= dx; q0 >>= dx; q1 >>= dx; q2 >>= dx; q3 >>= dx; }
            else if (dx < 0) { const uint8_t s = (uint8_t)-dx; m <<= s; q0 <<= s; q1 <<= s; q2 <<= s; q3 <<= s; }
            if (!m) continue;
            uint8_t *d = buf + ty * 4;
            const uint8_t nm = (uint8_t)~m;
            d[0] = (uint8_t)((d[0] & nm) | q0); d[1] = (uint8_t)((d[1] & nm) | q1);
            d[2] = (uint8_t)((d[2] & nm) | q2); d[3] = (uint8_t)((d[3] & nm) | q3);
        }
    }
    uint8_t slot = 0;
    while (slot < POOL_N && pool_cell[slot] != cell) slot++;
    const uint8_t x = (uint8_t)(cell & 31), y = (uint8_t)(cell >> 5);
    if (!any) {
        if (slot < POOL_N) pool_cell[slot] = NO_CELL;
        SMS_setTileatXY(x, y, base);
        return;
    }
    if (slot == POOL_N) {
        slot = 0;
        while (slot < POOL_N && pool_cell[slot] != NO_CELL) slot++;
        if (slot == POOL_N) return;                 /* can't happen: 16 balls cover at most 64 cells */
        pool_cell[slot] = cell;
    }
    SMS_loadTiles(buf, POOL_FIRST + slot, 32);
    SMS_setTileatXY(x, y, (uint16_t)(POOL_FIRST + slot) | TILE_USE_SPRITE_PALETTE);
}

uint16_t bg_sync(const uint8_t *sx, const uint8_t *sy, const uint8_t *tile, uint16_t want) __banked
{
    n_dirty = 0;
    uint16_t b = 1;
    for (uint8_t i = 0; i < 16; i++, b <<= 1) {
        if (!(painted & b)) continue;
        if ((want & b) && bx[i] == sx[i] && by[i] == (uint8_t)(sy[i] + 1) && bt[i] == tile[i]) continue;
        mark(i); painted &= ~b; want &= ~b;          /* moved, gone or changed: a sprite again (this frame) */
    }
    uint16_t add = want & ~painted;
    for (uint8_t i = 0; add; i++, add >>= 1) {
        if (!(add & 1)) continue;
        bx[i] = sx[i]; by[i] = (uint8_t)(sy[i] + 1); bt[i] = tile[i];   /* a sprite shows one line below its Y */
        painted |= (uint16_t)(1u << i); mark(i);
    }
    if (n_dirty) {
        const uint8_t keep = cur_slot2;
        map_slot2(BANK_GFX);
        for (uint8_t k = 0; k < n_dirty; k++) compose(dirty[k]);
        map_slot2(keep);
    }
    return painted;
}
