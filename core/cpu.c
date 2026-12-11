#include "cpu.h"
#include "aim.h"

/* Aiming error: the direction is nudged sideways by up to +-aim_jitter (radians) after the aim has been
 * corrected (see the aim correction below). A cue-ball error grows several times over by the time the object
 * ball reaches the pocket, so the values are small. Measured on a spread of open pots (tests): pro about
 * 87% potted, normal about 78%, easy about 50%. (Until 27/11/2026 the error was rounded to nothing on
 * normal and pro, and the uncorrected aim missed about 4 pots in 10 anyway.) */
#ifndef CPU_AIM_JITTER
#define CPU_AIM_JITTER FX_FROM_FLOAT(0.003)
#endif
static fx aim_jitter = CPU_AIM_JITTER;

static bool pro_level;
static bool no_test_level;                    /* (Master System) no test shot at this level */

void cpu_set_level(int32_t level)
{
    aim_jitter = level <= CPU_BEGINNER ? FX_FROM_FLOAT(0.008) : level == CPU_EASY ? CPU_AIM_JITTER : FX_FROM_FLOAT(0.0008);
    pro_level = level >= CPU_PRO;
    no_test_level = level <= CPU_BEGINNER;
}

#define CPU_MIN_COS    FX_FROM_FLOAT(0.30)       /* sharpest cut it will try (about 72 degrees) */

/* Line tests run on plain integers in 1/16 pixel (table 4096 x 2048 units): every product fits in
 * 32 bits, and none of it needs 64-bit maths or a division. */
#define Q(v) ((int32_t)((v) >> 12))

typedef struct { int32_t ax, ay, bx, by, len; } segq_t;

static void seg_set(segq_t *s, int32_t ax, int32_t ay, int32_t bx, int32_t by)
{
    int32_t dx = bx - ax, dy = by - ay;
    s->ax = ax; s->ay = ay; s->bx = bx; s->by = by;
    s->len = (int32_t)fx_isqrt32((uint32_t)(dx * dx + dy * dy));
}

/* Does a ball centred at (px,py) come closer than r to the segment? */
static bool seg_hits(const segq_t *s, int32_t px, int32_t py, int32_t r)
{
    int32_t minx = s->ax < s->bx ? s->ax : s->bx, maxx = s->ax < s->bx ? s->bx : s->ax;
    int32_t miny = s->ay < s->by ? s->ay : s->by, maxy = s->ay < s->by ? s->by : s->ay;
    if (px < minx - r || px > maxx + r || py < miny - r || py > maxy + r) return false;   /* cheap reject */
    int32_t ex = px - s->ax, ey = py - s->ay;
    if (ex * ex + ey * ey < r * r) return true;
    int32_t fx2 = px - s->bx, fy2 = py - s->by;
    if (fx2 * fx2 + fy2 * fy2 < r * r) return true;
    int32_t dx = s->bx - s->ax, dy = s->by - s->ay;
    int32_t along = dx * ex + dy * ey;
    if (along <= 0 || along >= dx * dx + dy * dy) return false;
    int32_t cross = dx * ey - dy * ex;
    if (cross < 0) cross = -cross;
    return cross < r * s->len;
}

/* Is any ball (other than the cue ball and `skip`) in the way of the segment? */
static bool path_blocked(const table_t *t, const segq_t *s, int32_t skip, int32_t r)
{
    for (int16_t i = 1; i < NUM_BALLS; i++) {
        const ball_t *b = &t->balls[i];
        if (i == skip || b->state != BALL_ON_TABLE) continue;
        if (seg_hits(s, Q(b->x), Q(b->y), r)) return true;
    }
    return false;
}

static uint32_t rnd(cpu_t *c)
{
    c->rng = c->rng * 1664525u + 1013904223u;
    return c->rng >> 8;
}

/* A random sideways nudge in -CPU_AIM_JITTER..+CPU_AIM_JITTER, applied to the direction. */
static void jitter_dir(cpu_t *c, fx *dx, fx *dy)
{
    fx e = (fx)(((int32_t)(rnd(c) % 2001u) - 1000) * aim_jitter / 1000);   /* (aim_jitter / 1000 alone rounded to 0) */
    fx nx = *dx - fx_mul(*dy, e);
    fx ny = *dy + fx_mul(*dx, e);
    *dx = nx; *dy = ny;
}

/* Pocket aim points: a little inside each mouth. */
static void pocket_point(int32_t p, fx *x, fx *y)
{
    const fx k = CORNER_NOSE / 3;
    switch (p) {
    case 0: *x = k;           *y = k;           break;
    case 1: *x = TABLE_W - k; *y = k;           break;
    case 2: *x = k;           *y = TABLE_H - k; break;
    case 3: *x = TABLE_W - k; *y = TABLE_H - k; break;
    case 4: *x = TABLE_W / 2; *y = -FX_ONE;     break;
    default:*x = TABLE_W / 2; *y = TABLE_H + FX_ONE; break;
    }
}

void cpu_place(const table_t *t, fx *x, fx *y)
{
    rules_default_cue_pos(t, x, y);
}

void cpu_begin_custom(cpu_t *c, const table_t *t, uint16_t legal, uint8_t pockets, uint16_t prefer,
                      uint16_t avoid, bool is_break, fx bx, fx by, uint32_t seed)
{
    c->n_targets = 0; c->step = 0; c->done = false;
    c->have_pot = c->have_fb = false;
    c->pot_score = c->fb_score = 0;
    c->rng = seed * 2654435761u + 12345u;
    c->pocket_mask = pockets; c->prefer_mask = prefer; c->avoid_mask = avoid;
    c->pot_id = c->fb_id = -1;
    c->pot_pocket = -1;
    c->kicks = false;
    c->dry = 0;
    c->ps = 0; c->learn = 0; c->kind = 0;
    c->is_break = is_break; c->pro = pro_level; c->no_test = no_test_level; c->push_ok = false;
    c->pot.elev = 0; c->pot.push = false; c->fb.elev = 0; c->fb.push = false;

    const ball_t *cue = &t->balls[BALL_CUE];
    if (is_break) {                          /* the break: full power at the apex of the rack */
        fx dx = bx - cue->x, dy = by - cue->y;
        jitter_dir(c, &dx, &dy);
        c->pot.dx = dx; c->pot.dy = dy; c->pot.power = FX_ONE;
        c->pot.side = 0; c->pot.top = SPIN_ROLL_TOP;
        c->have_pot = true;
        c->steps_total = 0; c->done = true;
        return;
    }
    for (int16_t id = 1; id < NUM_BALLS && c->n_targets < CPU_MAX_TARGETS; id++)
        if (legal & (1u << id)) c->targets[c->n_targets++] = (uint8_t)id;
    c->steps_total = c->n_targets * (CPU_POCKETS + 1);   /* every ball/pocket pair, then a safety look at every ball */
    if (c->steps_total == 0) c->done = true;
}

void cpu_begin(cpu_t *c, const match_t *m, const table_t *t, uint32_t seed)
{
    uint16_t legal = 0;
    if (!m->is_break)
        for (int16_t id = 1; id < NUM_BALLS; id++)
            if (rules_legal_target(m, t, id)) legal |= (uint16_t)(1u << id);
    cpu_begin_custom(c, t, legal, 0x3F, 0, 0, m->is_break, RACK_APEX_X, TABLE_H / 2, seed);
}

