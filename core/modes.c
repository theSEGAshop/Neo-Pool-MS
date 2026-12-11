/* modes.c - the game modes other than English 8-ball (that one is rules.c, passed through untouched).
 * Rule sources and every simplification are listed in README.md, "Game modes". */
#include "modes.h"
#include "minifmt.h"
#include <string.h>

#define BIT(i) ((uint16_t)(1u << (i)))
#define ALL15  ((uint16_t)0xFFFE)

static const char *const mode_names[GM_COUNT] = {
    "ENGLISH 8-BALL", "US 8-BALL", "9-BALL", "10-BALL", "7-BALL", "ROTATION 61", "STRAIGHT POOL 14.1",
    "ONE POCKET", "CUT-THROAT", "KILLER", "3-BALL", "PRACTICE"
};

const char *game_mode_name(int32_t mode) { return (mode >= 0 && mode < GM_COUNT) ? mode_names[mode] : "?"; }

void game_config_default(game_config_t *c, int32_t mode)
{
    rules_config_default(&c->eng);
    c->mode = (uint8_t)mode;
    c->players = mode == GM_CUTTHROAT ? 3 : mode == GM_PRACTICE ? 1 : (mode == GM_KILLER ? 3 : 2);
    /* new games default to CPU opponents at NORMAL: seat 2 in the 2-player modes, seats 2-3 in
       cut-throat and killer (P1 is the person); practice is solo */
    c->cpu_mask = mode == GM_PRACTICE ? 0 : (c->players >= 3 ? 6 : 2);
    c->cpu_level = 2;                    /* NORMAL */
    c->push_out = 1;
    c->three_foul = 1;
    c->target = mode == GM_STRAIGHT ? 50 : mode == GM_ONEPOCKET ? 8 : mode == GM_KILLER ? 3 :
                mode == GM_THREEBALL ? 10 : 0;
}

/* ------------------------------------------------------------------ small helpers */

static bool on(const table_t *t, int32_t id) { return t->balls[id].state == BALL_ON_TABLE; }

static uint16_t on_mask(const table_t *t)
{
    uint16_t m = 0;
    for (int16_t i = 1; i < NUM_BALLS; i++) if (on(t, i)) m |= BIT(i);
    return m;
}

static int32_t popc(uint16_t v) { int32_t n = 0; while (v) { n += v & 1; v >>= 1; } return n; }
static int32_t lowest(uint16_t m) { for (int16_t i = 1; i < NUM_BALLS; i++) if (m & BIT(i)) return i; return -1; }

static bool rotation_mode(int32_t m) { return m == GM_NINE || m == GM_TEN || m == GM_SEVEN || m == GM_ROTATION; }
static int32_t game_ball(int32_t m) { return m == GM_NINE ? 9 : m == GM_TEN ? 10 : m == GM_SEVEN ? 7 : 0; }

uint16_t game_group_balls(int32_t grp) { return (grp >= 1 && grp <= 3) ? (uint16_t)(0x3Eu << (5 * (grp - 1))) : 0; }   /* 1-5, 6-10, 11-15 */
static uint16_t cut_group(const game_t *g, int32_t seat) { return game_group_balls(g->group[seat]); }  /* 0 = not chosen yet */
static uint16_t us_group(int32_t g) { return g == 1 ? 0x00FE : g == 2 ? 0xFE00 : 0; }     /* solids / stripes */

int32_t game_seats(const game_t *g)
{
    switch (g->cfg.mode) {
    case GM_CUTTHROAT: return 3;
    case GM_PRACTICE:  return 1;
    case GM_KILLER: case GM_THREEBALL:
        return g->cfg.players < 1 ? 1 : g->cfg.players > GM_MAX_PLAYERS ? GM_MAX_PLAYERS : g->cfg.players;
    default: return 2;
    }
}

bool game_seat_cpu(const game_t *g, int32_t seat) { return (g->cfg.cpu_mask >> seat) & 1; }
int32_t game_seat_level(const game_t *g, int32_t seat)
{
    return (seat >= 0 && seat < GM_MAX_PLAYERS && g->cpu_seat_level[seat] >= 0) ? g->cpu_seat_level[seat] : g->cfg.cpu_level;
}
bool game_numbered(const game_t *g) { return g->cfg.mode != GM_ENGLISH; }

static int32_t next_seat(const game_t *g, int32_t from)
{
    int32_t n = game_seats(g);
    for (int16_t k = 1; k <= n; k++) {
        int32_t s = (from + k) % n;
        if (!(g->out_mask & (1u << s))) return s;
    }
    return from;
}

static uint32_t rnd(game_t *g) { g->rng = g->rng * 1664525u + 1013904223u; return g->rng >> 16; }

/* ------------------------------------------------------------------ racks */

static void tri_pos(int32_t slot, fx *x, fx *y)     /* 15-ball triangle, apex on the foot spot */
{
    int32_t row = 0;
    while (slot > row) { slot -= row + 1; row++; }
    *x = FOOT_SPOT_X + (fx)row * RACK_ROW_DX;
    *y = TABLE_H / 2 + (fx)(2 * slot - row) * BALL_R;
}

static void diamond_pos(int32_t slot, fx *x, fx *y)  /* 9-ball diamond: rows of 1,2,3,2,1 */
{
    static const uint8_t cnt[5] = { 1, 2, 3, 2, 1 };
    int32_t row = 0;
    while (slot >= cnt[row]) { slot -= cnt[row]; row++; }
    *x = FOOT_SPOT_X + (fx)row * RACK_ROW_DX;
    *y = TABLE_H / 2 + (fx)(2 * slot - (cnt[row] - 1)) * BALL_R;
}

static void hex_pos(int32_t slot, fx *x, fx *y)      /* 7-ball: centre ball and six round it, apex on the foot spot */
{
    static const int8_t px[7] = { -2, -1, -1, 0, 1, 1, 2 }, py[7] = { 0, -1, 1, 0, -1, 1, 0 };
    *x = FOOT_SPOT_X + 2 * BALL_R + (fx)px[slot] * BALL_R;
    *y = TABLE_H / 2 + (fx)py[slot] * RACK_ROW_DX;
}

/* fixed[slot] = ball for that slot, 0 = random from what is left */
static void rack(game_t *g, table_t *t, int32_t n, const uint8_t *fixed, void (*pos)(int32_t, fx *, fx *),
                 uint16_t balls)
{
    uint8_t pool[15]; int32_t np = 0;
    for (int16_t s = 0; s < n; s++) if (fixed[s]) balls &= (uint16_t)~BIT(fixed[s]);
    for (int16_t i = 1; i < NUM_BALLS; i++) if (balls & BIT(i)) pool[np++] = (uint8_t)i;
    for (int16_t i = np - 1; i > 0; i--) { int32_t j = (int32_t)(rnd(g) % (uint32_t)(i + 1)); uint8_t v = pool[i]; pool[i] = pool[j]; pool[j] = v; }
    int32_t k = 0;
    for (int16_t s = 0; s < n; s++) {
        int32_t id = fixed[s] ? fixed[s] : (k < np ? pool[k++] : 0);
        if (!id) continue;
        fx x, y; pos(s, &x, &y);
        table_set_ball(t, id, x, y);
    }
}

