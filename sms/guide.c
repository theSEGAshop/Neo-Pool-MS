/* guide.c - Neo-Pool SMS: fine aiming and the aim guide (a code bank). TSS Studios.
 *
 * Fine aim uses 16384 steps a turn, as the Mega Drive game's FINE AIM does, worked out between the core's 256
 * directions (aim.c) in 64 straight-line steps. The core takes a shot's direction as a vector, so it never sees
 * the angle and both consoles in an online game play exactly the same shot.
 *
 * The guide runs from the cue ball to the first ball or cushion it meets. With the cue raised and side on, the
 * cue ball's path while it slides is a parabola (physics.h, table_shot_curl): p(t) = p0 + v0 t - SLIDE_DECEL t^2/2 s^
 * (s^ the slip's direction) until the slip closes at T = |s| / (3.5 SLIDE_DECEL), then straight on along
 * v0 - 2/7 s. The strike is made by the physics itself, so the guide agrees with the shot. */
#include "common.h"
#include "guide.h"

guide_t gd;

void aim16_dir(uint16_t a, fx *ox, fx *oy) __banked
{
    fx ax, ay, bx, by;
    const uint8_t c = (uint8_t)((a & (AIM16_TURN - 1)) >> 6);
    aim_dir(c, &ax, &ay);
    aim_dir((uint8_t)(c + 1), &bx, &by);
    const int32_t f = (int32_t)(a & 63);
    *ox = ax + (((bx - ax) * f) >> 6);
    *oy = ay + (((by - ay) * f) >> 6);
}

/* > 0 while dir(a) is still short of (vx, vy), turning towards +angle */
static int32_t cross_at(uint16_t a, fx vx, fx vy)
{
    fx cx, cy;
    aim16_dir(a, &cx, &cy);
    return fx_mul(cx, vy) - fx_mul(cy, vx);
}

uint16_t aim16_of(fx vx, fx vy) __banked
{
    /* the core's 8-bit angle lands within one of its steps; halve the 64 fine steps either side */
    const uint16_t c = (uint16_t)((uint16_t)aim_from_vector(vx, vy) << 6);
    int16_t lo = -64, hi = 64;
    if (cross_at((uint16_t)(c + lo), vx, vy) <= 0) return (uint16_t)((c + lo) & (AIM16_TURN - 1));
    if (cross_at((uint16_t)(c + hi), vx, vy) > 0) return (uint16_t)((c + hi) & (AIM16_TURN - 1));
    while (hi - lo > 1) {
        const int16_t m = (int16_t)((lo + hi) / 2);
        if (cross_at((uint16_t)(c + m), vx, vy) > 0) lo = m; else hi = m;
    }
    const int32_t el = cross_at((uint16_t)(c + lo), vx, vy), eh = -cross_at((uint16_t)(c + hi), vx, vy);
    return (uint16_t)((c + (el < eh ? lo : hi)) & (AIM16_TURN - 1));
}

/* ------------------------------------------------------------------ the guide */
static table_t *tb;
typedef union { fx f; int16_t w[2]; } fxw_t;
static int16_t whole(fx v) { fxw_t u; u.f = v; return u.w[1]; }
/* a unit component (-1..1) in 1/128 steps, as a small integer (rounded) */
static int16_t q128(fx v) { fxw_t u; u.f = v + 256; return (int16_t)((u.w[1] << 7) | ((uint16_t)u.w[0] >> 9)); }

#define RSUM_WHOLE 8                /* CUE_R + BALL_R = 6.4 units, with room for the rounding below */

/* how far the cue ball goes from (ox, oy) along the unit (ux, uy) before it meets a ball (*hit = its id) or a
 * cushion (*hit = -1); at most `most`. Most balls are passed over with small whole-number sums first. */
