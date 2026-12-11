#include "physics.h"
#include <string.h>

/* Cushion faces as axis-aligned segments from nose to nose. The gaps between them are the pocket
 * mouths. A ball touching the end of a segment is hitting a cushion nose (jaw). */
typedef struct { fx x0, y0, x1, y1; } seg_t;

#define SIDE_LO ((TABLE_W - POCKET_MOUTH) / 2)
#define SIDE_HI ((TABLE_W + POCKET_MOUTH) / 2)

static const seg_t cushions[6] = {
    { CORNER_NOSE, 0,        SIDE_LO,            0        },   /* top, left of the side pocket   */
    { SIDE_HI,     0,        TABLE_W-CORNER_NOSE, 0       },   /* top, right                     */
    { CORNER_NOSE, TABLE_H,  SIDE_LO,            TABLE_H  },   /* bottom, left                   */
    { SIDE_HI,     TABLE_H,  TABLE_W-CORNER_NOSE, TABLE_H },   /* bottom, right                  */
    { 0,        CORNER_NOSE, 0,       TABLE_H-CORNER_NOSE },   /* head (baulk) end               */
    { TABLE_W,  CORNER_NOSE, TABLE_W, TABLE_H-CORNER_NOSE },   /* foot end                       */
};

static void reset_events(table_t *t)
{
    memset(&t->ev, 0, sizeof t->ev);
    t->ev.first_contact = -1;
}

void table_clear(table_t *t) BANKED
{
    memset(t, 0, sizeof *t);
    for (uint8_t i = 0; i < NUM_BALLS; i++) t->balls[i].state = BALL_POTTED;
    reset_events(t);
}

void table_set_ball(table_t *t, int32_t id, fx x, fx y) BANKED
{
    ball_t *b = &t->balls[id];
    b->x = x; b->y = y; b->vx = 0; b->vy = 0;
    b->rx = 0; b->ry = 0; b->sz = 0;
    b->state = BALL_ON_TABLE;
}

void table_place_cue(table_t *t, fx x, fx y) BANKED { table_set_ball(t, BALL_CUE, x, y); }

/* Rack layout, row by row from the apex. R = red, Y = yellow, K = black.
 * Black in the centre (on the black spot); one red and one yellow in the back corners.
 * The balls touch exactly: the rack uses the real ball diameter, no gaps. */
void table_rack(table_t *t) BANKED
{
    static const char pattern[15] = {
        'R',
        'Y','R',
        'Y','K','R',
        'R','Y','R','Y',
        'Y','R','Y','Y','R'
    };
    int32_t idx = 0, next_red = BALL_FIRST_RED, next_yellow = BALL_FIRST_YELLOW;

    for (int16_t row = 0; row < 5; row++) {
        for (int32_t k = 0; k <= row; k++, idx++) {
            int32_t id;
            switch (pattern[idx]) {
                case 'R': id = next_red++;    break;
                case 'Y': id = next_yellow++; break;
                default:  id = BALL_BLACK;    break;
            }
            fx x = RACK_APEX_X + (fx)row * RACK_ROW_DX;
            fx y = TABLE_H / 2 + (fx)(2 * k - row) * BALL_R;
            table_set_ball(t, id, x, y);
        }
    }
}

/* Spin arithmetic uses only fixed-point multiplies and the 32-bit-only fx_div: no runtime division
 * by non-powers of two (the 68000 build had trouble with 64-bit division). */
#define ONE_SEVENTH  ((fx)9362)     /* 65536 / 7   */
#define TWO_SEVENTHS ((fx)18725)    /* 65536 * 2/7 */
#define SLIDE_END    (SLIDE_DECEL / 2 * 7)   /* 3.5 x SLIDE_DECEL: slip this small is gone within a frame */


static inline fx times_2_5(fx a) { return 2 * a + a / 2; }

/* a * b for 16-bit signed values: one MULS.W. (Plain C here let the compiler, knowing the values were
 * small, widen the multiply into a call to its 32-bit multiply routine.) */
static inline int32_t muls16(int16_t a, int16_t b)
{
#ifdef __m68k__
    int32_t r = a;
    __asm__("muls.w %1,%0" : "+d"(r) : "dm"(b) : "cc");
    return r;
#else
    uint16_t ua = a < 0 ? (uint16_t)-a : (uint16_t)a, ub = b < 0 ? (uint16_t)-b : (uint16_t)b;
    uint32_t m = (uint32_t)ua * ub;          /* (SDCC 4.2's signed 16x16->32 multiply is wrong for big products) */
    return (a ^ b) < 0 ? -(int32_t)m : (int32_t)m;
#endif
}