static void rack_for_mode(game_t *g, table_t *t)
{
    uint8_t f[15] = { 0 };
    int32_t mode = g->cfg.mode;
    if (mode == GM_PRACTICE) mode = g->cfg.target == 1 ? GM_NINE : g->cfg.target == 2 ? GM_THREEBALL : GM_KILLER;
    switch (mode) {
    case GM_US8: {                      /* 8 in the middle, a solid and a stripe in the back corners */
        f[4] = 8;
        int32_t s = 1 + (int32_t)(rnd(g) % 7), st = 9 + (int32_t)(rnd(g) % 7);
        if (rnd(g) & 1) { f[10] = (uint8_t)s; f[14] = (uint8_t)st; } else { f[10] = (uint8_t)st; f[14] = (uint8_t)s; }
        rack(g, t, 15, f, tri_pos, ALL15);
        break; }
    case GM_NINE:  f[0] = 1; f[4] = 9;  rack(g, t, 9, f, diamond_pos, 0x03FE); break;
    case GM_TEN:   f[0] = 1; f[4] = 10; rack(g, t, 10, f, tri_pos, 0x07FE); break;
    case GM_SEVEN: f[0] = 1; f[3] = 7;  rack(g, t, 7, f, hex_pos, 0x00FE); break;
    case GM_ROTATION: f[0] = 1; f[10] = 2; f[14] = 3; rack(g, t, 15, f, tri_pos, ALL15); break;
    case GM_CUTTHROAT: f[0] = 1; f[10] = 6; f[14] = 11; rack(g, t, 15, f, tri_pos, ALL15); break;
    case GM_THREEBALL: f[0] = 1; f[1] = 2; f[2] = 3; rack(g, t, 3, f, tri_pos, 0x000E); break;
    default: rack(g, t, 15, f, tri_pos, ALL15); break;
    }
}

static bool spot_free(const table_t *t, fx x, fx y, int32_t id)
{
    for (int16_t i = 0; i < NUM_BALLS; i++)
        if (i != id && on(t, i) && fx_len(t->balls[i].x - x, t->balls[i].y - y) < ball_radius(i) + BALL_R)
            return false;
    return true;
}

/* Spot a ball on the foot spot, or the nearest free point behind it on the int32_t string (towards the
 * foot cushion first, then forwards). */
static void spot_ball(table_t *t, int32_t id)
{
    fx x = FOOT_SPOT_X, y = TABLE_H / 2;
    while (!spot_free(t, x, y, id) && x < TABLE_W - BALL_R - FX_ONE) x += FX_ONE / 2;
    if (!spot_free(t, x, y, id)) { x = FOOT_SPOT_X; while (!spot_free(t, x, y, id) && x > BALL_R) x -= FX_ONE / 2; }
    table_set_ball(t, id, x, y);
}

static void spot_mask(table_t *t, uint16_t m)
{
    for (int16_t i = 1; i < NUM_BALLS; i++) if (m & BIT(i)) spot_ball(t, i);
}

/* ------------------------------------------------------------------ placement */

bool game_place_anywhere(const game_t *g) { return !game_is_english(g) && g->place_anywhere; }

static bool zone_ok(const game_t *g, fx x, fx y)
{
    if (!game_place_anywhere(g) && x > BAULK_LINE_X) return false;
    return table_cushion_clear(x, y, CUE_R);
}

bool game_place_ok(const game_t *g, const table_t *t, fx x, fx y)
{
    if (game_is_english(g)) return rules_cue_placement_ok(t, x, y);
    if (!zone_ok(g, x, y)) return false;
    for (int16_t i = 1; i < NUM_BALLS; i++)
        if (on(t, i) && fx_len(t->balls[i].x - x, t->balls[i].y - y) < CUE_R + BALL_R) return false;
    return true;
}

void game_clamp_place(const game_t *g, fx *x, fx *y)
{
    if (!game_place_anywhere(g)) { rules_clamp_placement(x, y); return; }
    if (*x < CUE_R) *x = CUE_R;
    if (*x > TABLE_W - CUE_R) *x = TABLE_W - CUE_R;
    if (*y < CUE_R) *y = CUE_R;
    if (*y > TABLE_H - CUE_R) *y = TABLE_H - CUE_R;
}

bool game_find_free_spot(const game_t *g, const table_t *t, fx *x, fx *y)
{
    if (game_is_english(g)) return rules_find_free_cue_spot(t, x, y);
    static const int8_t dirs[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1} };
    fx cx = *x, cy = *y;
    game_clamp_place(g, &cx, &cy);
    for (int16_t r = 0; r <= 120; r++)
        for (int16_t k = 0; k < 8; k++) {
            fx px = cx + FX_FROM_INT(dirs[k][0] * r), py = cy + FX_FROM_INT(dirs[k][1] * r);
            if (game_place_ok(g, t, px, py)) { *x = px; *y = py; return true; }
        }
    return false;
}

void game_default_cue_pos(const game_t *g, const table_t *t, fx *x, fx *y)
{
    if (game_is_english(g)) { rules_default_cue_pos(t, x, y); return; }
    *x = DEFAULT_CUE_X; *y = TABLE_H / 2;
    game_find_free_spot(g, t, x, y);
}

/* ------------------------------------------------------------------ flow */

void game_init(game_t *g, const game_config_t *cfg)
{
    memset(g, 0, sizeof *g);
    g->cfg = *cfg;
    match_init(&g->eng, &g->cfg.eng);
    g->winner = -1; g->called = -1; g->last_shooter = -1;
    g->call_pocket = -1; g->choose_seat = -1;
    g->rng = 0x1234567u;
    for (int16_t s = 0; s < GM_MAX_PLAYERS; s++) g->cpu_seat_level[s] = -1;
    for (int16_t s = 0; s < GM_MAX_PLAYERS; s++)
        g->score[s] = g->cfg.mode == GM_KILLER ? g->cfg.target : 0;
}

static void layout(game_t *g, table_t *t)
{
    table_clear(t);
    rack_for_mode(g, t);
    fx x, y;
    g->place_anywhere = false;
    game_default_cue_pos(g, t, &x, &y);
    table_place_cue(t, x, y);
    g->phase = PHASE_PLACE_CUE;
    g->is_break = true;
}

void game_new_frame(game_t *g, table_t *t, int32_t breaker)
{
    if (game_is_english(g)) {
        match_new_frame(&g->eng, t, breaker);
    } else {
        uint32_t rng = g->rng;
        game_config_t c; c = g->cfg;
        int8_t lv[GM_MAX_PLAYERS];                        /* CPU saves keep their own levels from frame to frame */
        for (int16_t s = 0; s < GM_MAX_PLAYERS; s++) lv[s] = g->cpu_seat_level[s];
        game_init(g, &c);
        for (int16_t s = 0; s < GM_MAX_PLAYERS; s++) g->cpu_seat_level[s] = lv[s];
        g->rng = rng ^ (uint32_t)(breaker * 7919);
        g->current = (int8_t)breaker;
        layout(g, t);
        g->open_table = true;
        g->push_ok = false;
    }
    g->breaker = (int8_t)breaker;
    g->winner = -1; g->end_reason = GE_NONE;
    g->last_shooter = -1; g->last_foul = 0; g->last_flags = 0; g->last_pots = 0; g->visit_run = 0;
}

phase_t game_phase(const game_t *g) { return game_is_english(g) ? g->eng.phase : g->phase; }
int32_t game_current(const game_t *g) { return game_is_english(g) ? g->eng.current : g->current; }
int32_t game_winner(const game_t *g) { return game_is_english(g) ? g->eng.winner : g->winner; }
bool game_is_break(const game_t *g) { return game_is_english(g) ? g->eng.is_break : g->is_break; }

bool game_place_cue(game_t *g, table_t *t, fx x, fx y)
{
    if (game_is_english(g)) return match_place_cue(&g->eng, t, x, y);
    if (g->phase != PHASE_PLACE_CUE || !game_place_ok(g, t, x, y)) return false;
    table_place_cue(t, x, y);
    g->phase = PHASE_AIM;
    return true;
}

bool game_needs_call(const game_t *g)
{
    return (g->cfg.mode == GM_TEN || g->cfg.mode == GM_STRAIGHT);
}

bool game_free_shot(const game_t *g)
{
    return game_is_english(g) && g->eng.phase != PHASE_FRAME_OVER && g->eng.shots_left > 1;
}

bool game_push_available(const game_t *g)
{
    return !game_is_english(g) && g->push_ok && g->phase == PHASE_AIM && !g->decide;
}

bool game_deciding(const game_t *g) { return !game_is_english(g) && g->decide && g->phase == PHASE_AIM; }