void cpu_enable_kicks(cpu_t *c) { c->kicks = true; }
void cpu_set_learn(cpu_t *c, cpu_learn_t *learn) { c->learn = learn; }
void cpu_allow_push(cpu_t *c, bool allowed) { c->push_ok = allowed && c->pro && !c->is_break; }
void cpu_set_dry(cpu_t *c, int32_t dry_shots) { c->dry = (uint8_t)(dry_shots > 255 ? 255 : dry_shots < 0 ? 0 : dry_shots); }

int32_t cpu_target(const cpu_t *c)
{
    return c->have_pot ? c->pot_id : c->have_fb ? c->fb_id : -1;
}

int32_t cpu_target_pocket(const cpu_t *c) { return c->have_pot ? c->pot_pocket : -1; }

/* Power steps of 1/8 of full speed. Short shots are played softly so the cue ball stays near. */
static fx pick_power(int32_t total_px)
{
    int32_t n = 2 + total_px / 150;
    if (n > 5) n = 5;
    return (fx)n * 8192;
}

/* Direct pot of ball `id` into `pocket`: the cue ball's aim at the ghost ball and the pot's score (straight
 * and short is best), or POT_NONE. With `cue_blocked` set, a ball in the cue ball's way is allowed (and
 * reported there) - PRO looks at those for a curl. */
#define POT_NONE (-1000000)
static int32_t pot_geom2(const table_t *t, int32_t id, int32_t pocket, uint8_t pockets, uint16_t avoid, pot_geom_t *g, bool *cue_blocked)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    fx px, py;
    if (!(pockets & (1u << pocket)) || (avoid & (1u << id)) || o->state != BALL_ON_TABLE) return POT_NONE;
    pocket_point(pocket, &px, &py);

    fx dx = px - o->x, dy = py - o->y;
    fx len = fx_len(dx, dy);
    if (len == 0) return POT_NONE;
    fx ux = fx_div(dx, len), uy = fx_div(dy, len);

    /* ghost ball: one ball-plus-cue-ball spacing behind the object ball, on the pocket line */
    const fx gap = BALL_R + CUE_R;
    fx gx = o->x - fx_mul(ux, gap), gy = o->y - fx_mul(uy, gap);

    fx vx = gx - cue->x, vy = gy - cue->y;
    fx clen = fx_len(vx, vy);
    if (clen == 0) return POT_NONE;
    fx cosv = fx_div(fx_mul(vx, ux) + fx_mul(vy, uy), clen);     /* 1 = straight in, 0 = 90 degree cut */
    if (cosv < CPU_MIN_COS) return POT_NONE;
    if (!table_cushion_clear(gx, gy, CUE_R)) return POT_NONE;

    segq_t s;
    seg_set(&s, Q(o->x), Q(o->y), Q(px), Q(py));
    if (path_blocked(t, &s, id, Q(BALL_D) + 12)) return POT_NONE;      /* object ball's way to the pocket */
    seg_set(&s, Q(cue->x), Q(cue->y), Q(gx), Q(gy));
    const bool blocked = path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12);   /* cue ball's way to the ghost ball */
    if (cue_blocked) *cue_blocked = blocked;
    else if (blocked) return POT_NONE;

    g->vx = vx; g->vy = vy; g->px = px; g->py = py; g->cosv = cosv;
    g->total_px = (int32_t)((clen + len) >> 16);
    return (int32_t)(cosv >> 7) - g->total_px / 2;
}
static int32_t pot_geom(const table_t *t, int32_t id, int32_t pocket, uint8_t pockets, uint16_t avoid, pot_geom_t *g)
{
    return pot_geom2(t, id, pocket, pockets, avoid, g, (bool *)0);
}

static void think_pot(cpu_t *c, const table_t *t, int32_t id, int32_t pocket)
{
    pot_geom_t g;
    int32_t score = pot_geom(t, id, pocket, c->pocket_mask, c->avoid_mask, &g);
    if (score == POT_NONE) return;
    if (c->prefer_mask & (1u << id)) score += 400;
    if (c->have_pot && score <= c->pot_score) return;

    c->have_pot = true; c->pot_score = score; c->pot_id = (int8_t)id; c->pot_pocket = (int8_t)pocket;
    c->pot.dx = g.vx; c->pot.dy = g.vy;
    c->pot_ux = g.vx; c->pot_uy = g.vy;                 /* the aim is corrected, then the error added */
    c->want_x = g.px; c->want_y = g.py;
    c->pot.power = pick_power(g.total_px);
    c->pot.side = 0; c->pot.top = SPIN_ROLL_TOP;
    if (c->kicks && g.cosv > FX_FROM_FLOAT(0.94)) c->pot.top = -FX_FROM_FLOAT(0.1);   /* nearly straight: stun, don't follow in */
}

/* One-cushion kick at a hidden ball: aim at the ball's mirror image in a cushion line (the cue ball's
 * centre turns at one radius from the cushion). Ignores spin and cushion friction, as a club player would. */
static bool try_kick(const table_t *t, int32_t id, int32_t *best, fx *kx, fx *ky)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    bool found = false;
    for (int16_t k = 0; k < 4; k++) {
        fx mx = o->x, my = o->y, line;
        if (k == 0)      { line = CUE_R;           mx = 2 * line - o->x; }
        else if (k == 1) { line = TABLE_W - CUE_R; mx = 2 * line - o->x; }
        else if (k == 2) { line = CUE_R;           my = 2 * line - o->y; }
        else             { line = TABLE_H - CUE_R; my = 2 * line - o->y; }
        fx dx = mx - cue->x, dy = my - cue->y;
        fx bx, by;                                     /* where the cue ball meets the cushion */
        if (k < 2) { if (dx == 0) continue; bx = line; by = cue->y + fx_div(fx_mul(dy, line - cue->x), dx); }
        else       { if (dy == 0) continue; by = line; bx = cue->x + fx_div(fx_mul(dx, line - cue->y), dy); }
        if (k < 2 && (by < CORNER_NOSE + CUE_R || by > TABLE_H - CORNER_NOSE - CUE_R)) continue;
        if (k >= 2 && (bx < CORNER_NOSE + CUE_R || bx > TABLE_W - CORNER_NOSE - CUE_R ||
                       fx_abs(bx - TABLE_W / 2) < POCKET_MOUTH)) continue;
        segq_t s;
        seg_set(&s, Q(cue->x), Q(cue->y), Q(bx), Q(by));
        if (path_blocked(t, &s, -1, Q(CUE_R + BALL_R) + 12)) continue;
        fx ll = fx_len(o->x - bx, o->y - by);
        if (ll <= BALL_R + CUE_R) continue;
        fx sh = fx_div(BALL_R + CUE_R, ll);              /* stop at the contact point */
        seg_set(&s, Q(bx), Q(by), Q(o->x - fx_mul(o->x - bx, sh)), Q(o->y - fx_mul(o->y - by, sh)));
        if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) continue;
        int32_t len = (int32_t)(fx_len(dx, dy) >> 16);
        if (*best <= -len - 500) continue;
        *best = -len - 500; *kx = dx; *ky = dy; found = true;
    }
    return found;
}

#define CPU_DRY_BREAKUP 6                     /* shots without a pot before safeties turn into break-up shots */