bool table_shoot_spin(table_t *t, fx dir_x, fx dir_y, fx power, fx side, fx top) BANKED
{
    ball_t *c = &t->balls[BALL_CUE];
    if (c->state != BALL_ON_TABLE) return false;
    fx len = fx_len(dir_x, dir_y);
    if (len == 0) return false;
    if (power > FX_ONE) power = FX_ONE;
    if (power < 0) power = 0;
    fx speed = fx_mul(MAX_SHOT_SPEED, power);

    /* a strike point outside the miscue circle is pulled back onto it */
    if (fx_mul(side, side) + fx_mul(top, top) > fx_mul(SPIN_MAX_OFFSET, SPIN_MAX_OFFSET)) {
        fx k = fx_div(SPIN_MAX_OFFSET, fx_len(side, top));
        side = fx_mul(side, k);
        top  = fx_mul(top, k);
    }

    fx ux = fx_div(dir_x, len), uy = fx_div(dir_y, len);
    c->vx = fx_mul(ux, speed);
    c->vy = fx_mul(uy, speed);
    if (top == SPIN_ROLL_TOP) {                 /* natural roll: exactly no slip */
        c->rx = c->vx; c->ry = c->vy;
    } else {
        fx roll = times_2_5(fx_mul(speed, top));
        c->rx = fx_mul(ux, roll);
        c->ry = fx_mul(uy, roll);
    }
    /* striking right of centre spins the ball anticlockwise seen from above (negative sz) */
    c->sz = -times_2_5(fx_mul(speed, side));
    reset_events(t);
    return true;
}

void table_shot_curl(table_t *t, fx elev) BANKED
{
    ball_t *c = &t->balls[BALL_CUE];
    if (elev <= 0 || c->sz == 0 || c->state != BALL_ON_TABLE) return;
    if (elev > FX_ONE) elev = FX_ONE;
    fx sp = fx_len(c->vx, c->vy);
    if (sp == 0) return;
    fx k = fx_div(fx_mul(-c->sz, fx_mul(elev, CURL_MAX)), sp);   /* -sz > 0: struck right of centre */
    c->rx += fx_mul(-c->vy, k);                                   /* (-vy, vx) / sp: right of travel on */
    c->ry += fx_mul(c->vx, k);                                    /* screen (y down)                    */
}

bool table_shoot(table_t *t, fx dir_x, fx dir_y, fx power) BANKED
{
    return table_shoot_spin(t, dir_x, dir_y, power, 0, SPIN_ROLL_TOP);
}

/* Cloth friction. While the ball slips (v != r) sliding friction pulls v and r together: v loses
 * SLIDE_DECEL per frame against the slip direction and r gains 2.5 x that (a solid ball), so the slip
 * closes at 3.5 x SLIDE_DECEL per frame and they meet 2/7 of the way from v's side. Once rolling, the
 * ordinary rolling resistance slows the ball and r follows v. */
static inline  void apply_friction(ball_t *b, bool roll_turn)
{
    if ((b->vx | b->vy | b->rx | b->ry | b->sz) == 0) return;      /* at rest */

    fx ux = b->vx - b->rx, uy = b->vy - b->ry;                      /* slip */
    if (ux != 0 || uy != 0) {
        fx us = fx_len(ux, uy);
        if (us <= SLIDE_END) {                                      /* slip ends this frame */
            b->vx -= fx_mul(ux, TWO_SEVENTHS);
            b->vy -= fx_mul(uy, TWO_SEVENTHS);
            b->rx = b->vx; b->ry = b->vy;
        } else {
            fx k = fx_div(SLIDE_DECEL, us);
            fx dx = fx_mul(ux, k), dy = fx_mul(uy, k);              /* SLIDE_DECEL along the slip */
            b->vx -= dx; b->vy -= dy;
            b->rx += times_2_5(dx); b->ry += times_2_5(dy);
        }
    } else {
        if (roll_turn) {                                            /* this ball's turn for rolling resistance */
            fx sp = fx_len(b->vx, b->vy);
            if (sp < STOP_SPEED) { b->vx = b->vy = b->rx = b->ry = b->sz = 0; return; }
            fx scale = fx_div(sp - FRICTION_DECEL * FRICTION_PERIOD, sp);
            if (scale < 0) scale = 0;
            b->vx = fx_mul(b->vx, scale);
            b->vy = fx_mul(b->vy, scale);
        }
        b->rx = b->vx; b->ry = b->vy;
    }

    if (b->sz > 0)      { b->sz -= SIDE_SPIN_DECAY; if (b->sz < 0) b->sz = 0; }
    else if (b->sz < 0) { b->sz += SIDE_SPIN_DECAY; if (b->sz > 0) b->sz = 0; }
}