static fx ray(fx ox, fx oy, fx ux, fx uy, fx most, int8_t *hit)
{
    const fx R = CUE_R + BALL_R, R2 = fx_mul(R, R);
    fx best = most;
    *hit = -1;
    const int16_t oxi = whole(ox), oyi = whole(oy);
    const int16_t uxq = q128(ux), uyq = q128(uy);
    const uint16_t aux = (uint16_t)(uxq < 0 ? -uxq : uxq), auy = (uint16_t)(uyq < 0 ? -uyq : uyq);
    /* first pass, small whole-number sums: the balls near the line ahead, with how far along it they are */
    static uint8_t cid[NUM_BALLS]; static int16_t cdt[NUM_BALLS], csl[NUM_BALLS];
    uint8_t nc = 0;
    const ball_t *b = tb->balls;
    for (uint8_t i = 1; i < NUM_BALLS; i++) {
        b++;
        if (b->state != BALL_ON_TABLE) continue;
        const int16_t vxi = (int16_t)(whole(b->x) - oxi), vyi = (int16_t)(whole(b->y) - oyi);
        /* |v| <= 260 and |u| <= 128: each product fits 16 bits unsigned; the sums are kept in 32. Slack: the
         * whole parts are off by under 1 each and the 1/128 steps by under 1/256 each (|v|/128 units) */
        const uint16_t ax = (uint16_t)(vxi < 0 ? -vxi : vxi), ay = (uint16_t)(vyi < 0 ? -vyi : vyi);
        const uint16_t pxy = ax * auy, pyx = ay * aux, pxx = ax * aux, pyy = ay * auy;
        const bool sxy = (vxi < 0) != (uyq < 0), syx = (vyi < 0) != (uxq < 0);
        const bool sxx = (vxi < 0) != (uxq < 0), syy = (vyi < 0) != (uyq < 0);
        int32_t cr = (sxy ? -(int32_t)pxy : (int32_t)pxy) - (syx ? -(int32_t)pyx : (int32_t)pyx);
        int32_t dt = (sxx ? -(int32_t)pxx : (int32_t)pxx) + (syy ? -(int32_t)pyy : (int32_t)pyy);
        const int16_t slack = (int16_t)((RSUM_WHOLE + 2 + ((ax > ay ? ax : ay) >> 6)) << 7);
        if (cr < 0) cr = -cr;
        if (cr > slack) continue;                                     /* off to the side */
        if (dt < -slack) continue;                                    /* behind */
        cid[nc] = i; cdt[nc] = (int16_t)(dt >> 2); csl[nc] = (int16_t)(slack >> 2); nc++;   /* in 1/32 units */
    }
    /* then the exact sums, nearest first, until the rest are all past the best so far */
    while (nc) {
        uint8_t k = 0;
        for (uint8_t j = 1; j < nc; j++) if (cdt[j] < cdt[k]) k = j;
        const uint8_t i = cid[k];
        const int16_t dtk = cdt[k], slk = csl[k];
        nc--; cid[k] = cid[nc]; cdt[k] = cdt[nc]; csl[k] = csl[nc];
        if (dtk > (int16_t)(whole(best) << 5) + slk) {
            /* this one is past the best, but a later one with more slack might not be */
            bool more = false;
            for (uint8_t j = 0; j < nc; j++) if (cdt[j] <= (int16_t)(whole(best) << 5) + csl[j]) more = true;
            if (!more) break;
            continue;
        }
        b = &tb->balls[i];
        const fx vx = b->x - ox, vy = b->y - oy;
        const fx tp = fx_mul(vx, ux) + fx_mul(vy, uy);
        if (tp <= 0 || tp - R > best) continue;
        const fx px = vx - fx_mul(ux, tp), py = vy - fx_mul(uy, tp);
        const fx perp2 = fx_mul(px, px) + fx_mul(py, py);
        if (perp2 >= R2) continue;
        const fx t = tp - (fx)(fx_isqrt32((uint32_t)(R2 - perp2)) << 8);
        if (t < best) { best = t; *hit = (int8_t)i; }
    }
    /* cushions (the cloth less a ball's radius) */
    fx tw = best;
    if (ux > 0) tw = fx_div(TABLE_W - CUE_R - ox, ux); else if (ux < 0) tw = fx_div(CUE_R - ox, ux);
    if (tw > best) tw = best;
    if (uy > 0) { fx t2 = fx_div(TABLE_H - CUE_R - oy, uy); if (t2 < tw) tw = t2; }
    else if (uy < 0) { fx t2 = fx_div(CUE_R - oy, uy); if (t2 < tw) tw = t2; }
    if (tw < best) { best = tw; *hit = -1; }
    if (best < 0) best = 0;
    return best;
}

/* dots every 10 units along the path; dot_run carries the distance since the last dot from one piece to the
 * next. trim: the piece ends at the ghost ball, so no dot right up against it */