void game_decide(game_t *g, bool play_on)
{
    if (!g->decide) return;
    g->decide = false;
    if (!play_on && g->last_shooter >= 0) g->current = g->last_shooter;
}

void game_set_call_pocket(game_t *g, int32_t pocket) { g->call_pocket = (int8_t)((pocket >= 0 && pocket < 6) ? pocket : -1); }

bool game_choosing(const game_t *g) { return !game_is_english(g) && g->choose_seat >= 0 && g->phase != PHASE_FRAME_OVER; }
int32_t game_choose_seat(const game_t *g) { return g->choose_seat; }

uint8_t game_choice_mask(const game_t *g, const table_t *t)
{
    uint8_t all = 0, live = 0;
    for (int16_t grp = 1; grp <= 3; grp++) {
        bool taken = false;
        for (int16_t seat = 0; seat < 3; seat++) if (g->group[seat] == grp) taken = true;
        if (taken) continue;
        all |= (uint8_t)(1u << grp);
        if (on_mask(t) & game_group_balls(grp)) live |= (uint8_t)(1u << grp);
    }
    return live ? live : all;
}

int32_t game_cpu_choice(const game_t *g, const table_t *t)
{
    uint8_t m = game_choice_mask(g, t);
    int32_t best = -1, bn = -1;
    for (int16_t grp = 1; grp <= 3; grp++)
        if (m & (1u << grp)) { int32_t n = popc(on_mask(t) & game_group_balls(grp)); if (n > bn) { bn = n; best = grp; } }
    return best;
}

void game_snapshot(game_t *g, const table_t *t, int32_t called, bool push)
{
    for (int16_t i = 0; i < NUM_BALLS; i++) {
        g->start_x[i] = (int16_t)(t->balls[i].x >> 12);
        g->start_y[i] = (int16_t)(t->balls[i].y >> 12);
    }
    int32_t me = game_current(g);
    if (me != g->last_shooter || g->last_foul) g->visit_run = 0;
    g->last_shooter = (int8_t)me;
    g->last_break = game_is_break(g);
    if (game_is_english(g)) return;
    g->shot_was_break = g->is_break;
    g->lowest_at_start = (uint8_t)(lowest(on_mask(t)) < 0 ? 0 : lowest(on_mask(t)));
    g->on8_at_start = g->group[me] && !(on_mask(t) & us_group(g->group[me]));
    g->called = (int8_t)((called > 0 && called < NUM_BALLS && on(t, called)) ? called : -1);
    g->push_shot = push && game_push_available(g);
    g->decide = false;
    g->stalemate = false;
    g->last_foul = 0; g->last_flags = 0; g->last_pots = 0;
}

bool game_take_shot(game_t *g, table_t *t, fx dx, fx dy, fx power, fx side, fx top, int32_t called, bool push)
{
    if (game_phase(g) != PHASE_AIM || game_choosing(g)) return false;
    game_snapshot(g, t, called, push);
    if (game_is_english(g)) {
        if (!match_take_shot_spin(&g->eng, t, dx, dy, power, side, top)) return false;
        return true;
    }
    if (!table_shoot_spin(t, dx, dy, power, side, top)) return false;
    g->phase = PHASE_MOVING;
    return true;
}

/* longest pot of the shot: start position to the point where the ball dropped, 1/16 px */
static void note_longest(game_t *g, const table_t *t)
{
    g->last_longest = 0;
    for (int32_t k = 0; k < t->ev.potted_count; k++) {
        int32_t id = t->ev.potted[k];
        if (id == BALL_CUE) continue;
        int32_t dx = (int32_t)(t->balls[id].x >> 12) - g->start_x[id], dy = (int32_t)(t->balls[id].y >> 12) - g->start_y[id];
        uint16_t d = (uint16_t)fx_isqrt32((uint32_t)(dx * dx + dy * dy));
        if (d > g->last_longest) g->last_longest = d;
    }
}

/* English: fill in the shared results from the original engine's */
static void english_results(game_t *g, const table_t *t)
{
    const match_t *m = &g->eng;
    g->last_foul = m->last_foul;
    g->last_flags = m->last_rerack ? GL_RERACK : 0;
    g->last_pots = 0;
    if (!m->last_foul && !m->last_rerack) {
        group_t gr = m->group[g->last_shooter];
        for (int32_t k = 0; k < t->ev.potted_count; k++) {
            int32_t id = t->ev.potted[k];
            if (id == BALL_CUE) continue;
            if (id == BALL_BLACK) { if (m->phase == PHASE_FRAME_OVER) g->last_pots++; continue; }
            if (gr == GRP_NONE || ball_group(id) == gr) g->last_pots++;
        }
    }
    if (m->phase == PHASE_FRAME_OVER) {
        g->winner = (int8_t)m->winner;
        g->end_reason = m->end_reason == END_BLACK_POTTED ? GE_GAME_BALL : m->end_reason == END_BLACK_EARLY ? GE_EARLY_8 : GE_8_ON_FOUL;
    }
}

bool game_update(game_t *g, table_t *t)
{
    if (game_phase(g) != PHASE_MOVING) return false;
    if (game_is_english(g)) {
        if (!match_update(&g->eng, t)) return false;
        note_longest(g, t);
        english_results(g, t);
        if (g->last_pots && !g->last_foul) g->visit_run = (uint8_t)(g->visit_run + g->last_pots);
    } else {
        table_step(t);
        if (table_is_moving(t)) return false;
        note_longest(g, t);
        game_evaluate(g, t);
    }
    return true;
}

/* ------------------------------------------------------------------ evaluation */

typedef struct {
    uint16_t pots;          /* object balls potted */
    int32_t  npots;
    bool scratch;
    int32_t  first;
    bool rail;              /* a ball (cue included) reached a cushion after the first contact */
    int32_t  rail_balls;        /* object balls that touched a cushion during the shot */
    int32_t  first_pot;         /* first object ball to drop, -1 */
} shot_t;

int32_t game_pocket_of(fx x, fx y)
{
    if (fx_abs(x - TABLE_W / 2) < POCKET_MOUTH) return y < TABLE_H / 2 ? 4 : 5;
    return (x < TABLE_W / 2 ? 0 : 1) + (y < TABLE_H / 2 ? 0 : 2);
}

int32_t game_own_pocket(const game_t *g, int32_t seat)
{
    return g->cfg.mode == GM_ONEPOCKET ? (seat == 0 ? 3 : 1) : -1;
}

static void read_shot(const table_t *t, shot_t *s)
{
    const shot_events_t *ev = &t->ev;
    s->pots = 0; s->npots = 0; s->scratch = false; s->first_pot = -1;
    for (int32_t k = 0; k < ev->potted_count; k++) {
        int32_t id = ev->potted[k];
        if (id == BALL_CUE) { s->scratch = true; continue; }
        if (s->first_pot < 0) s->first_pot = id;
        s->pots |= BIT(id); s->npots++;
    }
    s->first = ev->first_contact;
    s->rail = ev->cushion_after_contact_mask != 0;
    s->rail_balls = popc(ev->cushion_mask & (uint16_t)~1u);
}

/* the standard fouls: scratch, no contact, no rail (nothing pocketed and nothing reached a cushion) */
static uint8_t basic_fouls(const shot_t *s)
{
    uint8_t f = 0;
    if (s->scratch) f |= FOUL_SCRATCH;
    if (s->first < 0) f |= FOUL_NO_CONTACT;
    else if (!s->npots && !s->rail) f |= FOUL_NO_RAIL;
    return f;
}

static void end_game(game_t *g, int32_t winner, uint8_t why)
{
    g->phase = PHASE_FRAME_OVER;
    g->winner = (int8_t)winner;
    g->end_reason = why;
}