static fx clamp_abs(fx v, fx lim) { return v > lim ? lim : (v < -lim ? -lim : v); }

/* Ball against ball, for a pair already known to overlap by more than the pre-filter's margin (the cheap
 * rejection tests run inline in table_step's pair loop). i < j, (dx, dy) = centre of j - centre of i. */
/* Ball id from a pointer into t->balls. On the 68000 ball_t is 30 bytes and pointer subtraction would
 * divide by 30 in a library call; the byte offset is 30 * id (<= 450), and offset * 2185 >> 16 is exactly
 * offset / 30 there (2185 / 65536 is just above 1/30). */
static inline int32_t ball_id(const table_t *t, const ball_t *b)
{
#ifdef __m68k__
    _Static_assert(sizeof(ball_t) == 30, "ball_t layout");
    return (int32_t)(FX_MULU((uint16_t)((const char *)b - (const char *)t->balls), 2185) >> 16);
#else
    return (int32_t)(b - t->balls);
#endif
}

/* edges_pass's "nothing changed" bits for the current table_step (see there); collide_hit clears the bits
 * of the two balls it moves. Only meaningful during one table_step call. */
static uint16_t step_same;
/* the whole-units half of a 16.16 value (little-endian Z80 / x86: the second 16-bit word) */
#define HI(v) (((const int16_t *)&(v))[1])
#ifdef __SDCC
void fx_add_sub4(fx *pos, const fx *vel);            /* z80math.s: *pos += *vel >> ps_shift (toward zero) */
extern uint8_t ps_shift;
uint8_t fx_nz2(const fx *v);                          /* (v[0] | v[1]) != 0 */
int8_t fx_cmp(const fx *a, const fx *b);              /* -1, 0, 1 */
#define MOVING(b) fx_nz2(&(b)->vx)
#else
uint8_t ps_shift;
static void fx_add_sub4(fx *pos, const fx *vel) { *pos += *vel < 0 ? -(fx)((uint32_t)-*vel >> ps_shift) : (fx)((uint32_t)*vel >> ps_shift); }
static int8_t fx_cmp(const fx *a, const fx *b) { return *a < *b ? -1 : *a > *b; }
static uint8_t fx_nz2(const fx *v) { return (v[0] | v[1]) != 0; }
#define MOVING(b) (((b)->vx | (b)->vy) != 0)
#endif
/* v / PHYS_SUBSTEPS (truncating toward zero) as shifts: SDCC calls a library divide otherwise */
#define SUBSH (PHYS_SUBSTEPS == 8 ? 3 : PHYS_SUBSTEPS == 4 ? 2 : PHYS_SUBSTEPS == 2 ? 1 : 0)
#define SUBDIV(v) ((v) < 0 ? -(fx)((uint32_t)-(v) >> SUBSH) : (fx)((uint32_t)(v) >> SUBSH))

phys_sound_t phys_sound;
uint16_t phys_touch[NUM_BALLS];