static void think_safe(cpu_t *c, const table_t *t, int32_t id)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    fx vx = o->x - cue->x, vy = o->y - cue->y;
    fx len = fx_len(vx, vy);
    if (len == 0) return;
    segq_t s;
    seg_set(&s, Q(cue->x), Q(cue->y), Q(o->x), Q(o->y));
    int32_t score = -(int32_t)(len >> 16);
    fx power = (fx)3 * 8192;
    if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) {
        score -= 1000;                                   /* another ball would be hit first */
        int32_t kb = score; fx kx = 0, ky = 0;
        if (c->kicks && try_kick(t, id, &kb, &kx, &ky)) {
            score = kb; vx = kx; vy = ky;
            int32_t n = 3 + (int32_t)(fx_len(kx, ky) >> 16) / 110;
            power = (fx)(n > 6 ? 6 : n) * 8192;
        }
    }
    if (c->have_fb && score <= c->fb_score) return;
    c->have_fb = true; c->fb_score = score; c->fb_id = (int8_t)id;
    c->fb.dx = vx; c->fb.dy = vy;
    jitter_dir(c, &c->fb.dx, &c->fb.dy);
    if (c->kicks && power == (fx)3 * 8192) {          /* vary the touch so two CPUs never loop on the same safety */
        int32_t n = 2 + (int32_t)(len >> 16) / 90 + (int32_t)(rnd(c) % 2u);
        power = (fx)(n > 6 ? 6 : n) * 8192;
    }
    c->fb.power = power;
    c->fb.side = 0; c->fb.top = SPIN_ROLL_TOP;
    if (c->kicks && c->dry >= CPU_DRY_BREAKUP && score > -1000) {
        /* nothing has gone in for a while: a break-up shot. Hit the ball off-centre (a third to two thirds
           of a ball to one side, either side), firmer the longer it has been, with a touch of side, so the
           balls move somewhere new instead of the same touch coming back to the same spot. */
        const fx reach = BALL_R + CUE_R;
        fx f = (fx)(21845 + (int32_t)(rnd(c) % 21846u));          /* 1/3 .. 2/3 */
        if (rnd(c) & 1) f = -f;
        fx ux = fx_div(o->x - cue->x, len), uy = fx_div(o->y - cue->y, len);
        fx ax = 0, ay = 0;
        bool clear = false;
        for (int16_t side = 0; side < 2 && !clear; side++, f = -f) {   /* the other side if this one is blocked */
            fx off = fx_mul(reach, f);
            ax = o->x - fx_mul(uy, off) - cue->x; ay = o->y + fx_mul(ux, off) - cue->y;
            seg_set(&s, Q(cue->x), Q(cue->y), Q(cue->x + ax), Q(cue->y + ay));
            clear = !path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12);
        }
        if (clear) {
            c->fb.dx = ax; c->fb.dy = ay;
            int32_t n = 4 + (c->dry - CPU_DRY_BREAKUP) / 4 + (int32_t)(rnd(c) % 2u);
            c->fb.power = (fx)(n > 7 ? 7 : n) * 8192;
            c->fb.side = (fx)((int32_t)(rnd(c) % 13107u) - 6553);   /* -0.1 .. +0.1 */
            c->fb.top = 0;
        }
    } else if (c->kicks && c->dry >= CPU_DRY_BREAKUP && score > -2000) {
        /* the ball is hidden and the same kick keeps coming back: kick it harder each time, with some side */
        int32_t n = 5 + (c->dry - CPU_DRY_BREAKUP) / 4 + (int32_t)(rnd(c) % 2u);
        c->fb.power = (fx)(n > 7 ? 7 : n) * 8192;
        c->fb.side = (fx)((int32_t)(rnd(c) % 19661u) - 9830);       /* -0.15 .. +0.15 */
    }
}

/* ======================================================================================== one test, then learn
 * Before every shot the CPU gets ONE test: the shot it has chosen, played on a scratch copy of the table
 * (c->sim), a few simulated frames per cpu_think call so the game keeps running. It can't keep trying
 * aims until one works; it has to learn from that single go, as a player learns from experience:
 *
 *  - Its first aim is the ghost-ball line turned by what it has learned so far about how far such shots
 *    come off line (throw, and the slight overlap at which the physics registers a contact): a bias per
 *    kind of shot (cut angle x pace x spin, cpu_learn_t), kept with a CPU save between games.
 *  - The test shows how far off the object ball really went. The CPU turns its aim once by that much
 *    (through the ghost-ball geometry: a turn of the cue moves the contact point, which turns the object
 *    ball by G = 1 + d / ((R1 + R2) cos cut) times as much), plays that, and folds what it saw into the
 *    bias for next time.
 *  - PRO plays its test out to the end. If the cue ball went in, it changes the spin for the real shot
 *    (without testing again). PRO chooses position by reading the cue ball's path after contact - the
 *    tangent line, bent forward by follow or back by screw - and plans a curl from the same curve the aim
 *    guide shows a person, a bank from the cushion's mirror image; each then gets the one test. */
#define REF_BALL_FRAMES     10             /* per cpu_think call: simulated frames x moving balls (the real table is at rest) */
#define REF_MAX_FRAMES      300            /* a test whose cue ball takes longer than this to reach the ball is given up */
#if defined(__SDCC) || defined(NPS_SMS)
#define REST_MAX_FRAMES     120            /* Master System: its physics is several times slower, so a test is cut shorter */
#else
#define REST_MAX_FRAMES     300            /* a played-out test stops here even if something still rolls */
#endif
#define LEARN_UNIT          1024           /* learned biases are kept in 1/1024 radian */
#define CURL_POWER          FX_FROM_FLOAT(0.45)
#define CURL_SIDE           FX_FROM_FLOAT(0.5)
#define CURL_CHORDS         8
#define CPU_TWO_SEVENTHS    ((fx)18725)    /* 65536 x 2/7, as physics.c */

static fx elev_of(uint8_t e) { return (fx)e * (FX_ONE / 4); }   /* as main.c's elev_fx (4 cue levels) */

static void turn_dir(fx *dx, fx *dy, fx a)  /* small-angle turn of a direction (as jitter_dir) */
{
    fx nx = *dx - fx_mul(*dy, a), ny = *dy + fx_mul(*dx, a);
    *dx = nx; *dy = ny;
}

/* -- what it has learned: a bias for each kind of shot -- */
static int32_t learn_slot(fx cosv, fx power, fx top)
{
    int32_t cut = cosv > FX_FROM_FLOAT(0.985) ? 0 : cosv > FX_FROM_FLOAT(0.94) ? 1 : cosv > FX_FROM_FLOAT(0.866) ? 2 :
              cosv > FX_FROM_FLOAT(0.707) ? 3 : cosv > FX_FROM_FLOAT(0.5) ? 4 : 5;     /* <10, 20, 30, 45, 60, more degrees */
    int32_t pace = power < FX_FROM_FLOAT(0.3) ? 0 : power < FX_FROM_FLOAT(0.5) ? 1 : 2;
    int32_t spin = top >= SPIN_ROLL_TOP ? 0 : top >= 0 ? 1 : 2;                                /* follow, stun, screw */
    return (cut * 3 + pace) * 3 + spin;
}
/* biases are learned as "thin" (+) or "thick" (-) whichever way the ball is cut: cut_sign turns them round */
static fx learned_bias(const cpu_t *c, int32_t slot)
{
    return c->learn ? (fx)c->learn->bias[slot] * (FX_ONE / LEARN_UNIT) * c->cut_sign : 0;
}
/* fold one observed bias into the slot: quickly at first, then steadier */
static void learn_from(cpu_t *c, int32_t slot, fx seen)
{
    if (!c->learn) return;
    cpu_learn_t *L = c->learn;
    int32_t v = (int32_t)(seen / (FX_ONE / LEARN_UNIT)) * c->cut_sign;
    if (v > 127) v = 127;
    if (v < -127) v = -127;
    int32_t n = L->n[slot];
    int32_t w = n < 1 ? 1 : n < 3 ? 2 : 4;                 /* weight of the new sighting: 1, 1/2, 1/4 */
    int32_t b = L->bias[slot] + (v - L->bias[slot]) / w;
    L->bias[slot] = (int8_t)(b > 127 ? 127 : b < -127 ? -127 : b);
    if (n < 255) L->n[slot] = (uint8_t)(n + 1);
}