/* hand the table over: ball in hand (kitchen or anywhere) or play the cue ball where it lies */
static void hand_over(game_t *g, table_t *t, int32_t seat, bool bih, bool anywhere)
{
    g->current = (int8_t)seat;
    if (bih || !on(t, BALL_CUE)) {
        g->phase = PHASE_PLACE_CUE;
        g->place_anywhere = bih ? anywhere : false;
        if (!on(t, BALL_CUE)) { fx x, y; game_default_cue_pos(g, t, &x, &y); table_place_cue(t, x, y); }
    } else {
        g->phase = PHASE_AIM;
    }
}

static void keep_shooting(game_t *g, table_t *t) { hand_over(g, t, g->current, false, false); }

/* call shot (10-ball, 14.1): the called ball went in, and into the called pocket if one was called */
static bool called_ok(const game_t *g, const table_t *t, const shot_t *s)
{
    if (g->called <= 0 || !(s->pots & BIT(g->called))) return false;
    return g->call_pocket < 0 || game_pocket_of(t->balls[g->called].x, t->balls[g->called].y) == g->call_pocket;
}

/* consecutive fouls: true if this one was the third */
static bool count_foul(game_t *g, int32_t me, uint8_t foul)
{
    if (!foul) { g->fouls[me] = 0; return false; }
    if (++g->fouls[me] >= 3 && g->cfg.three_foul) { g->last_foul |= FOUL_THREE; return true; }
    return false;
}

static void eval_us8(game_t *g, table_t *t, const shot_t *s)
{
    const int32_t me = g->current, opp = 1 - me;
    uint8_t foul = basic_fouls(s);
    bool pot8 = (s->pots & BIT(8)) != 0;
    if (s->first >= 0) {
        if (g->on8_at_start) { if (s->first != 8) foul |= FOUL_WRONG_FIRST; }
        else if (g->open_table) { if (s->first == 8) foul |= FOUL_WRONG_FIRST; }
        else if (!(us_group(g->group[me]) & BIT(s->first))) foul |= FOUL_WRONG_FIRST;
    }
    if (g->shot_was_break) {
        foul &= (uint8_t)~(FOUL_NO_RAIL | FOUL_WRONG_FIRST);
        g->is_break = false;
        if (!s->npots && s->rail_balls < 4 && !s->scratch) {   /* illegal break: re-rack, the other player breaks */
            g->last_flags |= GL_RERACK; g->last_foul = FOUL_BAD_BREAK;
            layout(g, t); g->current = (int8_t)opp;
            return;
        }
        g->last_foul = foul;
        if (pot8) { spot_ball(t, 8); g->last_flags |= GL_RESPOT; }
        if (foul) hand_over(g, t, opp, true, false);           /* scratch on the break: behind the line */
        else if (s->npots) { g->last_pots = (uint8_t)s->npots; keep_shooting(g, t); }
        else hand_over(g, t, opp, false, false);
        return;
    }
    g->last_foul = foul;
    if (pot8) {
        if (g->on8_at_start && !foul) { g->last_pots = 1; end_game(g, me, GE_GAME_BALL); }
        else end_game(g, opp, g->on8_at_start ? GE_8_ON_FOUL : GE_EARLY_8);
        return;
    }
    if (foul) { hand_over(g, t, opp, true, true); return; }
    uint16_t obj = s->pots & (uint16_t)~BIT(8);
    if (g->open_table && obj) {
        int32_t grp = (BIT(s->first_pot) & us_group(1)) ? 1 : 2;
        g->group[me] = (uint8_t)grp; g->group[opp] = (uint8_t)(3 - grp); g->open_table = false;
        g->last_pots = (uint8_t)popc(obj & us_group(grp));
        keep_shooting(g, t);
        return;
    }
    uint16_t mine = obj & us_group(g->group[me]);
    g->last_pots = (uint8_t)popc(mine);
    if (mine) keep_shooting(g, t); else hand_over(g, t, opp, false, false);
}

/* 9-ball, 10-ball, 7-ball */
static void eval_nine(game_t *g, table_t *t, const shot_t *s)
{
    const int32_t me = g->current, opp = 1 - me, gb = game_ball(g->cfg.mode);
    const bool potgb = (s->pots & BIT(gb)) != 0;
    const bool was_break = g->shot_was_break;
    g->is_break = false;
    g->push_ok = was_break && g->cfg.push_out;

    if (g->push_shot) {                       /* push-out: only a scratch is a foul; nothing scores */
        g->push_ok = false;
        uint8_t foul = s->scratch ? FOUL_SCRATCH : 0;
        g->last_foul = foul;
        if (potgb) { spot_ball(t, gb); g->last_flags |= GL_RESPOT; }
        if (count_foul(g, me, foul)) { end_game(g, opp, GE_THREE_FOULS); return; }
        if (foul) { hand_over(g, t, opp, true, true); return; }
        g->last_flags |= GL_PUSH;
        hand_over(g, t, opp, false, false);
        g->decide = true;
        return;
    }
    uint8_t foul = basic_fouls(s);
    if (s->first >= 0 && s->first != g->lowest_at_start) foul |= FOUL_WRONG_FIRST;
    if (was_break && !foul && !s->npots && s->rail_balls < 4) foul |= FOUL_BAD_BREAK;
    if (was_break) foul &= (uint8_t)~FOUL_NO_RAIL;
    g->last_foul = foul;
    bool three = count_foul(g, me, foul);
    if (foul) {
        if (potgb) { spot_ball(t, gb); g->last_flags |= GL_RESPOT; }
        if (three) { end_game(g, opp, GE_THREE_FOULS); return; }
        hand_over(g, t, opp, true, true);
        return;
    }
    if (g->cfg.mode == GM_TEN) {
        if (was_break) {
            if (potgb) { spot_ball(t, gb); g->last_flags |= GL_RESPOT; }
            g->last_pots = (uint8_t)popc(s->pots & (uint16_t)~BIT(gb));
            if (s->npots) keep_shooting(g, t); else hand_over(g, t, opp, false, false);
            return;
        }
        bool called_in = called_ok(g, t, s);
        if (called_in && g->called == gb) { g->last_pots = (uint8_t)s->npots; end_game(g, me, GE_GAME_BALL); return; }
        if (potgb) { spot_ball(t, gb); g->last_flags |= GL_RESPOT; }
        if (called_in) { g->last_pots = (uint8_t)popc(s->pots & (uint16_t)~BIT(gb)); keep_shooting(g, t); return; }
        if (s->npots) g->last_flags |= GL_MISSCALL;
        hand_over(g, t, opp, false, false);
        g->decide = s->npots > 0;                  /* a ball went in that was not called: opponent's option */
        return;
    }
    g->last_pots = (uint8_t)s->npots;
    if (potgb) { end_game(g, me, GE_GAME_BALL); return; }
    if (s->npots) keep_shooting(g, t); else hand_over(g, t, opp, false, false);
}

static void eval_rotation(game_t *g, table_t *t, const shot_t *s)
{
    const int32_t me = g->current, opp = 1 - me;
    uint8_t foul = basic_fouls(s);
    if (s->first >= 0 && s->first != g->lowest_at_start) foul |= FOUL_WRONG_FIRST;
    if (g->shot_was_break) foul &= (uint8_t)~FOUL_NO_RAIL;
    g->is_break = false;
    g->last_foul = foul;
    if (foul) {
        if (s->pots) { spot_mask(t, s->pots); g->last_flags |= GL_RESPOT; }
        hand_over(g, t, opp, true, true);
        return;
    }
    int32_t pts = 0;
    for (int16_t i = 1; i < NUM_BALLS; i++) if (s->pots & BIT(i)) pts += i;
    g->score[me] = (int16_t)(g->score[me] + pts);
    g->last_pots = (uint8_t)s->npots;
    if (g->score[me] >= 61) { end_game(g, me, GE_SCORE); return; }
    if (!on_mask(t)) { end_game(g, g->score[opp] > g->score[me] ? opp : me, GE_SCORE); return; }
    if (s->npots) keep_shooting(g, t); else hand_over(g, t, opp, false, false);
}