static void __attribute__((noinline)) collide_hit(table_t *t, ball_t *a, ball_t *b, fx dx, fx dy, fx rsum)
{
    fx dist = fx_len(dx, dy);
    if (dist >= rsum) return;
    step_same &= (uint16_t)~((1u << ball_id(t, a)) | (1u << ball_id(t, b)));

    fx nx, ny;   /* unit normal from a to b */
    if (dist == 0) { nx = FX_ONE; ny = 0; }
    else           { nx = fx_div(dx, dist); ny = fx_div(dy, dist); }

    /* Positional correction: push apart equally. */
    fx push = (rsum - dist) / 2;
    a->x -= fx_mul(nx, push); a->y -= fx_mul(ny, push);
    b->x += fx_mul(nx, push); b->y += fx_mul(ny, push);

    fx van = fx_mul(a->vx, nx) + fx_mul(a->vy, ny);
    fx vbn = fx_mul(b->vx, nx) + fx_mul(b->vy, ny);
    fx rel = van - vbn;                 /* > 0: approaching */
    if (rel <= 0) return;
    if (rel > phys_sound.ball_hit) phys_sound.ball_hit = rel;        /* sound hook only */
    {                                                                 /* contact hook only (mini games) */
        const int32_t ia = ball_id(t, a), ib = ball_id(t, b);
        phys_touch[ia] |= (uint16_t)(1u << ib); phys_touch[ib] |= (uint16_t)(1u << ia);
    }

    if (a == &t->balls[BALL_CUE] && t->ev.first_contact < 0) t->ev.first_contact = (int8_t)ball_id(t, b);

    /* Equal masses (the cue ball is slightly smaller but weighs the same in practice),
     * restitution e: each ball gets (1+e)/2 * rel along the normal. */
    fx p = fx_mul((FX_ONE + BALL_E) / 2, rel);
    a->vx -= fx_mul(p, nx); a->vy -= fx_mul(p, ny);
    b->vx += fx_mul(p, nx); b->vy += fx_mul(p, ny);

    /* Friction between the two surfaces: "throw", and spin passed from one ball to the other.
     * With t the tangent, the surfaces slip at u = (va - vb).t + sa + sb. A friction impulse g
     * (limited to BALL_FRIC x the normal impulse) moves a by -g and b by +g along t and turns both
     * balls by -2.5 g, which changes u by -7 g, so g = u / 7 would remove the slip altogether. */
    const fx tx = -ny, ty = nx;
    fx u = fx_mul(a->vx - b->vx, tx) + fx_mul(a->vy - b->vy, ty) + a->sz + b->sz;
    fx g = clamp_abs(fx_mul(u, ONE_SEVENTH), fx_mul(BALL_FRIC, p));
    a->vx -= fx_mul(g, tx); a->vy -= fx_mul(g, ty);
    b->vx += fx_mul(g, tx); b->vy += fx_mul(g, ty);
    a->sz -= times_2_5(g);  b->sz -= times_2_5(g);
}

/* A ball drops when its centre crosses the mouth line (the line joining the two noses). */
static bool in_pocket(fx x, fx y)
{
    fx u = x < TABLE_W / 2 ? x : TABLE_W - x;      /* distance to the nearer end cushion */
    fx v = y < TABLE_H / 2 ? y : TABLE_H - y;      /* distance to the nearer side cushion */
    if (u + v < CORNER_NOSE) return true;           /* corner: past the diagonal mouth line */
    if (fx_abs(x - TABLE_W / 2) < POCKET_MOUTH / 2 && (y < 0 || y > TABLE_H)) return true;  /* side */
    return false;
}

static void note_cushion(table_t *t, int32_t id)
{
    t->ev.cushion_mask |= (uint16_t)(1u << id);
    if (t->ev.first_contact >= 0)
        t->ev.cushion_after_contact_mask |= (uint16_t)(1u << id);
}