/* how much the object ball turns per radian the cue turns, for a cue ball d away from contact at cut cosv:
 * the cue's own turn, less the contact point moving across by d per radian (negative: turning the cue
 * one way sends the object ball the other) */
static fx turn_gain(fx d, fx cosv)
{
    fx k = fx_mul(BALL_R + CUE_R, cosv < FX_FROM_FLOAT(0.2) ? FX_FROM_FLOAT(0.2) : cosv);
    return FX_ONE - fx_div(d, k);
}

/* -- the test -- */
enum { TR_CONTACT, TR_REST };
static void trial_start(cpu_t *c, const table_t *t, fx ang, uint8_t kind)
{
    const cpu_plan_t *p = &c->pl;
    c->sim = *t;
    if (kind == TR_CONTACT && !p->all_balls)
        for (int16_t i = 1; i < NUM_BALLS; i++) if (i != p->id) c->sim.balls[i].state = BALL_POTTED;
    fx dx = p->ux, dy = p->uy;
    turn_dir(&dx, &dy, ang);
    table_shoot_spin(&c->sim, dx, dy, p->power, p->side, p->top);
    if (p->elev) table_shot_curl(&c->sim, elev_of(p->elev));
    c->tr_kind = kind; c->tr_frames = 0; c->tr_hit = -1; c->tr_err = 0;
}

/* a played-out test can stop once the cue ball and the plan's ball have stopped (or dropped) */
static bool ball_still(const ball_t *b) { return b->state != BALL_ON_TABLE || (b->vx | b->vy) == 0; }

/* true when the test is over. tr_hit = the first ball the cue ball met (-1 none), tr_err the object ball's
 * direction error at that moment (the sine of the angle from the plan's aim point to its path). TR_REST
 * then carries on until things stop: c->sim is the outcome. */
static bool trial_run(cpu_t *c)
{
    phys_sound_t keep; keep = phys_sound;          /* a test makes no noise */
    bool fin = false;
    int32_t moving = 0;                                /* keep the work per call about even */
    for (int16_t i = 0; i < NUM_BALLS; i++) { const ball_t *b = &c->sim.balls[i]; if (b->state == BALL_ON_TABLE && (b->vx | b->vy)) moving++; }
    const int32_t frames = moving <= 1 ? REF_BALL_FRAMES : REF_BALL_FRAMES / moving;
    for (int32_t f = 0; f < (frames < 1 ? 1 : frames) && !fin; f++) {
        table_step(&c->sim);
        c->tr_frames++;
        if (c->tr_hit < 0 && c->sim.ev.first_contact >= 0) {
            c->tr_hit = c->sim.ev.first_contact;
            const ball_t *o = &c->sim.balls[c->pl.id < 0 ? 0 : c->pl.id];
            if (c->pl.id >= 0 && c->tr_hit == c->pl.id) {
                fx wx = c->pl.want_x - o->x, wy = c->pl.want_y - o->y;
                fx wl = fx_len(wx, wy), vl = fx_len(o->vx, o->vy);
                if (wl && vl) c->tr_err = fx_mul(fx_div(wx, wl), fx_div(o->vy, vl)) - fx_mul(fx_div(wy, wl), fx_div(o->vx, vl));
                else c->tr_hit = -2;
            }
            if (c->tr_kind == TR_CONTACT) fin = true;
        }
        if (fin) break;
        if (c->tr_kind == TR_REST && ball_still(&c->sim.balls[BALL_CUE]) && (c->pl.id < 0 || ball_still(&c->sim.balls[c->pl.id]))) fin = true;
        else if (!table_is_moving(&c->sim) || c->tr_frames >= (c->tr_kind == TR_CONTACT ? REF_MAX_FRAMES : REST_MAX_FRAMES)) fin = true;
    }
    phys_sound = keep;
    return fin;
}

/* -- reading the table (PRO): where the cue ball goes after the pot, and what that leaves -- */
#define LEAVE_NONE (-100000)

/* the best direct pot from the cue ball at (x, y), with `gone` off the table */
static int32_t leave_from(cpu_t *c, const table_t *t, int32_t gone, fx x, fx y)
{
    c->sim = *t;
    if (gone > 0) c->sim.balls[gone].state = BALL_POTTED;
    c->sim.balls[BALL_CUE].x = x; c->sim.balls[BALL_CUE].y = y;
    int32_t best = LEAVE_NONE;
    for (int16_t i = 0; i < c->n_targets; i++) {
        int32_t id = c->targets[i];
        if (c->sim.balls[id].state != BALL_ON_TABLE) continue;
        for (int16_t p = 0; p < CPU_POCKETS; p++) {
            pot_geom_t g;
            int32_t s = pot_geom(&c->sim, id, p, c->pocket_mask, c->avoid_mask, &g);
            if (s > best) best = s;
        }
    }
    return best;
}

/* the cue ball's path after potting with spin `top`, read as a player would: the tangent line, bent
 * forward by follow or back by screw, running a distance that goes with its speed squared, off up to two
 * cushions. Returns the leave's score, or LEAVE_NONE if the path runs into a pocket. */
static int32_t read_position(cpu_t *c, const table_t *t, fx top)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[c->pot_id];
    fx gx = cue->x + c->pot_ux, gy = cue->y + c->pot_uy;         /* the cue ball at contact (the ghost ball) */
    fx ul = fx_len(c->pot_ux, c->pot_uy), nl = fx_len(o->x - gx, o->y - gy);
    if (ul == 0 || nl == 0) return LEAVE_NONE;
    fx ux = fx_div(c->pot_ux, ul), uy = fx_div(c->pot_uy, ul);
    fx nx = fx_div(o->x - gx, nl), ny = fx_div(o->y - gy, nl);
    fx cosv = fx_mul(ux, nx) + fx_mul(uy, ny);
    fx tx = ux - fx_mul(nx, cosv), ty = uy - fx_mul(ny, cosv);    /* the tangent part, length sin(cut) */
    fx power = c->pot.power;
    if (top < 0 && power < FX_FROM_FLOAT(0.5)) power += FX_ONE / 8;
    fx v = fx_mul(MAX_SHOT_SPEED, power);
    fx k = top >= SPIN_ROLL_TOP ? CPU_TWO_SEVENTHS : top >= 0 ? 0 : -FX_FROM_FLOAT(0.35);   /* forward part kept */
    fx dx = fx_mul(tx, v) + fx_mul(fx_mul(nx, cosv), fx_mul(k, v)), dy = fx_mul(ty, v) + fx_mul(fx_mul(ny, cosv), fx_mul(k, v));
    fx sp = fx_len(dx, dy);
    fx x = gx, y = gy;
    if (sp > FX_FROM_FLOAT(0.05)) {
        fx dist = fx_mul(fx_mul(sp, sp), FX_FROM_INT(126));        /* rolling distance (measured: ~126 v^2 px) */
        if (dist > FX_FROM_INT(400)) dist = FX_FROM_INT(400);
        fx ex = fx_div(dx, sp), ey = fx_div(dy, sp);
        for (int16_t bounce = 0; bounce < 3 && dist > 0; bounce++) {
            /* the next cushion line on this heading */
            fx lim = dist, tc;
            int32_t wall = -1;
            if (ex > 0) { tc = fx_div(TABLE_W - CUE_R - x, ex); if (tc < lim) { lim = tc; wall = 0; } }
            if (ex < 0) { tc = fx_div(CUE_R - x, ex);           if (tc < lim) { lim = tc; wall = 0; } }
            if (ey > 0) { tc = fx_div(TABLE_H - CUE_R - y, ey); if (tc < lim) { lim = tc; wall = 1; } }
            if (ey < 0) { tc = fx_div(CUE_R - y, ey);           if (tc < lim) { lim = tc; wall = 1; } }
            if (lim < 0) lim = 0;
            /* does this leg pass over a pocket? */
            for (int16_t p = 0; p < CPU_POCKETS; p++) {
                fx px, py; pocket_point(p, &px, &py);
                segq_t s; seg_set(&s, Q(x), Q(y), Q(x + fx_mul(ex, lim)), Q(y + fx_mul(ey, lim)));
                if (seg_hits(&s, Q(px), Q(py), Q(POCKET_MOUTH / 2 + CUE_R / 2))) return LEAVE_NONE;
            }
            x += fx_mul(ex, lim); y += fx_mul(ey, lim);
            dist = fx_mul(dist - lim, FX_FROM_FLOAT(0.6));            /* a cushion takes some of the run out */
            if (wall == 0) ex = -ex; else if (wall == 1) ey = -ey; else break;
        }
    }
    return leave_from(c, t, c->pot_id, x, y);
}