/* 14.1: re-rack the pocketed balls when one object ball is left (all 15 if none) */
static void straight_rerack(game_t *g, table_t *t)
{
    uint16_t left = on_mask(t);
    if (popc(left) > 1) return;
    int32_t keep = lowest(left);
    bool cue_in = false, ball_in = false;
    for (int16_t s = 0; s < 15; s++) {
        fx x, y; tri_pos(s, &x, &y);
        if (s == 0 && keep > 0) continue;
        if (on(t, BALL_CUE) && fx_len(t->balls[BALL_CUE].x - x, t->balls[BALL_CUE].y - y) < CUE_R + BALL_R) cue_in = true;
        if (keep > 0 && fx_len(t->balls[keep].x - x, t->balls[keep].y - y) < 2 * BALL_R) ball_in = true;
    }
    if (ball_in) table_set_ball(t, keep, TABLE_W / 4, TABLE_H / 2);          /* the head spot */
    if (cue_in) t->balls[BALL_CUE].state = BALL_POTTED;
    uint8_t f[15] = { 0 };
    uint16_t balls = (uint16_t)(ALL15 & ~(keep > 0 ? BIT(keep) : 0));
    if (keep > 0 && !ball_in) {                                               /* apex left empty */
        uint8_t pool[15]; int32_t np = 0;
        for (int16_t i = 1; i < NUM_BALLS; i++) if (balls & BIT(i)) pool[np++] = (uint8_t)i;
        for (int32_t s = 1, k = 0; s < 15 && k < np; s++, k++) { fx x, y; tri_pos(s, &x, &y); table_set_ball(t, pool[k], x, y); }
    } else {
        if (keep > 0) balls = ALL15 & (uint16_t)~BIT(keep);
        rack(g, t, 15, f, tri_pos, balls);
    }
    g->last_flags |= GL_RERACK;
    if (cue_in) { g->phase = PHASE_PLACE_CUE; g->place_anywhere = false; fx x, y; game_default_cue_pos(g, t, &x, &y); table_place_cue(t, x, y); }
}

static void eval_straight(game_t *g, table_t *t, const shot_t *s)
{
    const int32_t me = g->current, opp = 1 - me;
    uint8_t foul = basic_fouls(s);
    bool called_in = called_ok(g, t, s);
    if (g->shot_was_break) {
        g->is_break = false;
        foul &= (uint8_t)~FOUL_NO_RAIL;
        bool cue_rail = (t->ev.cushion_mask & 1u) != 0;
        if (!foul && !called_in && !(s->rail_balls >= 2 && cue_rail)) {
            g->last_foul = FOUL_BAD_BREAK;
            g->score[me] = (int16_t)(g->score[me] - 2);
            if (s->pots) { spot_mask(t, s->pots); g->last_flags |= GL_RESPOT; }
            hand_over(g, t, opp, false, false);
            return;
        }
    }
    g->last_foul = foul;
    if (foul) {
        g->score[me]--;
        if (s->pots) { spot_mask(t, s->pots); g->last_flags |= GL_RESPOT; }
        if (count_foul(g, me, foul)) {           /* third foul: -15 more, all 15 re-racked, offender breaks */
            g->score[me] = (int16_t)(g->score[me] - 15);
            g->fouls[me] = 0;
            layout(g, t);
            g->current = (int8_t)me;
            g->last_flags |= GL_RERACK;
            return;
        }
        hand_over(g, t, opp, s->scratch, false);
        return;
    }
    g->fouls[me] = 0;
    if (!called_in) {
        if (s->pots) { spot_mask(t, s->pots); g->last_flags |= GL_RESPOT; }
        if (s->npots) g->last_flags |= GL_MISSCALL;
        hand_over(g, t, opp, false, false);
        straight_rerack(g, t);
        if (g->phase == PHASE_PLACE_CUE) g->current = (int8_t)opp;
        return;
    }
    g->score[me] = (int16_t)(g->score[me] + s->npots);
    g->last_pots = (uint8_t)s->npots;
    if (g->score[me] >= g->cfg.target) { end_game(g, me, GE_SCORE); return; }
    keep_shooting(g, t);
    straight_rerack(g, t);
}

static void eval_onepocket(game_t *g, table_t *t, const shot_t *s)
{
    const int32_t me = g->current, opp = 1 - me;
    const int32_t mine = game_own_pocket(g, me), theirs = game_own_pocket(g, opp);
    uint8_t foul = basic_fouls(s);
    g->is_break = false;
    g->last_foul = foul;
    int32_t in_mine = 0;
    uint16_t spot_now = 0;
    for (int16_t i = 1; i < NUM_BALLS; i++) {
        if (!(s->pots & BIT(i))) continue;
        int32_t p = game_pocket_of(t->balls[i].x, t->balls[i].y);
        if (p == mine) { if (foul) spot_now |= BIT(i); else { g->score[me]++; in_mine++; } }
        else if (p == theirs) { if (s->scratch) spot_now |= BIT(i); else g->score[opp]++; }
        else g->spot_later |= BIT(i);
    }
    if (foul) g->score[me]--;
    g->last_pots = (uint8_t)in_mine;
    if (spot_now) { spot_mask(t, spot_now); g->last_flags |= GL_RESPOT; }
    if (count_foul(g, me, foul)) { end_game(g, opp, GE_THREE_FOULS); return; }
    if (g->score[me] >= g->cfg.target) { end_game(g, me, GE_SCORE); return; }
    if (g->score[opp] >= g->cfg.target) { end_game(g, opp, GE_SCORE); return; }
    if (!foul && in_mine) {
        if (!on_mask(t) && g->spot_later) { spot_mask(t, g->spot_later); g->spot_later = 0; g->last_flags |= GL_RESPOT; }
        keep_shooting(g, t);
        return;
    }
    if (g->spot_later) { spot_mask(t, g->spot_later); g->spot_later = 0; g->last_flags |= GL_RESPOT; }
    hand_over(g, t, opp, s->scratch, false);
}

/* cut-throat: who is out (a chosen group with nothing left), who came back, and the end of the game */
static bool cut_settle(game_t *g, const table_t *t, uint8_t before_out, int32_t me)
{
    uint16_t now = on_mask(t);
    g->out_mask = 0;
    for (int16_t seat = 0; seat < 3; seat++) if (g->group[seat] && !(now & cut_group(g, seat))) g->out_mask |= (uint8_t)(1u << seat);
    if (g->out_mask & ~before_out) g->last_flags |= GL_OUT;
    if (before_out & ~g->out_mask) g->last_flags |= GL_BACK;
    int32_t alive = 0, last = me;
    for (int16_t seat = 0; seat < 3; seat++) if (!(g->out_mask & (1u << seat))) { alive++; last = seat; }
    if (alive <= 1) { end_game(g, alive ? last : me, GE_LAST_STANDING); return true; }
    return false;
}

/* give `seat` group `grp`; when only one seat and one group are left, they go together */
static void cut_assign(game_t *g, int32_t seat, int32_t grp)
{
    g->group[seat] = (uint8_t)grp;
    int32_t free_seat = -1, n_free = 0;
    for (int16_t s2 = 0; s2 < 3; s2++) if (!g->group[s2]) { free_seat = s2; n_free++; }
    if (n_free == 1) {
        int32_t left = 6 - g->group[0] - g->group[1] - g->group[2];   /* 1+2+3 minus the two taken */
        g->group[free_seat] = (uint8_t)left;
    }
}

void game_choose(game_t *g, table_t *t, int32_t grp)
{
    if (!game_choosing(g) || !(game_choice_mask(g, t) & (1u << grp))) return;
    int32_t seat = g->choose_seat;
    g->choose_seat = -1;
    cut_assign(g, seat, grp);
    uint8_t before = g->out_mask;
    if (cut_settle(g, t, before, seat)) return;
    if (g->out_mask & (1u << g->current)) {                  /* chose a group with nothing left: out at once */
        int32_t nx = next_seat(g, g->current);
        hand_over(g, t, nx, false, false);
    }
}