static fx clampfx(fx v, fx lo, fx hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* Circle against one cushion segment. Returns true on overlap and fills in the contact. */
static bool seg_contact(fx cx, fx cy, fx r, const seg_t *g, fx *px, fx *py, fx *nx, fx *ny, fx *dist)
{
    *px = clampfx(cx, g->x0, g->x1);
    *py = clampfx(cy, g->y0, g->y1);
    fx dx = cx - *px, dy = cy - *py;
    if (fx_abs(dx) >= r || fx_abs(dy) >= r) return false;
    *dist = fx_len(dx, dy);
    if (*dist >= r) return false;
    if (*dist == 0) {              /* centre exactly on the face: push inwards */
        if (g->y0 == g->y1) { *nx = 0; *ny = (g->y0 < TABLE_H / 2) ? FX_ONE : -FX_ONE; }
        else                { *ny = 0; *nx = (g->x0 < TABLE_W / 2) ? FX_ONE : -FX_ONE; }
    } else {
        *nx = fx_div(dx, *dist); *ny = fx_div(dy, *dist);
    }
    return true;
}

/* A ball near the edge: drop it if it has crossed a mouth line, otherwise bounce it off whatever cushion or
 * nose it overlaps. Returns 2 if it dropped, 1 if it was moved or bounced, 0 if nothing happened. Kept out
 * of line so the common loop in edges_pass stays small. */
static int32_t __attribute__((noinline)) edge_contact(table_t *t, int32_t i, ball_t *b, fx r)
{
    int32_t changed = 0;
    if (in_pocket(b->x, b->y)) {
        b->state = BALL_POTTED; b->vx = 0; b->vy = 0; b->rx = 0; b->ry = 0; b->sz = 0;
        t->ev.potted[t->ev.potted_count++] = (uint8_t)i;
        return 2;
    }
    if (!(b->x >= r && b->x <= TABLE_W - r && b->y >= r && b->y <= TABLE_H - r)) {
        for (uint8_t s = 0; s < 6; s++) {
            const seg_t *g = &cushions[s];
            fx px, py, nx, ny, dist;
            if (!seg_contact(b->x, b->y, r, g, &px, &py, &nx, &ny, &dist)) continue;
            fx push = r - dist;
            b->x += fx_mul(nx, push); b->y += fx_mul(ny, push);
            changed = 1;
            fx vn = fx_mul(b->vx, nx) + fx_mul(b->vy, ny);
            if (vn >= 0) continue;                      /* already moving away */
            if (-vn > phys_sound.cushion_hit) phys_sound.cushion_hit = -vn;   /* sound hook only */
            bool nose = (px == g->x0 || px == g->x1) && (py == g->y0 || py == g->y1);
            fx j = fx_mul(FX_ONE + (nose ? JAW_E : CUSHION_E), vn);
            b->vx -= fx_mul(j, nx); b->vy -= fx_mul(j, ny);

            /* Friction with the rubber. With t the tangent the contact slips at u = v.t - sz; an
             * impulse f along t changes u by 3.5 f, so f = -2/7 u would remove it (limited by
             * CUSHION_FRIC x the normal impulse, which is -j). It also turns the ball by -2.5 f. */
            const fx tx = -ny, ty = nx;
            fx u = fx_mul(b->vx, tx) + fx_mul(b->vy, ty) - b->sz;
            fx f = clamp_abs(-fx_mul(u, TWO_SEVENTHS), fx_mul(CUSHION_FRIC, -j));
            b->vx += fx_mul(f, tx); b->vy += fx_mul(f, ty);
            b->sz -= times_2_5(f);
            note_cushion(t, i);
        }
    }
    return changed;
}

/* One pass over the balls near the cushions: a ball that has crossed a mouth line drops, otherwise it
 * bounces off whatever cushion or nose it overlaps. A ball further from every edge than a corner
 * pocket's mouth is reach (CORNER_NOSE) can neither drop nor touch a cushion, so it is skipped.
 * *same (bit per ball id, kept by table_step for one frame): set when this check changed nothing for a
 * ball; table_step clears it whenever the ball moves or is in a collision. With the bit set the ball, its
 * velocity and its position are exactly what they were at that check, so it would change nothing again
 * and is skipped (its crossed-centre bit was already recorded then). */
/* whole units surely inside (CORNER_NOSE + 1, TABLE_W - CORNER_NOSE): CORNER_NOSE is 7.43 */
#define EDGE_IN_LO   9
#define EDGE_IN_HI_X 246          /* (TABLE_W - CORNER_NOSE is 248.57) */
#define EDGE_IN_HI_Y 118          /* (TABLE_H - CORNER_NOSE is 120.57) */
static void edges_pass(table_t *t, uint16_t *same)
{
    uint16_t crossed = t->ev.crossed_centre_mask, ok = *same;
    ball_t *b = t->balls;
    for (uint16_t i = 0, bit = 1; i < NUM_BALLS; i++, b++, bit <<= 1) {
        if (b->state != BALL_ON_TABLE || (ok & bit)) continue;
        const fx r = i == BALL_CUE ? CUE_R : BALL_R;
        /* x in (CORNER_NOSE, TABLE_W - CORNER_NOSE) and the same for y, one unsigned compare each (and first a
           look at the whole units: well inside, the exact test can only say "inside" too) */
        const int16_t hx = HI(b->x), hy = HI(b->y);
        if (!(hx >= EDGE_IN_LO && hx <= EDGE_IN_HI_X && hy >= EDGE_IN_LO && hy <= EDGE_IN_HI_Y) &&
            ((uint32_t)(b->x - (CORNER_NOSE + 1)) >= (uint32_t)(TABLE_W - 2 * CORNER_NOSE - 1) ||
             (uint32_t)(b->y - (CORNER_NOSE + 1)) >= (uint32_t)(TABLE_H - 2 * CORNER_NOSE - 1))) {
            int32_t c = edge_contact(t, i, b, r);
            if (c == 2) continue;
            if (c == 0) ok |= bit;
        } else ok |= bit;
        {   /* b->x + r < TABLE_W / 2, with a whole-units look first */
            const int16_t h = HI(b->x);
            if (h <= 123 || (h < 125 && b->x + r < TABLE_W / 2)) crossed |= bit;
        }
    }
    t->ev.crossed_centre_mask = crossed;
    *same = ok;
}

bool table_cushion_clear(fx x, fx y, fx r) BANKED
{
    if (in_pocket(x, y)) return false;
    for (uint8_t s = 0; s < 6; s++) {
        fx px, py, nx, ny, dist;
        if (seg_contact(x, y, r, &cushions[s], &px, &py, &nx, &ny, &dist)) return false;
    }
    return x >= 0 && x <= TABLE_W && y >= 0 && y <= TABLE_H;
}

/* ---- the substep loop ----
 * Speed notes (68000): every substep moves the balls, sorts them by x, sweeps for ball-ball contacts and
 * checks the edges, for up to 16 balls, four times a frame, so the per-ball bookkeeping costs as much as
 * the maths. The move loop also records the sort keys; the sort hands the sweep a pointer to each ball in
 * x order; the cheapest rejection tests run first and the rare work (collisions, cushions) is out of line. */

/* Keep t->ord sorted by x (balls off the table last). It is nearly sorted already from the last
 * substep, so this insertion sort does about one comparison per ball. key[id] is the ball's x, or
 * 0x7fffffff off the table; `on` balls are on the table. p[] gets a pointer to each, in sorted order. */
static void __attribute__((noinline)) sort_balls(table_t *t, ball_t **p, const fx *key, uint8_t on)
{
    uint8_t *o = t->ord;
    if (!t->ord_ok) { for (uint8_t i = 0; i < NUM_BALLS; i++) o[i] = (uint8_t)i; t->ord_ok = 1; }
    fx top = key[o[0]];                             /* largest key of the sorted part, o[0..a-1] */
    for (uint8_t a = 1; a < NUM_BALLS; a++) {
        uint8_t id = o[a];
        fx k = key[id];
        if (top <= k) { top = k; continue; }        /* already in place: the usual case */
        int8_t b = (int8_t)(a - 1);                           /* (after the insertion the largest is still top) */
        do { o[b + 1] = o[b]; b--; } while (b >= 0 && key[o[b]] > k);
        o[b + 1] = id;
    }
    static const uint16_t offs[NUM_BALLS] = {
#define O(i) (uint16_t)((i) * sizeof(ball_t))
        O(0), O(1), O(2), O(3), O(4), O(5), O(6), O(7), O(8), O(9), O(10), O(11), O(12), O(13), O(14), O(15)
#undef O
    };
    char *const base = (char *)t->balls;
    for (ball_t **const end = p + on; p < end; p++) *p = (ball_t *)(base + offs[*o++]);
}

/* Ball against ball for one substep: sweep along x (p[] is in x order), so each ball is only compared
 * with the few next to it, in the same order as always. A pair is handed to collide_hit in id order
 * (lower id first); the balls sit in one array, so id order is address order. */
static void __attribute__((noinline)) pairs_pass(table_t *t, ball_t **p, uint8_t on)
{
    ball_t *const cue = &t->balls[BALL_CUE];
    ball_t **const end = p + on;
    for (; p < end; p++) {
        ball_t *const bi = *p;
        const fx xi = bi->x;
        fx yi = bi->y;
        const int16_t xih = HI(bi->x);
        int16_t yih = HI(bi->y);
        bool mi = MOVING(bi);
        for (ball_t **q = p + 1; q < end; q++) {
            ball_t *const bj = *q;
            /* the same tests as before, each with a cheap 16-bit look at the whole units first (Z80): a gap of
             * 8 or more whole units is surely >= BALL_D (6.56), one of 5 or less surely not; only 6 and 7 need
             * the exact 32-bit test */
            {
                const int16_t gx = HI(bj->x) - xih;
                if (gx >= 8) break;                                /* everything after this is further away still */
                if (gx >= 6 && bj->x - xi >= BALL_D) break;
            }
            if (!mi && !MOVING(bj)) continue;                  /* two balls at rest cannot collide */
            {
                int16_t gy = HI(bj->y) - yih;
                if (gy < 0) gy = -gy;                              /* |floor(a) - floor(b)| is within 1 of |a - b| */
                if (gy >= 8) continue;
                if (gy >= 6) { fx ady = bj->y - yi; if (ady < 0) ady = -ady; if (ady >= BALL_D) continue; }
            }
            fx dy = bj->y - yi;
            ball_t *lo = bi, *hi = bj;
            fx dx = bj->x - bi->x;
            if (bj < bi) { lo = bj; hi = bi; dx = -dx; dy = -dy; }
            const fx rsum = lo == cue ? CUE_R + BALL_R : BALL_D;
            if (fx_abs(dx) >= rsum || fx_abs(dy) >= rsum) continue;
            {   /* cheap pre-filter: a squared distance in 1/256-unit steps (two 16x16 multiplies) rejects every
                 * pair that is not overlapping by more than about 0.01 of a pixel - near misses and balls resting
                 * against each other - so the square root in collide_hit only runs for real collisions */
                const int16_t sx = (int16_t)(dx >> 8), sy = (int16_t)(dy >> 8), sr = (int16_t)((rsum >> 8) - 2);
                const int32_t q2x = muls16(sx, sx), q2y = muls16(sy, sy), r2 = muls16(sr, sr);
                if (q2x + q2y >= r2) continue;
            }
            collide_hit(t, lo, hi, dx, dy, rsum);
            mi = MOVING(bi);
            yi = bi->y; yih = HI(bi->y);                       /* (collide_hit may have moved bi; x stays as it was) */
        }
    }
}


/* substeps for this frame: 4 if any ball is moving 4 or more units a frame along x or y, 2 for 2 or more,
 * else 1 (so a substep moves a ball less than 3 units, as PHYS_SUBSTEPS does for the fastest possible ball) */
static uint8_t substeps_needed(const ball_t *b)
{
    uint8_t n = 1;
    for (uint8_t i = 0; i < NUM_BALLS; i++, b++) {
        if (b->state != BALL_ON_TABLE) continue;
        int16_t hx = HI(b->vx), hy = HI(b->vy);
        if (hx < 0) hx = -hx - 1;                         /* whole units of |v| (floor), from below */
        if (hy < 0) hy = -hy - 1;
        const int16_t h = hx > hy ? hx : hy;
        if (h >= 4) return 4;
        if (h >= 2) n = 2;
    }
    return n;
}

#ifdef __SDCC
/* ---- the Z80 substep (z80phys.s does the sweeps; this C does the rare exact work) ---- */
ball_t *ps_balls;
uint8_t *ps_ord;
ball_t *ps_p[NUM_BALLS];
ball_t *ps_bp[NUM_BALLS];              /* &balls[i] */
uint8_t ps_on;
uint16_t ps_same;
extern uint8_t ps_shift;                /* z80math.s */
static table_t *ps_t;
void ps_move(void);
void ps_sort(void);
void ps_pairs(void);

uint16_t ps_eok, ps_ecross;
void ps_edges(void);
/* edges_pass's body for ball i, near the edge (ps_edges in z80phys.s skips the balls well inside) */
void ps_edge(uint8_t i)
{
    ball_t *b = &ps_t->balls[i];
    const uint16_t bit = (uint16_t)(1u << i);
    const fx r = i == BALL_CUE ? CUE_R : BALL_R;
    if ((uint32_t)(b->x - (CORNER_NOSE + 1)) >= (uint32_t)(TABLE_W - 2 * CORNER_NOSE - 1) ||
        (uint32_t)(b->y - (CORNER_NOSE + 1)) >= (uint32_t)(TABLE_H - 2 * CORNER_NOSE - 1)) {
        int32_t c = edge_contact(ps_t, i, b, r);
        if (c == 2) return;
        if (c == 0) ps_eok |= bit;
    } else ps_eok |= bit;
    if (b->x + r < TABLE_W / 2) ps_ecross |= bit;
}
/* the crossed-centre test alone, for a ball well inside */
void ps_cross(uint8_t i)
{
    const ball_t *b = &ps_t->balls[i];
    if (b->x + (i == BALL_CUE ? CUE_R : BALL_R) < TABLE_W / 2) ps_ecross |= (uint16_t)(1u << i);
}

/* pairs_pass's inner loop body for bi (earlier in x order) and bj: 2 = break, 1 = collide_hit ran, 0 = next */
uint8_t ps_pair(ball_t *bi, ball_t *bj)
{
    if (bj->x - bi->x >= BALL_D) return 2;
    if (!MOVING(bi) && !MOVING(bj)) return 0;
    fx dy = bj->y - bi->y;
    {
        fx ady = dy < 0 ? -dy : dy;
        if (ady >= BALL_D) return 0;
    }
    ball_t *lo = bi, *hi = bj;
    fx dx = bj->x - bi->x;
    if (bj < bi) { lo = bj; hi = bi; dx = -dx; dy = -dy; }
    const fx rsum = lo == &ps_t->balls[BALL_CUE] ? CUE_R + BALL_R : BALL_D;
    if (fx_abs(dx) >= rsum || fx_abs(dy) >= rsum) return 0;
    {
        const int16_t sx = (int16_t)(dx >> 8), sy = (int16_t)(dy >> 8), sr = (int16_t)((rsum >> 8) - 2);
        const int32_t q2x = muls16(sx, sx), q2y = muls16(sy, sy), r2 = muls16(sr, sr);
        if (q2x + q2y >= r2) return 0;
    }
    collide_hit(ps_t, lo, hi, dx, dy, rsum);
    return 1;
}
#endif

void table_step(table_t *t) BANKED
{
    ball_t *const bl = t->balls;
    uint32_t f = ++t->frame;
    for (uint8_t i = 0; i < NUM_BALLS; i++) {
        ball_t *b = &bl[i];
        if (b->state == BALL_ON_TABLE && (MOVING(b) || fx_nz2(&b->rx) || b->sz != 0))   /* (at rest: nothing to do) */
            apply_friction(b, (((uint8_t)f + i) & (FRICTION_PERIOD - 1)) == 0);
    }

    uint16_t same = 0;                                /* see edges_pass */
    /* Master System: as many substeps as the fastest ball needs, not always PHYS_SUBSTEPS. The substeps are
     * there so no ball moves more than about 3 units in one (nothing tunnels through a ball or a cushion);
     * a slow ball keeps that with fewer, and most of a shot is slow balls. Both consoles in a game run the
     * same ROM, so this stays exact between them (it differs from the Mega Drive's physics). */
    uint8_t nsub = substeps_needed(bl);
    ps_shift = nsub == 4 ? 2 : nsub == 2 ? 1 : 0;
#ifdef __SDCC
    if (ps_t != t) { ps_t = t; for (uint8_t i = 0; i < NUM_BALLS; i++) ps_bp[i] = &bl[i]; }
    ps_balls = bl; ps_ord = t->ord;
    if (!t->ord_ok) { for (uint8_t i = 0; i < NUM_BALLS; i++) t->ord[i] = i; t->ord_ok = 1; }
    for (uint8_t s = 0; s < nsub; s++) {
        ps_same = same;
        ps_move();
        ps_sort();
        step_same = ps_same;
        ps_pairs();
        ps_eok = step_same; ps_ecross = t->ev.crossed_centre_mask;
        ps_edges();
        t->ev.crossed_centre_mask = ps_ecross; same = ps_eok;
    }
    return;
#endif
    for (uint8_t s = 0; s < nsub; s++) {
        fx key[NUM_BALLS];                            /* sort keys: x, balls off the table last */
        uint8_t on = 0;
        ball_t *b = bl;
        for (uint16_t i = 0, bit = 1; i < NUM_BALLS; i++, b++, bit <<= 1) {
            if (b->state != BALL_ON_TABLE) { key[i] = 0x7fffffff; continue; }
            if (MOVING(b)) {
                fx_add_sub4(&b->x, &b->vx);           /* x += vx / PHYS_SUBSTEPS, truncating */
                fx_add_sub4(&b->y, &b->vy);
                same &= (uint16_t)~bit;
            }
            key[i] = b->x; on++;
        }
        ball_t *p[NUM_BALLS];
        sort_balls(t, p, key, on);
        step_same = same;
        pairs_pass(t, p, on);
        same = step_same;
        edges_pass(t, &same);
    }
}

bool table_is_moving(const table_t *t) BANKED
{
    for (uint8_t i = 0; i < NUM_BALLS; i++)
        if (t->balls[i].state == BALL_ON_TABLE && (t->balls[i].vx || t->balls[i].vy || t->balls[i].rx || t->balls[i].ry))
            return true;
    return false;
}