/* -- curl, as the aim guide draws it: the strike made on a scratch ball, then the sliding parabola
 *    p(t) = p0 + v0 t - SLIDE_DECEL t^2 / 2 s^ until the slip closes, then straight on. Walks that path
 *    and returns the first ball it meets (-1 none) and the object ball's direction error there. -- */
static int32_t curl_read(cpu_t *c, const table_t *t, fx ang, fx *err)
{
    const cpu_plan_t *p = &c->pl;
    ball_t *b = &c->sim.balls[BALL_CUE];
    c->sim = *t;
    fx dx = p->ux, dy = p->uy;
    turn_dir(&dx, &dy, ang);
    if (!table_shoot_spin(&c->sim, dx, dy, p->power, p->side, p->top)) return -1;
    table_shot_curl(&c->sim, elev_of(p->elev));
    const fx sx = b->vx - b->rx, sy = b->vy - b->ry, S = fx_len(sx, sy);
    if (S == 0) return -1;
    const fx sxu = fx_div(sx, S), syu = fx_div(sy, S), T = fx_div(S, SLIDE_DECEL * 7 / 2);
    fx x = b->x, y = b->y;
    for (int32_t k = 1; k <= CURL_CHORDS + 1; k++) {
        fx nx, ny;
        if (k <= CURL_CHORDS) {
            const fx tt = T / CURL_CHORDS * k, h = fx_mul(fx_mul(tt, tt), SLIDE_DECEL / 2);
            nx = b->x + fx_mul(b->vx, tt) - fx_mul(h, sxu); ny = b->y + fx_mul(b->vy, tt) - fx_mul(h, syu);
        } else {                                       /* gripped: on along v0 - 2/7 slip, far enough */
            fx fx_ = b->vx - fx_mul(sx, CPU_TWO_SEVENTHS), fy_ = b->vy - fx_mul(sy, CPU_TWO_SEVENTHS), l = fx_len(fx_, fy_);
            if (l == 0) return -1;
            nx = x + fx_mul(fx_div(fx_, l), FX_FROM_INT(300)); ny = y + fx_mul(fx_div(fy_, l), FX_FROM_INT(300));
        }
        /* the first ball this chord touches, and where */
        segq_t s; seg_set(&s, Q(x), Q(y), Q(nx), Q(ny));
        int32_t hit = -1; int32_t along_best = 0x7FFFFFFF;
        for (int16_t i = 1; i < NUM_BALLS; i++) {
            const ball_t *q = &t->balls[i];
            if (q->state != BALL_ON_TABLE) continue;
            if (!seg_hits(&s, Q(q->x), Q(q->y), Q(CUE_R + BALL_R))) continue;
            int32_t al = (Q(q->x) - s.ax) * (s.bx - s.ax) + (Q(q->y) - s.ay) * (s.by - s.ay);
            if (al < along_best) { along_best = al; hit = i; }
        }
        if (hit > 0) {
            if (hit != p->id) return hit;
            /* contact: back along the chord from the ball's nearest point by the overlap */
            const ball_t *q = &t->balls[hit];
            fx cx_ = nx - x, cy_ = ny - y, cl = fx_len(cx_, cy_);
            if (cl == 0) return -1;
            fx ex = fx_div(cx_, cl), ey = fx_div(cy_, cl);
            fx along = fx_mul(q->x - x, ex) + fx_mul(q->y - y, ey);
            fx across = fx_mul(q->x - x, -ey) + fx_mul(q->y - y, ex);
            fx rr = BALL_R + CUE_R;
            fx back = fx_isqrt32((uint32_t)((fx_mul(rr, rr) - fx_mul(across, across)) >> 0)) << 8;
            fx hx = x + fx_mul(ex, along - back), hy = y + fx_mul(ey, along - back);
            fx ox = q->x - hx, oy = q->y - hy, ol = fx_len(ox, oy);
            fx wx = p->want_x - q->x, wy = p->want_y - q->y, wl = fx_len(wx, wy);
            if (ol == 0 || wl == 0) return -1;
            *err = fx_mul(fx_div(wx, wl), fx_div(oy, ol)) - fx_mul(fx_div(wy, wl), fx_div(ox, ol));
            return hit;
        }
        x = nx; y = ny;
        if (x < CUE_R || x > TABLE_W - CUE_R || y < CUE_R || y > TABLE_H - CUE_R) return -1;   /* a cushion first */
    }
    return -1;
}

/* the curl's aim from the guide's curve: swing it away from the ball in the way until the path reaches the
 * object ball, then close in on the aim whose contact sends it at the pocket. False if none does. */
static bool curl_aim(cpu_t *c, const table_t *t, fx *out)
{
    fx prev_a = 0, prev_e = 0; bool have_prev = false;
    for (int16_t k = 0; k <= 16; k++) {
        fx a = (fx)c->curl_dir * FX_FROM_FLOAT(0.03) * k, e;
        if (curl_read(c, t, a, &e) != c->pl.id) { have_prev = false; continue; }
        if (have_prev && ((e < 0) != (prev_e < 0))) {
            fx lo = prev_a, hi = a, elo = prev_e;
            for (int16_t i = 0; i < 10; i++) {            /* halve the bracket on the guide's curve */
                fx m = (lo + hi) / 2, em;
                if (curl_read(c, t, m, &em) != c->pl.id) break;
                if ((em < 0) == (elo < 0)) { lo = m; elo = em; } else hi = m;
            }
            *out = (lo + hi) / 2;
            return true;
        }
        have_prev = true; prev_a = a; prev_e = e;
    }
    return false;
}

/* -- PRO's other shots -- */