static void eval_cutthroat(game_t *g, table_t *t, const shot_t *s)
{
    const int32_t me = g->current;
    uint16_t opp_balls = (uint16_t)(ALL15 & ~cut_group(g, me));   /* no group yet: every ball */
    uint8_t foul = basic_fouls(s);
    const bool was_break = g->shot_was_break;
    if (was_break) {
        g->is_break = false;
        foul &= (uint8_t)~FOUL_NO_RAIL;
        if (!foul && !s->npots && s->rail_balls < 4) {          /* not an open break: re-rack, next player breaks */
            g->last_flags |= GL_RERACK; g->last_foul = FOUL_BAD_BREAK;
            layout(g, t); g->current = (int8_t)next_seat(g, me);
            return;
        }
    } else if (s->first >= 0 && !(opp_balls & BIT(s->first))) foul |= FOUL_WRONG_FIRST;
    g->last_foul = foul;
    uint8_t before_out = g->out_mask;
    if (foul) {
        uint16_t back = s->pots & opp_balls;                  /* opponents' balls go back, the shooter's stay down */
        for (int16_t seat = 0; seat < 3; seat++) {                /* penalty: one ball of each opponent's group returns */
            if (seat == me || !g->group[seat]) continue;
            uint16_t off = (uint16_t)(cut_group(g, seat) & ~on_mask(t) & ~back);
            if (off) back |= BIT(lowest(off));
        }
        if (back) { spot_mask(t, back); g->last_flags |= GL_RESPOT; }
    } else {
        g->last_pots = (uint8_t)s->npots;
        /* the first legal pot after the break by a player without a group: they choose one */
        if (!was_break && s->npots && !g->group[me]) {
            uint8_t m = game_choice_mask(g, t);
            if (popc(m) == 1) cut_assign(g, me, lowest((uint16_t)m) );
            else g->choose_seat = (int8_t)me;
        }
    }
    if (cut_settle(g, t, before_out, me)) return;
    bool own_last = (g->out_mask & (1u << me)) != 0;
    if (!foul && s->npots && !own_last) { keep_shooting(g, t); return; }
    hand_over(g, t, next_seat(g, me), false, false);
    if (s->scratch) { g->phase = PHASE_PLACE_CUE; g->place_anywhere = false; }
}

static void eval_killer(game_t *g, table_t *t, const shot_t *s)
{
    const int32_t me = g->current;
    bool lose = false, bih = false, again = false;
    uint8_t foul = 0;
    if (s->scratch) foul |= FOUL_SCRATCH;
    if (s->first < 0) foul |= FOUL_NO_CONTACT;
    g->last_foul = foul;
    if (g->shot_was_break) {
        g->is_break = false;
        if (s->scratch) { lose = true; bih = true; }
        else if (!s->npots) again = true;      /* nothing down on the break: shoot again, no life lost */
    } else if (s->scratch) { lose = true; bih = true; }   /* scratch: a life, next player in hand behind the line */
    else if (!s->npots || foul) lose = true;   /* potted: safe; the next player plays from where the cue ball lies */
    g->last_pots = foul ? 0 : (uint8_t)s->npots;
    if (lose) {
        g->last_flags |= GL_LIFE;
        if (--g->score[me] <= 0) { g->score[me] = 0; g->out_mask |= (uint8_t)(1u << me); g->last_flags |= GL_OUT; }
    }
    int32_t alive = 0, last = me;
    for (int32_t seat = 0; seat < game_seats(g); seat++) if (!(g->out_mask & (1u << seat))) { alive++; last = seat; }
    if (alive <= 1) { end_game(g, last, GE_LAST_STANDING); return; }
    int32_t next = again ? me : next_seat(g, me);
    if (!on_mask(t)) {                         /* last ball gone: re-rack, the next player breaks */
        layout(g, t);
        g->current = (int8_t)next;
        g->last_flags |= GL_RERACK;
        return;
    }
    hand_over(g, t, next, bih, false);
}

static void eval_threeball(game_t *g, table_t *t, const shot_t *s)
{
    const int32_t me = g->current;
    uint8_t foul = 0;
    if (s->scratch) foul |= FOUL_SCRATCH;
    if (s->first < 0) foul |= FOUL_NO_CONTACT;
    g->last_foul = foul;
    g->is_break = false;
    g->score[me] = (int16_t)(g->score[me] + 1 + (foul ? 1 : 0));
    g->last_pots = (uint8_t)s->npots;
    bool cleared = !on_mask(t);
    if (!cleared && g->score[me] < g->cfg.target) { hand_over(g, t, me, s->scratch, false); return; }
    if (g->score[me] > g->cfg.target) g->score[me] = g->cfg.target;
    g->done_mask |= (uint8_t)(1u << me);
    g->last_flags |= GL_INNING;
    int32_t n = game_seats(g);
    if (popc(g->done_mask) >= n) {
        /* everyone still in has played: the fewest strokes wins. A tie is not the first seat's (the host's):
           the tied players play off - another rack each from 0 strokes, the rest are out (out_mask) - until one
           has fewer. GL_INNING + GL_OUT marks the start of a play-off for the message. */
        int32_t best = -1;
        for (int16_t seat = 0; seat < n; seat++)
            if (!(g->out_mask & (1u << seat)) && (best < 0 || g->score[seat] < g->score[best])) best = seat;
        uint8_t tied = 0;
        for (int16_t seat = 0; seat < n; seat++)
            if (!(g->out_mask & (1u << seat)) && g->score[seat] == g->score[best]) tied |= (uint8_t)(1u << seat);
        if (popc(tied) <= 1) { end_game(g, best, GE_STROKES); return; }
        g->out_mask |= (uint8_t)~tied & (uint8_t)((1u << n) - 1);
        g->done_mask = g->out_mask;
        for (int16_t seat = 0; seat < n; seat++) if (tied & (1u << seat)) g->score[seat] = 0;
        g->last_flags |= GL_OUT;
        layout(g, t);
        g->current = (int8_t)best;                   /* the first tied seat breaks the play-off */
        return;
    }
    layout(g, t);
    int32_t next = (me + 1) % n;
    while (g->done_mask & (1u << next)) next = (next + 1) % n;
    g->current = (int8_t)next;
}

static void eval_practice(game_t *g, table_t *t, const shot_t *s)
{
    g->score[0]++;
    g->is_break = false;
    g->last_foul = s->scratch ? FOUL_SCRATCH : 0;
    g->last_pots = (uint8_t)s->npots;
    if (!on_mask(t)) { end_game(g, 0, GE_CLEARED); return; }
    hand_over(g, t, 0, s->scratch, true);
}

void game_evaluate(game_t *g, table_t *t)
{
    if (game_is_english(g)) {
        match_evaluate(&g->eng, t); english_results(g, t);
        if (g->last_pots && !g->last_foul) g->visit_run = (uint8_t)(g->visit_run + g->last_pots);
        return;
    }
    shot_t s;
    read_shot(t, &s);
    g->decide = false;
    switch (g->cfg.mode) {
    case GM_US8:       eval_us8(g, t, &s); break;
    case GM_NINE: case GM_TEN: case GM_SEVEN: eval_nine(g, t, &s); break;
    case GM_ROTATION:  eval_rotation(g, t, &s); break;
    case GM_STRAIGHT:  eval_straight(g, t, &s); break;
    case GM_ONEPOCKET: eval_onepocket(g, t, &s); break;
    case GM_CUTTHROAT: eval_cutthroat(g, t, &s); break;
    case GM_KILLER:    eval_killer(g, t, &s); break;
    case GM_THREEBALL: eval_threeball(g, t, &s); break;
    default:           eval_practice(g, t, &s); break;
    }
    if (g->cfg.mode != GM_NINE && g->cfg.mode != GM_TEN && g->cfg.mode != GM_SEVEN) g->push_ok = false;
    g->push_shot = false;
    g->call_pocket = -1;
    if (g->last_pots && !g->last_foul) g->visit_run = (uint8_t)(g->visit_run + g->last_pots);
    /* stalemate: no progress for GM_STALEMATE shots -> the original breaker breaks a new rack */
    g->dry_shots = s.npots ? 0 : (uint8_t)(g->dry_shots + 1);
    if (g->dry_shots >= GM_STALEMATE && g->phase != PHASE_FRAME_OVER && g->cfg.mode != GM_KILLER &&
        g->cfg.mode != GM_THREEBALL && g->cfg.mode != GM_PRACTICE) {
        int16_t keep[GM_MAX_PLAYERS];
        for (int16_t i = 0; i < GM_MAX_PLAYERS; i++) keep[i] = g->score[i];
        bool cumulative = g->cfg.mode == GM_ROTATION || g->cfg.mode == GM_STRAIGHT || g->cfg.mode == GM_ONEPOCKET;
        int32_t br = g->breaker;
        game_new_frame(g, t, br);
        if (cumulative && g->cfg.mode != GM_ROTATION) for (int16_t i = 0; i < GM_MAX_PLAYERS; i++) g->score[i] = keep[i];
        g->last_flags = GL_RERACK;
        g->stalemate = true;
    }
}