static fx dot_run;
static void dots_along(fx ox, fx oy, fx ux, fx uy, fx len, bool trim)
{
    const fx end = trim ? len - FX_FROM_INT(4) : len;
    fx d = FX_FROM_INT(10) - dot_run, last = -dot_run;
    if (d < end && gd.n < 8) {
        fx x = ox + fx_mul(ux, d), y = oy + fx_mul(uy, d);
        const fx sx = ux * 10, sy = uy * 10;
        for (; d < end && gd.n < 8; d += FX_FROM_INT(10), x += sx, y += sy) {
            gd.x[gd.n] = px_x(x); gd.y[gd.n] = px_y(y); gd.n++;
            last = d;
        }
    }
    dot_run = len - last;
}

/* one straight piece: dots, and if it meets something, the ghost ball there. true if it did */
static bool piece(fx ox, fx oy, fx ux, fx uy, fx most)
{
    int8_t hit;
    const fx l = ray(ox, oy, ux, uy, most, &hit);
    dots_along(ox, oy, ux, uy, l, l < most);
    if (l >= most) return false;
    gd.gh_fx = ox + fx_mul(ux, l); gd.gh_fy = oy + fx_mul(uy, l);
    gd.gh_x = px_x(gd.gh_fx); gd.gh_y = px_y(gd.gh_fy); gd.gh_on = true;
    gd.hit = hit;
    if (hit > 0 && gd.n < 12) {            /* the object ball's way: two dots from it, along ghost -> ball */
        const ball_t *b = &tb->balls[hit];
        fx nx = b->x - gd.gh_fx, ny = b->y - gd.gh_fy, n = fx_len(nx, ny);
        if (n > 0) {
            nx = fx_div(nx, n); ny = fx_div(ny, n);
            for (uint8_t k = 1; k <= 2 && gd.n < 12; k++) {
                gd.x[gd.n] = px_x(b->x + (nx << 3) * k); gd.y[gd.n] = px_y(b->y + (ny << 3) * k); gd.n++;
            }
        }
    }
    return true;
}

#define CHORDS 4
void guide_make(table_t *t, fx dx, fx dy, fx power, fx side, fx top, uint8_t elev) __banked
{
    tb = t;
    gd.n = 0; gd.gh_on = false; gd.hit = -1; dot_run = 0;
    ball_t *c = &t->balls[BALL_CUE];
    const fx far = FX_FROM_INT(300);
    if (elev == 0 || side == 0) { piece(c->x, c->y, dx, dy, far); return; }
    /* strike for real on the cue ball, read it, and put everything back */
    static ball_t keep; static shot_events_t keep_ev;           /* (SDCC: no struct-copy initialisers) */
    keep = *c; keep_ev = t->ev;
    const bool ok = table_shoot_spin(t, dx, dy, power, side, top);
    if (ok) table_shot_curl(t, (fx)elev * (FX_ONE / 4));
    const fx vx = c->vx, vy = c->vy, sx = c->vx - c->rx, sy = c->vy - c->ry;
    *c = keep; t->ev = keep_ev;
    const fx S = fx_len(sx, sy);
    if (!ok || S == 0) { piece(c->x, c->y, dx, dy, far); return; }
    const fx sxu = fx_div(sx, S), syu = fx_div(sy, S);
    const fx T = fx_div(S, SLIDE_DECEL * 7 / 2);               /* frames */
    fx px = c->x, py = c->y;
    for (uint8_t k = 1; k <= CHORDS; k++) {
        const fx tt = T / CHORDS * k, h = fx_mul(fx_mul(tt, tt), SLIDE_DECEL / 2);
        const fx nx = c->x + fx_mul(vx, tt) - fx_mul(h, sxu), ny = c->y + fx_mul(vy, tt) - fx_mul(h, syu);
        const fx ddx = nx - px, ddy = ny - py, L = fx_len(ddx, ddy);
        if (L == 0) continue;
        if (piece(px, py, fx_div(ddx, L), fx_div(ddy, L), L)) return;
        px = nx; py = ny;
    }
    /* gripped: straight on along v(T) = v0 - 2/7 slip */
    const fx fx_ = vx - fx_mul(sx, FX_FROM_FLOAT(2.0 / 7.0)), fy_ = vy - fx_mul(sy, FX_FROM_FLOAT(2.0 / 7.0));
    const fx l = fx_len(fx_, fy_);
    if (l == 0) return;
    piece(px, py, fx_div(fx_, l), fx_div(fy_, l), far);
}