/* a one-cushion bank of ball `id` into `pocket` off cushion k (0 left, 1 right, 2 top, 3 bottom): aim
 * the object ball at the pocket's mirror image in the line its centre turns on (a ball radius off the
 * cushion). Fills the plan and returns its score, or POT_NONE. */
static int32_t bank_geom(const cpu_t *c, const table_t *t, int32_t id, int32_t pocket, int32_t k, cpu_plan_t *pl)
{
    static const uint8_t on_cushion[4] = { 0x05, 0x0A, 0x13, 0x2C };   /* pockets lying on each cushion */
    if (!(c->pocket_mask & (1u << pocket)) || (c->avoid_mask & (1u << id))) return POT_NONE;
    if (on_cushion[k] & (1u << pocket)) return POT_NONE;
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    fx px, py, line, mx, my;
    pocket_point(pocket, &px, &py);
    mx = px; my = py;
    if (k == 0)      { line = BALL_R;           mx = 2 * line - px; }
    else if (k == 1) { line = TABLE_W - BALL_R; mx = 2 * line - px; }
    else if (k == 2) { line = BALL_R;           my = 2 * line - py; }
    else             { line = TABLE_H - BALL_R; my = 2 * line - py; }
    fx dx = mx - o->x, dy = my - o->y;
    fx bx, by;                                     /* where the object ball meets the cushion */
    if (k < 2) { if (dx == 0) return POT_NONE; bx = line; by = o->y + fx_div(fx_mul(dy, line - o->x), dx); }
    else       { if (dy == 0) return POT_NONE; by = line; bx = o->x + fx_div(fx_mul(dx, line - o->y), dy); }
    if (k < 2 && (by < CORNER_NOSE + BALL_D || by > TABLE_H - CORNER_NOSE - BALL_D)) return POT_NONE;
    if (k >= 2 && (bx < CORNER_NOSE + BALL_D || bx > TABLE_W - CORNER_NOSE - BALL_D ||
                   fx_abs(bx - TABLE_W / 2) < POCKET_MOUTH + BALL_R)) return POT_NONE;
    /* the bounce must be on the far side of the ball from the cushion's own line (not behind it) */
    if (k < 2 ? ((bx - o->x > 0) != (dx > 0)) : ((by - o->y > 0) != (dy > 0))) return POT_NONE;
    fx len = fx_len(dx, dy);
    if (len == 0) return POT_NONE;
    fx ux = fx_div(dx, len), uy = fx_div(dy, len);
    const fx gap = BALL_R + CUE_R;
    fx gx = o->x - fx_mul(ux, gap), gy = o->y - fx_mul(uy, gap);
    fx vx = gx - cue->x, vy = gy - cue->y;
    fx clen = fx_len(vx, vy);
    if (clen == 0) return POT_NONE;
    fx cosv = fx_div(fx_mul(vx, ux) + fx_mul(vy, uy), clen);
    if (cosv < FX_FROM_FLOAT(0.5)) return POT_NONE;        /* only gentle cuts into a bank */
    if (!table_cushion_clear(gx, gy, CUE_R)) return POT_NONE;
    segq_t s;
    seg_set(&s, Q(cue->x), Q(cue->y), Q(gx), Q(gy));
    if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) return POT_NONE;
    seg_set(&s, Q(o->x), Q(o->y), Q(bx), Q(by));
    if (path_blocked(t, &s, id, Q(BALL_D) + 12)) return POT_NONE;
    seg_set(&s, Q(bx), Q(by), Q(px), Q(py));
    if (path_blocked(t, &s, id, Q(BALL_D) + 12)) return POT_NONE;
    int32_t total = (int32_t)((clen + len) >> 16);
    pl->id = (int8_t)id; pl->elev = 0; pl->all_balls = false;
    pl->ux = vx; pl->uy = vy; pl->want_x = mx; pl->want_y = my;
    int32_t n = 3 + total / 120;
    pl->power = (fx)(n > 6 ? 6 : n) * 8192;
    pl->side = 0; pl->top = SPIN_ROLL_TOP;
    return (int32_t)(cosv >> 7) - total / 2 - 300;
}

static void find_alternatives(cpu_t *c, const table_t *t)
{
    const ball_t *cue = &t->balls[BALL_CUE];
    int32_t curl_best = POT_NONE;
    c->have_curl = false; c->n_bank = 0; c->have_push = false;
    for (int16_t i = 0; i < c->n_targets; i++) {
        const int32_t id = c->targets[i];
        for (int16_t p = 0; p < CPU_POCKETS; p++) {
            /* curl: a pot whose only problem is a ball in the cue ball's way */
            pot_geom_t g; bool blocked = false;
            int32_t sc = pot_geom2(t, id, p, c->pocket_mask, c->avoid_mask, &g, &blocked);
            if (sc != POT_NONE && blocked && sc > curl_best && g.cosv > FX_FROM_FLOAT(0.6)) {
                /* which side of the line is the ball in the way? curl round it: aim the other way, side towards it */
                int32_t side_sum = 0;
                for (int16_t b = 1; b < NUM_BALLS; b++) {
                    const ball_t *q = &t->balls[b];
                    if (b == id || q->state != BALL_ON_TABLE) continue;
                    segq_t s; seg_set(&s, Q(cue->x), Q(cue->y), Q(cue->x + g.vx), Q(cue->y + g.vy));
                    if (!seg_hits(&s, Q(q->x), Q(q->y), Q(CUE_R + BALL_R) + 12)) continue;
                    fx cr = fx_mul(g.vx, q->y - cue->y) - fx_mul(g.vy, q->x - cue->x);   /* < 0: left of the line */
                    side_sum += cr < 0 ? -1 : 1;
                }
                curl_best = sc; c->have_curl = true; c->curl_pocket = (int8_t)p;
                c->curl_dir = (int8_t)(side_sum < 0 ? 1 : -1);          /* blocker left: aim right, curl left */
                cpu_plan_t *pl = &c->curl;
                pl->id = (int8_t)id; pl->elev = 4; pl->all_balls = true;
                pl->ux = g.vx; pl->uy = g.vy; pl->want_x = g.px; pl->want_y = g.py;
                pl->power = CURL_POWER; pl->top = SPIN_ROLL_TOP;
                pl->side = side_sum < 0 ? -CURL_SIDE : CURL_SIDE;
            }
            for (int16_t k = 0; k < 4; k++) {                       /* banks: keep the best CPU_BANKS */
                cpu_plan_t pl;
                int32_t bs = bank_geom(c, t, id, p, k, &pl);
                if (bs == POT_NONE) continue;
                int32_t at = c->n_bank < CPU_BANKS ? c->n_bank : -1;
                if (at < 0) { int32_t w = 0; for (int16_t j = 1; j < CPU_BANKS; j++) if (c->bank_score[j] < c->bank_score[w]) w = j; if (c->bank_score[w] < bs) at = w; }
                if (at < 0) continue;
                if (at == c->n_bank) c->n_bank++;
                c->bank[at] = pl; c->bank_score[at] = bs; c->bank_pocket[at] = (int8_t)p;
            }
        }
    }
    /* best banks first */
    for (int16_t i = 1; i < c->n_bank; i++)
        for (int16_t j = i; j > 0 && c->bank_score[j] > c->bank_score[j - 1]; j--) {
            cpu_plan_t tp; tp = c->bank[j]; c->bank[j] = c->bank[j - 1]; c->bank[j - 1] = tp;
            int32_t ts = c->bank_score[j]; c->bank_score[j] = c->bank_score[j - 1]; c->bank_score[j - 1] = ts;
            int8_t tq = c->bank_pocket[j]; c->bank_pocket[j] = c->bank_pocket[j - 1]; c->bank_pocket[j - 1] = tq;
        }
    /* push-out: roll the cue ball to a spot about 45 px from the first legal ball, on a line that leaves a
       middling cut on it (about 40 degrees) - a shot the other player may not want to take on */
    if (c->push_ok && c->n_targets > 0) {
        const ball_t *o = &t->balls[c->targets[0]];
        for (int16_t p = 0; p < CPU_POCKETS && !c->have_push; p++) {
            if (!(c->pocket_mask & (1u << p))) continue;
            fx px, py; pocket_point(p, &px, &py);
            fx dx = o->x - px, dy = o->y - py, l = fx_len(dx, dy);
            if (l == 0) continue;
            for (int16_t sgn = -1; sgn <= 1 && !c->have_push; sgn += 2) {
                fx ux = fx_div(dx, l), uy = fx_div(dy, l);
                turn_dir(&ux, &uy, (fx)sgn * FX_FROM_FLOAT(0.7));      /* about 40 degrees off the pot line */
                fx sx = o->x + fx_mul(ux, FX_FROM_INT(45)), sy = o->y + fx_mul(uy, FX_FROM_INT(45));
                if (!table_cushion_clear(sx, sy, CUE_R + FX_FROM_INT(4))) continue;
                segq_t s; seg_set(&s, Q(cue->x), Q(cue->y), Q(sx), Q(sy));
                if (path_blocked(t, &s, -1, Q(CUE_R + BALL_R) + 12)) continue;
                fx d = fx_len(sx - cue->x, sy - cue->y);
                if (d < FX_FROM_INT(10)) continue;
                /* rolling distance goes as power squared: about 18160 px at full power (measured) */
                fx pw = fx_isqrt32((uint32_t)fx_div(d, FX_FROM_INT(18160))) << 8;
                if (pw < FX_ONE / 64) pw = FX_ONE / 64;
                cpu_plan_t *pl = &c->push_plan;
                pl->id = -1; pl->elev = 0; pl->all_balls = true;
                pl->ux = sx - cue->x; pl->uy = sy - cue->y; pl->power = pw; pl->side = 0; pl->top = SPIN_ROLL_TOP;
                pl->want_x = sx; pl->want_y = sy;
                c->have_push = true;
            }
        }
    }
}