/* ------------------------------------------------------------------ targets */

bool game_legal_target(const game_t *g, const table_t *t, int32_t id)
{
    if (game_is_english(g)) return rules_legal_target(&g->eng, t, id);
    if (id <= 0 || id >= NUM_BALLS || !on(t, id)) return false;
    const int32_t me = g->current;
    switch (g->cfg.mode) {
    case GM_US8:
        if (g->open_table) return id != 8;
        if (!(on_mask(t) & us_group(g->group[me]))) return id == 8;
        return (us_group(g->group[me]) & BIT(id)) != 0;
    case GM_NINE: case GM_TEN: case GM_SEVEN: case GM_ROTATION:
        return g->push_shot || id == lowest(on_mask(t));
    case GM_CUTTHROAT:
        return g->is_break || !(cut_group(g, me) & BIT(id));
    default:
        return true;
    }
}

uint16_t game_legal_mask(const game_t *g, const table_t *t)
{
    uint16_t m = 0;
    for (int16_t i = 1; i < NUM_BALLS; i++) if (game_legal_target(g, t, i)) m |= BIT(i);
    return m;
}

int32_t game_ball_on(const game_t *g, const table_t *t)
{
    return (!game_is_english(g) && rotation_mode(g->cfg.mode)) ? lowest(on_mask(t)) : -1;
}

static int32_t dist2(const table_t *t, int32_t id)
{
    const ball_t *cue = &t->balls[BALL_CUE];
    int32_t dx = (int32_t)((t->balls[id].x - cue->x) >> 16), dy = (int32_t)((t->balls[id].y - cue->y) >> 16);
    return dx * dx + dy * dy;
}

int32_t game_next_legal(const game_t *g, const table_t *t, int32_t after)
{
    if (game_is_english(g)) return rules_next_legal(&g->eng, t, after);
    if (!on(t, BALL_CUE)) return -1;
    if (after > 0 && !game_legal_target(g, t, after)) after = -1;
    int32_t ad = after > 0 ? dist2(t, after) : 0;
    int32_t first = -1, fd = 0x7fffffff, best = -1, bd = 0x7fffffff;
    for (int16_t id = 1; id < NUM_BALLS; id++) {
        if (!game_legal_target(g, t, id)) continue;
        int32_t d = dist2(t, id);
        if (d < fd) { fd = d; first = id; }
        if (after > 0 && (d > ad || (d == ad && id > after)) && d < bd) { bd = d; best = id; }
    }
    return after > 0 && best >= 0 ? best : first;
}

int32_t game_legal_rank(const game_t *g, const table_t *t, int32_t id, int32_t *count)
{
    if (game_is_english(g)) return rules_legal_rank(&g->eng, t, id, count);
    int32_t n = 0, rank = 0;
    if (!on(t, BALL_CUE) || !game_legal_target(g, t, id)) { if (count) *count = 0; return 0; }
    int32_t d0 = dist2(t, id);
    for (int16_t k = 1; k < NUM_BALLS; k++) {
        if (!game_legal_target(g, t, k)) continue;
        n++;
        int32_t d = dist2(t, k);
        if (d < d0 || (d == d0 && k <= id)) rank++;
    }
    if (count) *count = n;
    return rank;
}

/* ------------------------------------------------------------------ computer player */

void game_cpu_begin(const game_t *g, cpu_t *c, const table_t *t, uint32_t seed)
{
    cpu_set_level(game_seat_level(g, g->current));
    if (game_is_english(g)) { cpu_begin(c, &g->eng, t, seed); return; }
    int32_t own = game_own_pocket(g, g->current);
    uint8_t pockets = own >= 0 ? (uint8_t)(1u << own) : 0x3F;
    uint16_t avoid = g->cfg.mode == GM_CUTTHROAT ? cut_group(g, g->current) : 0;
    uint16_t prefer = 0;
    int32_t gb = game_ball(g->cfg.mode);
    if (gb && g->cfg.mode != GM_TEN && on(t, gb)) prefer = BIT(gb);
    fx bx = FOOT_SPOT_X, by = TABLE_H / 2;
    cpu_begin_custom(c, t, g->is_break ? 0 : game_legal_mask(g, t), pockets, prefer, avoid, g->is_break, bx, by, seed);
    cpu_enable_kicks(c);
    cpu_set_dry(c, g->dry_shots);
    cpu_allow_push(c, game_push_available(g));
}

bool game_cpu_play_on(const game_t *g, const table_t *t)
{
    /* below PRO the CPU always plays on; PRO plays on only with a decent pot on, else passes it back */
    if (game_seat_level(g, g->current) < CPU_PRO) return true;
    int32_t own = game_own_pocket(g, g->current);
    uint16_t avoid = g->cfg.mode == GM_CUTTHROAT ? cut_group(g, g->current) : 0;
    return cpu_worth_playing(t, game_legal_mask(g, t), own >= 0 ? (uint8_t)(1u << own) : 0x3F, avoid);
}

void game_cpu_place(const game_t *g, const table_t *t, fx *x, fx *y)
{
    if (game_is_english(g)) { cpu_place(t, x, y); return; }
    if (game_place_anywhere(g) && !g->is_break) {
        int32_t own = game_own_pocket(g, g->current);
        if (cpu_place_free(t, game_legal_mask(g, t), own >= 0 ? (uint8_t)(1u << own) : 0x3F, x, y)) return;
    }
    game_default_cue_pos(g, t, x, y);
}

/* ------------------------------------------------------------------ text */

static const char *foul_name(uint8_t f)
{
    return (f & FOUL_THREE) ? "THIRD FOUL" : (f & FOUL_SCRATCH) ? "SCRATCH" : (f & FOUL_NO_CONTACT) ? "NO CONTACT" :
           (f & FOUL_WRONG_FIRST) ? "WRONG BALL FIRST" : (f & FOUL_NO_RAIL) ? "NO RAIL" : "BAD BREAK";
}

void game_end_message(const game_t *g, const char *const names[], char *buf, int32_t n)
{
    const char *w = names[g->winner < 0 ? 0 : g->winner];
    if (game_is_english(g)) {
        const char *why = g->eng.end_reason == END_BLACK_POTTED ? "BLACK POTTED" :
                          g->eng.end_reason == END_BLACK_EARLY ? "BLACK POTTED EARLY" : "BLACK ON A FOUL";
        mini_snprintf(buf, n, " %s WINS THE FRAME - %s", w, why);
        return;
    }
    switch (g->end_reason) {
    case GE_GAME_BALL: mini_snprintf(buf, n, " %s WINS - THE %d IS DOWN", w, (int32_t)(g->cfg.mode == GM_US8 ? 8 : game_ball(g->cfg.mode))); break;
    case GE_EARLY_8:   mini_snprintf(buf, n, " %s WINS - 8 POTTED EARLY", w); break;
    case GE_8_ON_FOUL: mini_snprintf(buf, n, " %s WINS - 8 POTTED ON A FOUL", w); break;
    case GE_THREE_FOULS: mini_snprintf(buf, n, " %s WINS - THREE FOULS", w); break;
    case GE_SCORE:     mini_snprintf(buf, n, " %s WINS WITH %d", w, (int32_t)(g->score[g->winner])); break;
    case GE_LAST_STANDING: mini_snprintf(buf, n, " %s WINS - LAST ONE STANDING", w); break;
    case GE_CLEARED:   mini_snprintf(buf, n, " RACK CLEARED IN %d SHOTS", (int32_t)(g->score[0])); break;
    case GE_STROKES:
        if (game_seats(g) == 1) mini_snprintf(buf, n, " RACK DONE IN %d STROKES", (int32_t)(g->score[0]));
        else mini_snprintf(buf, n, " %s WINS - %d STROKES", w, (int32_t)(g->score[g->winner]));
        break;
    default: mini_snprintf(buf, n, " %s WINS", w); break;
    }
}