bool cpu_worth_playing(const table_t *t, uint16_t legal, uint8_t pockets, uint16_t avoid)
{
    for (int16_t id = 1; id < NUM_BALLS; id++) {
        if (!(legal & (1u << id))) continue;
        for (int16_t p = 0; p < CPU_POCKETS; p++) {
            pot_geom_t g;
            if (pot_geom(t, id, p, pockets, avoid, &g) != POT_NONE && g.cosv > FX_FROM_FLOAT(0.7) && g.total_px < 200) return true;
        }
    }
    return false;
}

/* -- the stages -- */
enum { ST_START, ST_TEST, ST_DONE };
enum { K_POT, K_CURL, K_BANK };
static const fx pos_top[3] = { SPIN_ROLL_TOP, 0, -FX_FROM_FLOAT(0.45) };   /* follow, stun, screw */
#define POS_MARGIN 60                          /* how much better a stun / screw leave must be than follow's */

static void plan_from_pot(cpu_t *c, fx top)
{
    cpu_plan_t *p = &c->pl;
    p->id = c->pot_id; p->ux = c->pot_ux; p->uy = c->pot_uy;
    p->want_x = c->want_x; p->want_y = c->want_y;
    p->power = c->pot.power; p->side = 0; p->top = top; p->elev = 0; p->all_balls = false;
    if (c->pro && top < 0 && p->power < FX_FROM_FLOAT(0.5)) p->power += FX_ONE / 8;   /* screw needs pace */
}

static void take_plan(cpu_t *c, fx ang)        /* the plan becomes the shot (before the aiming error) */
{
    c->pot.dx = c->pl.ux; c->pot.dy = c->pl.uy;
    turn_dir(&c->pot.dx, &c->pot.dy, ang);
    c->pot.power = c->pl.power; c->pot.side = c->pl.side; c->pot.top = c->pl.top;
    c->pot.elev = c->pl.elev; c->pot.push = false;
}

/* the plan's geometry: cut and distance to contact, for the learned bias and the turn gain */
static void plan_geom(const cpu_t *c, const table_t *t, fx *cosv, fx *d)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[c->pl.id];
    fx gx = cue->x + c->pl.ux, gy = cue->y + c->pl.uy;
    fx ul = fx_len(c->pl.ux, c->pl.uy), wl = fx_len(c->pl.want_x - o->x, c->pl.want_y - o->y);
    *d = ul;
    /* which way the ball is cut: the pocket line to the left (-1) or right (+1) of the cue's line */
    ((cpu_t *)c)->cut_sign = (int8_t)((fx_mul(c->pl.ux, c->pl.want_y - o->y) - fx_mul(c->pl.uy, c->pl.want_x - o->x)) >= 0 ? 1 : -1);
    *cosv = (ul && wl) ? fx_mul(fx_div(c->pl.ux, ul), fx_div(c->pl.want_x - o->x, wl)) + fx_mul(fx_div(c->pl.uy, ul), fx_div(c->pl.want_y - o->y, wl)) : FX_ONE;
    (void)gx; (void)gy;
}