void game_shot_message(const game_t *g, const char *const names[], char *buf, int32_t n)
{
    if (game_phase(g) == PHASE_FRAME_OVER) { game_end_message(g, names, buf, n); return; }
    const int32_t cur = game_current(g);
    const char *who = names[cur];
    if (game_is_english(g)) {          /* the original messages */
        const match_t *m = &g->eng;
        if (m->last_rerack) { mini_snprintf(buf, n, " BLACK POTTED ON THE BREAK - RE-RACK"); return; }
        if (m->last_foul) {
            const uint8_t f = m->last_foul;
            const char *what = (f & FOUL_SCRATCH) ? "IN-OFF" : (f & FOUL_NO_CONTACT) ? "NO CONTACT" :
                               (f & FOUL_WRONG_FIRST) ? "WRONG BALL FIRST" : "BAD BREAK";
            if (m->shots_left > 1) mini_snprintf(buf, n, " FOUL: %s - %s: FREE SHOT", what, who);
            else mini_snprintf(buf, n, " FOUL: %s - %s TO PLAY", what, who);
            return;
        }
        if (m->shots_left > 1) mini_snprintf(buf, n, " %s TO PLAY - %d SHOTS LEFT", who, (int32_t)(m->shots_left));
        else mini_snprintf(buf, n, " %s TO PLAY", who);
        return;
    }
    const char *shooter = names[g->last_shooter < 0 ? 0 : g->last_shooter];
    const uint8_t fl = g->last_flags;
    if (g->choose_seat >= 0 && g->phase != PHASE_FRAME_OVER) { mini_snprintf(buf, n, " %s POTTED - CHOOSE YOUR GROUP", shooter); return; }
    if (g->decide) { mini_snprintf(buf, n, (fl & GL_PUSH) ? " PUSH-OUT - %s: PLAY OR PASS?" : " BALL NOT CALLED - %s: PLAY OR PASS?", who); return; }
    if (g->last_foul == FOUL_BAD_BREAK && (fl & GL_RERACK)) { mini_snprintf(buf, n, " ILLEGAL BREAK - RE-RACK, %s BREAKS", who); return; }
    if ((fl & GL_INNING) && (fl & GL_OUT)) { mini_snprintf(buf, n, " A TIE - PLAY-OFF, %s TO BREAK", who); return; }
    if (fl & GL_INNING) { mini_snprintf(buf, n, " %s: %d STROKES - %s TO BREAK", shooter, (int32_t)(g->score[g->last_shooter]), who); return; }
    if (fl & GL_OUT) {
        if (g->cfg.mode == GM_KILLER) { mini_snprintf(buf, n, " %s IS OUT! - %s TO PLAY", shooter, who); return; }
        mini_snprintf(buf, n, " A PLAYER IS OUT - %s TO PLAY", who); return;
    }
    if (fl & GL_LIFE) { mini_snprintf(buf, n, " %s LOSES A LIFE (%d LEFT)", shooter, (int32_t)(g->score[g->last_shooter])); return; }
    if (g->last_foul) {
        const char *how = game_phase(g) == PHASE_PLACE_CUE ? "BALL IN HAND" : "TO PLAY";
        if ((g->last_foul & FOUL_THREE) && g->cfg.mode == GM_STRAIGHT) { mini_snprintf(buf, n, " THIRD FOUL: -15 - %s BREAKS", shooter); return; }
        if (g->cfg.mode == GM_CUTTHROAT && (fl & GL_RESPOT)) { mini_snprintf(buf, n, " FOUL: %s - BALLS BACK, %s %s", foul_name(g->last_foul), who, how); return; }
        mini_snprintf(buf, n, " FOUL: %s - %s %s", foul_name(g->last_foul), who, how);
        return;
    }
    if (g->stalemate) { mini_snprintf(buf, n, " STALEMATE - RE-RACK, %s BREAKS", who); return; }
    if (fl & GL_RERACK) { mini_snprintf(buf, n, " RE-RACK - %s TO PLAY", who); return; }
    if (g->fouls[cur] == 2 && g->cfg.three_foul &&
        (g->cfg.mode == GM_NINE || g->cfg.mode == GM_TEN || g->cfg.mode == GM_SEVEN || g->cfg.mode == GM_STRAIGHT || g->cfg.mode == GM_ONEPOCKET)) {
        mini_snprintf(buf, n, " %s TO PLAY - ON TWO FOULS!", who); return;
    }
    if (game_phase(g) == PHASE_PLACE_CUE && !g->is_break) { mini_snprintf(buf, n, " %s - BALL IN HAND", who); return; }
    if (g->is_break) { mini_snprintf(buf, n, " %s TO BREAK", who); return; }
    mini_snprintf(buf, n, " %s TO PLAY", who);
}

void game_seat_info(const game_t *g, const table_t *t, int32_t seat, char *buf, int32_t n, uint16_t *icons)
{
    *icons = 0; buf[0] = 0;
    if (game_is_english(g)) {
        group_t gr = g->eng.group[seat];
        if (gr == GRP_NONE) { mini_snprintf(buf, n, "OPEN"); return; }
        for (int16_t i = 1; i < NUM_BALLS; i++) if (on(t, i) && ball_group(i) == gr) *icons |= BIT(i);
        if (!*icons) *icons = BIT(BALL_BLACK);
        return;
    }
    switch (g->cfg.mode) {
    case GM_US8:
        if (g->open_table) { mini_snprintf(buf, n, "OPEN"); return; }
        *icons = on_mask(t) & us_group(g->group[seat]);
        if (!*icons) *icons = BIT(8);
        return;
    case GM_CUTTHROAT:
        if (!g->group[seat]) { mini_snprintf(buf, n, "OPEN"); return; }
        *icons = on_mask(t) & cut_group(g, seat);
        if (!*icons) mini_snprintf(buf, n, "OUT");
        return;
    case GM_NINE: case GM_TEN: case GM_SEVEN:
        if (g->fouls[seat]) mini_snprintf(buf, n, "FOULS %d", (int32_t)(g->fouls[seat]));
        return;
    case GM_KILLER:
        if (g->out_mask & (1u << seat)) mini_snprintf(buf, n, "OUT");
        else mini_snprintf(buf, n, "L%d", (int32_t)(g->score[seat]));
        return;
    case GM_THREEBALL:
        if (g->out_mask & (1u << seat)) mini_snprintf(buf, n, "OUT");      /* lost the tie's play-off draw */
        else mini_snprintf(buf, n, "%d%s", (int32_t)(g->score[seat]), (g->done_mask & (1u << seat)) ? "*" : "");
        return;
    case GM_PRACTICE:
        mini_snprintf(buf, n, "SHOTS %d", (int32_t)(g->score[0]));
        return;
    case GM_ONEPOCKET:
        mini_snprintf(buf, n, "%d %s", (int32_t)(g->score[seat]), seat == 0 ? "BTM" : "TOP");
        return;
    default:
        mini_snprintf(buf, n, "%d", (int32_t)(g->score[seat]));
        return;
    }
}