static bool final_step(cpu_t *c, const table_t *t)
{
    switch (c->ps) {
    case ST_START: {
        if (c->is_break) { c->ps = ST_DONE; return true; }
        c->test_kind = TR_CONTACT;
        if (c->have_pot) {
            fx top = c->pot.top;
            if (c->pro) {                              /* position: read each spin's leave, take the best */
                int32_t best = LEAVE_NONE - 1;
                for (int16_t k = 0; k < 3; k++) {
                    int32_t s = read_position(c, t, pos_top[k]);
                    c->pos_score[k] = s;
                    if (k > 0 && s != LEAVE_NONE) s -= POS_MARGIN;   /* stun and screw are harder: worth it for a better leave */
                    if (s > best) { best = s; top = pos_top[k]; }
                }
                c->test_kind = TR_REST;
            }
            plan_from_pot(c, top);
            if (!c->pro) c->pl.power = c->pot.power;
        } else if (c->pro) {
            find_alternatives(c, t);
            if (c->have_curl) { c->pl = c->curl; fx a; if (curl_aim(c, t, &a)) { c->a0 = a; c->kind = K_CURL; goto test; } }
            if (c->n_bank) { c->pl = c->bank[0]; c->kind = K_BANK; c->test_kind = TR_REST; goto first_aim; }
            if (c->push_ok && c->have_push) {          /* a push-out: no test needed, it hits nothing on purpose */
                c->fb.dx = c->push_plan.ux; c->fb.dy = c->push_plan.uy; c->fb.power = c->push_plan.power;
                c->fb.side = 0; c->fb.top = SPIN_ROLL_TOP; c->fb.elev = 0; c->fb.push = true; c->have_fb = true;
            }
            c->ps = ST_DONE; return true;
        } else { c->ps = ST_DONE; return true; }      /* a safety: played as it is */
        c->kind = K_POT;
    first_aim: {
        fx cosv, d; plan_geom(c, t, &cosv, &d);
        c->slot = learn_slot(cosv, c->pl.power, c->pl.top);
        c->gain = turn_gain(d, cosv);
        c->a0 = -fx_div(learned_bias(c, c->slot), c->gain);   /* what it has learned about such shots */
        }
    test:
        if (c->kind == K_CURL) c->test_kind = TR_REST;
#if defined(__SDCC) || defined(NPS_SMS)
        if (c->no_test) {                              /* Master System BEGINNER: no test shot (too slow), aimed as planned */
            take_plan(c, c->a0);
            jitter_dir(c, &c->pot.dx, &c->pot.dy);
            c->ps = ST_DONE;
            return true;
        }
#endif
        trial_start(c, t, c->a0, c->test_kind);
        c->ps = ST_TEST;
        return false; }

    case ST_TEST: {
        if (!trial_run(c)) return false;
        fx a = c->a0;
        if (c->tr_hit == c->pl.id && c->pl.id > 0) {
            if (c->kind == K_CURL) {                   /* the guide's curve and the real one: turn by the slope seen there */
                fx e2, s0 = FX_FROM_FLOAT(0.004);
                if (curl_read(c, t, c->a0 + s0, &e2) == c->pl.id) {
                    fx e1; if (curl_read(c, t, c->a0, &e1) == c->pl.id && e2 != e1) a = c->a0 - fx_mul(c->tr_err, fx_div(s0, e2 - e1));
                }
            } else {
                learn_from(c, c->slot, c->tr_err + fx_mul(c->gain, c->a0));   /* the bias it would have had unturned */
                a = c->a0 - fx_div(c->tr_err, c->gain);
            }
        }
        if (c->pro && c->kind == K_POT && c->test_kind == TR_REST && c->sim.balls[BALL_CUE].state != BALL_ON_TABLE) {
            /* the test scratched: the next best leave's spin for the real shot, aimed as corrected */
            int32_t best = LEAVE_NONE - 1, bk = -1;
            for (int16_t k = 0; k < 3; k++) if (pos_top[k] != c->pl.top && c->pos_score[k] > best) { best = c->pos_score[k]; bk = k; }
            if (bk >= 0) c->pl.top = pos_top[bk];
        }
        if ((c->kind == K_BANK || c->kind == K_CURL) && c->tr_hit != c->pl.id) {
            c->ps = ST_DONE; return true;              /* it didn't even reach the ball: play the safety */
        }
        take_plan(c, a);
        if (c->kind != K_POT) { c->have_pot = true; c->pot_id = c->pl.id; c->pot_pocket = c->kind == K_CURL ? c->curl_pocket : c->bank_pocket[0]; }
        jitter_dir(c, &c->pot.dx, &c->pot.dy);
        c->ps = ST_DONE;
        return true; }
    default:
        return true;
    }
}

bool cpu_think(cpu_t *c, const match_t *m, const table_t *t)
{
    (void)m;
    if (c->done) return final_step(c, t);
    if (c->step < c->n_targets * CPU_POCKETS) {
        think_pot(c, t, c->targets[c->step / CPU_POCKETS], c->step % CPU_POCKETS);
    } else {
        think_safe(c, t, c->targets[c->step - c->n_targets * CPU_POCKETS]);
    }
    if (++c->step >= c->steps_total) c->done = true;
    return c->done && final_step(c, t);
}

void cpu_get_shot(const cpu_t *c, cpu_shot_t *out)
{
    if (c->have_pot)     *out = c->pot;
    else if (c->have_fb) *out = c->fb;
    else {                                   /* nothing legal to aim at: a gentle shot down the table */
        out->dx = FX_ONE; out->dy = 0; out->power = (fx)2 * 8192; out->side = 0; out->top = SPIN_ROLL_TOP;
        out->elev = 0; out->push = false;
    }
}

/* Ball in hand anywhere: for each legal ball and allowed pocket, put the cue ball on the pot line a
 * short way behind the ghost ball (a straight-in shot) and keep the shortest clear one. */
bool cpu_place_free(const table_t *t, uint16_t legal, uint8_t pockets, fx *x, fx *y)
{
    int32_t best = 0x7fffffff;
    bool found = false;
    for (int16_t id = 1; id < NUM_BALLS; id++) {
        if (!(legal & (1u << id)) || t->balls[id].state != BALL_ON_TABLE) continue;
        const ball_t *o = &t->balls[id];
        for (int16_t p = 0; p < CPU_POCKETS; p++) {
            if (!(pockets & (1u << p))) continue;
            fx px, py;
            pocket_point(p, &px, &py);
            fx dx = px - o->x, dy = py - o->y, len = fx_len(dx, dy);
            if (len == 0) continue;
            int32_t lpx = (int32_t)(len >> 16);
            if (lpx >= best) continue;
            fx ux = fx_div(dx, len), uy = fx_div(dy, len);
            /* ghost ball, then back 26 px along the pot line turned 15 degrees (a slight cut, so the cue
             * ball does not follow the object ball in) */
            const fx gap = BALL_R + CUE_R, back = FX_FROM_INT(26);
            const fx cs = FX_FROM_FLOAT(0.9659), sn = FX_FROM_FLOAT(0.2588);
            fx rx = fx_mul(ux, cs) - fx_mul(uy, sn), ry = fx_mul(ux, sn) + fx_mul(uy, cs);
            fx gx = o->x - fx_mul(ux, gap), gy = o->y - fx_mul(uy, gap);
            fx cx = gx - fx_mul(rx, back), cy = gy - fx_mul(ry, back);
            if (!table_cushion_clear(cx, cy, CUE_R)) continue;
            bool clear = true;
            for (int16_t i = 1; i < NUM_BALLS && clear; i++)
                if (t->balls[i].state == BALL_ON_TABLE && fx_len(t->balls[i].x - cx, t->balls[i].y - cy) < CUE_R + BALL_R + FX_ONE)
                    clear = false;
            if (!clear) continue;
            segq_t s;
            seg_set(&s, Q(cx), Q(cy), Q(gx), Q(gy));
            if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) continue;
            seg_set(&s, Q(o->x), Q(o->y), Q(px), Q(py));
            if (path_blocked(t, &s, id, Q(BALL_D) + 12)) continue;
            best = lpx; *x = cx; *y = cy; found = true;
        }
    }
    if (found) return true;
    /* no pot anywhere: at least a clear, straight line to a legal ball */
    for (int16_t id = 1; id < NUM_BALLS; id++) {
        if (!(legal & (1u << id)) || t->balls[id].state != BALL_ON_TABLE) continue;
        const ball_t *o = &t->balls[id];
        for (int16_t a = 0; a < 256; a += 16) {
            fx dx, dy;
            aim_dir((uint8_t)a, &dx, &dy);
            const fx back = BALL_R + CUE_R + FX_FROM_INT(24);
            fx cx = o->x + fx_mul(dx, back), cy = o->y + fx_mul(dy, back);
            if (!table_cushion_clear(cx, cy, CUE_R)) continue;
            bool clear = true;
            for (int16_t i = 1; i < NUM_BALLS && clear; i++)
                if (t->balls[i].state == BALL_ON_TABLE && fx_len(t->balls[i].x - cx, t->balls[i].y - cy) < CUE_R + BALL_R + FX_ONE)
                    clear = false;
            if (!clear) continue;
            segq_t s;                                    /* up to the contact point, not the centre */
            const fx gap = BALL_R + CUE_R;
            seg_set(&s, Q(cx), Q(cy), Q(o->x + fx_mul(dx, gap)), Q(o->y + fx_mul(dy, gap)));
            if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) continue;
            *x = cx; *y = cy;
            return true;
        }
    }
    return false;
}
