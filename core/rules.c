#include "rules.h"

void rules_config_default(rules_config_t *cfg) BANKED
{
    cfg->ball_in_hand = true;
    cfg->shots_after_foul = 2;
    cfg->black_on_break = BLACK_BREAK_RESPOT;
    cfg->break_min_crossed_balls = 2;
}

/* ------------------------------------------------------------------ placement */

void rules_clamp_placement(fx *x, fx *y) BANKED
{
    if (*x < CUE_R)        *x = CUE_R;
    if (*x > BAULK_LINE_X) *x = BAULK_LINE_X;
    if (*y < CUE_R)        *y = CUE_R;
    if (*y > TABLE_H - CUE_R) *y = TABLE_H - CUE_R;
}

/* Behind the baulk line (centre at or behind it), clear of every cushion, nose and pocket. */
static bool zone_ok(fx x, fx y)
{
    return x <= BAULK_LINE_X && table_cushion_clear(x, y, CUE_R);
}

/* True if a ball with id `cand` centred at (x,y) overlaps no other ball on the table. */
static bool clear_of_balls(const table_t *t, fx x, fx y, int32_t cand)
{
    const fx r = ball_radius(cand);
    for (int16_t i = 0; i < NUM_BALLS; i++) {
        const ball_t *b = &t->balls[i];
        if (i == cand || b->state != BALL_ON_TABLE) continue;
        if (fx_len(b->x - x, b->y - y) < r + ball_radius(i)) return false;
    }
    return true;
}

bool rules_cue_placement_ok(const table_t *t, fx x, fx y) BANKED
{
    return zone_ok(x, y) && clear_of_balls(t, x, y, BALL_CUE);
}

bool rules_find_free_cue_spot(const table_t *t, fx *x, fx *y) BANKED
{
    static const int32_t dirs[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1} };
    fx cx = *x, cy = *y;
    rules_clamp_placement(&cx, &cy);
    for (int16_t r = 0; r <= 80; r++) {
        for (int16_t k = 0; k < 8; k++) {
            fx px = cx + FX_FROM_INT(dirs[k][0] * r);
            fx py = cy + FX_FROM_INT(dirs[k][1] * r);
            if (rules_cue_placement_ok(t, px, py)) { *x = px; *y = py; return true; }
        }
    }
    return false;
}

void rules_default_cue_pos(const table_t *t, fx *x, fx *y) BANKED
{
    *x = DEFAULT_CUE_X; *y = TABLE_H / 2;
    rules_find_free_cue_spot(t, x, y);
}

/* ------------------------------------------------------------------ groups */

int32_t rules_group_remaining(const table_t *t, group_t g) BANKED
{
    int32_t lo, hi, n = 0;
    if (g == GRP_RED)         { lo = BALL_FIRST_RED;    hi = BALL_LAST_RED; }
    else if (g == GRP_YELLOW) { lo = BALL_FIRST_YELLOW; hi = BALL_LAST_YELLOW; }
    else return 0;
    for (int32_t i = lo; i <= hi; i++) n += t->balls[i].state == BALL_ON_TABLE;
    return n;
}

/* ------------------------------------------------------------------ match flow */

void match_init(match_t *m, const rules_config_t *cfg) BANKED
{
    m->cfg = *cfg;
    if (m->cfg.shots_after_foul < 1) m->cfg.shots_after_foul = 1;
    m->phase = PHASE_PLACE_CUE;
    m->current = 0;
    m->group[0] = m->group[1] = GRP_NONE;
    m->open_table = true;
    m->is_break = true;
    m->shots_left = 0;
    m->winner = -1;
    m->end_reason = END_NONE;
    m->on_black_at_start = false;
    m->shot_was_break = false;
    m->last_foul = 0;
    m->last_rerack = false;
}

static void start_frame_layout(match_t *m, table_t *t)
{
    fx x, y;
    table_clear(t);
    table_rack(t);
    rules_default_cue_pos(t, &x, &y);
    table_place_cue(t, x, y);
    m->phase = PHASE_PLACE_CUE;
    m->is_break = true;
    m->open_table = true;
    m->group[0] = m->group[1] = GRP_NONE;
    m->shots_left = 0;
}

void match_new_frame(match_t *m, table_t *t, int32_t breaker) BANKED
{
    match_init(m, &m->cfg);
    m->current = breaker;
    start_frame_layout(m, t);
}

bool match_place_cue(match_t *m, table_t *t, fx x, fx y) BANKED
{
    if (m->phase != PHASE_PLACE_CUE) return false;
    if (!rules_cue_placement_ok(t, x, y)) return false;
    table_place_cue(t, x, y);
    m->phase = PHASE_AIM;
    return true;
}

void match_snapshot_shot(match_t *m, const table_t *t) BANKED
{
    group_t g = m->group[m->current];
    m->on_black_at_start = (g != GRP_NONE) && rules_group_remaining(t, g) == 0;
    m->shot_was_break = m->is_break;
    m->last_foul = 0;
    m->last_rerack = false;
}

bool match_take_shot_spin(match_t *m, table_t *t, fx dir_x, fx dir_y, fx power, fx side, fx top) BANKED
{
    if (m->phase != PHASE_AIM) return false;
    match_snapshot_shot(m, t);
    if (!table_shoot_spin(t, dir_x, dir_y, power, side, top)) return false;
    m->phase = PHASE_MOVING;
    return true;
}

bool match_take_shot(match_t *m, table_t *t, fx dir_x, fx dir_y, fx power) BANKED
{
    return match_take_shot_spin(m, t, dir_x, dir_y, power, 0, SPIN_ROLL_TOP);
}

bool match_update(match_t *m, table_t *t) BANKED
{
    if (m->phase != PHASE_MOVING) return false;
    table_step(t);
    if (table_is_moving(t)) return false;
    match_evaluate(m, t);
    return true;
}

/* ------------------------------------------------------------------ shot evaluation */

static int32_t popcount16(uint16_t v) { int32_t n = 0; while (v) { n += v & 1; v >>= 1; } return n; }

static bool spot_free(const table_t *t, fx x, fx y) { return clear_of_balls(t, x, y, BALL_BLACK); }

/* Put the black back on the foot spot, or the nearest free point towards the foot cushion. */
static void respot_black(table_t *t)
{
    fx x = FOOT_SPOT_X, y = TABLE_H / 2;
    while (!spot_free(t, x, y) && x < TABLE_W - BALL_R) x += FX_ONE;
    table_set_ball(t, BALL_BLACK, x, y);
}

static void assign_groups(match_t *m, int32_t player, group_t g)
{
    m->group[player] = g;
    m->group[1 - player] = (g == GRP_RED) ? GRP_YELLOW : GRP_RED;
    m->open_table = false;
}

void match_evaluate(match_t *m, table_t *t) BANKED
{
    const shot_events_t *ev = &t->ev;
    const int32_t me = m->current, opp = 1 - me;
    bool potted_cue = false, potted_black = false;
    int32_t pot_red = 0, pot_yellow = 0;

    for (int32_t k = 0; k < ev->potted_count; k++) {
        int32_t id = ev->potted[k];
        if (id == BALL_CUE) potted_cue = true;
        else if (id == BALL_BLACK) potted_black = true;
        else if (ball_group(id) == GRP_RED) pot_red++;
        else pot_yellow++;
    }

    /* ---- fouls ---- */
    uint8_t foul = 0;
    if (potted_cue) foul |= FOUL_SCRATCH;
    if (ev->first_contact < 0) {
        foul |= FOUL_NO_CONTACT;
    } else {
        bool first_black = (ev->first_contact == BALL_BLACK);
        if (m->on_black_at_start) {
            if (!first_black) foul |= FOUL_WRONG_FIRST;
        } else if (m->group[me] == GRP_NONE) {
            if (first_black) foul |= FOUL_WRONG_FIRST;           /* open table: any colour, not the black */
        } else if (first_black || ball_group(ev->first_contact) != m->group[me]) {
            foul |= FOUL_WRONG_FIRST;
        }
    }
    if (m->shot_was_break && m->cfg.break_min_crossed_balls > 0 &&
        pot_red + pot_yellow == 0 && !potted_black &&
        popcount16(ev->crossed_centre_mask & (uint16_t)~1u) < m->cfg.break_min_crossed_balls)
        foul |= FOUL_BAD_BREAK;
    m->last_foul = foul;
    m->last_rerack = false;

    /* ---- the black ---- */
    if (potted_black) {
        if (m->shot_was_break) {
            if (m->cfg.black_on_break == BLACK_BREAK_RERACK) {
                start_frame_layout(m, t);          /* same breaker, fresh rack */
                m->current = me;
                m->last_rerack = true;
                return;
            }
            respot_black(t);
        } else {
            m->phase = PHASE_FRAME_OVER;
            if (m->on_black_at_start && !foul) {
                m->winner = me;  m->end_reason = END_BLACK_POTTED;
            } else {
                m->winner = opp;
                m->end_reason = m->on_black_at_start ? END_BLACK_ON_FOUL : END_BLACK_EARLY;
            }
            return;
        }
    }

    /* ---- groups and continuing the visit ---- */
    bool keep_turn = false;
    if (!foul) {
        if (m->shot_was_break) {
            keep_turn = (pot_red + pot_yellow) > 0;            /* table stays open after the break */
        } else if (m->group[me] == GRP_NONE) {
            if (pot_red && !pot_yellow)      assign_groups(m, me, GRP_RED);
            else if (pot_yellow && !pot_red) assign_groups(m, me, GRP_YELLOW);
            keep_turn = (pot_red + pot_yellow) > 0;            /* mixed pots: stays open */
        } else {
            keep_turn = (m->group[me] == GRP_RED ? pot_red : pot_yellow) > 0;
        }
    }

    m->is_break = false;
    m->shot_was_break = false;

    if (foul) {
        m->current = opp;
        m->shots_left = m->cfg.shots_after_foul;
        m->phase = (m->cfg.ball_in_hand || potted_cue) ? PHASE_PLACE_CUE : PHASE_AIM;
    } else if (keep_turn) {
        m->shots_left = 0;                 /* a legal pot ends any owed-shot count: play on as normal */
        m->phase = PHASE_AIM;
    } else if (m->shots_left > 1) {
        m->shots_left--;                   /* still owed a shot after the earlier foul */
        m->phase = PHASE_AIM;
    } else {
        m->current = opp;
        m->shots_left = 0;
        m->phase = PHASE_AIM;
    }
}

bool rules_legal_target(const match_t *m, const table_t *t, int32_t id) BANKED
{
    if (id == BALL_CUE || t->balls[id].state != BALL_ON_TABLE) return false;
    group_t g = m->group[m->current];
    if (g == GRP_NONE) return id != BALL_BLACK;
    if (rules_group_remaining(t, g) == 0) return id == BALL_BLACK;
    return ball_group(id) == g;
}

static int32_t legal_dist2(const table_t *t, int32_t id)
{
    const ball_t *cue = &t->balls[BALL_CUE];
    int32_t dx = (int32_t)((t->balls[id].x - cue->x) >> 16), dy = (int32_t)((t->balls[id].y - cue->y) >> 16);
    return dx * dx + dy * dy;
}

int32_t rules_next_legal(const match_t *m, const table_t *t, int32_t after) BANKED
{
    if (t->balls[BALL_CUE].state != BALL_ON_TABLE) return -1;
    if (after > 0 && !rules_legal_target(m, t, after)) after = -1;
    int32_t ad = after > 0 ? legal_dist2(t, after) : 0;
    int32_t first = -1, fd = 0x7fffffff, best = -1, bd = 0x7fffffff;
    for (int16_t id = 1; id < NUM_BALLS; id++) {
        if (!rules_legal_target(m, t, id)) continue;
        int32_t d = legal_dist2(t, id);
        if (d < fd) { fd = d; first = id; }                              /* ids ascend, so ties go to the lower id */
        if (after > 0 && (d > ad || (d == ad && id > after)) && d < bd) { bd = d; best = id; }
    }
    return after > 0 && best >= 0 ? best : first;
}

int32_t rules_nearest_legal(const match_t *m, const table_t *t) BANKED
{
    return rules_next_legal(m, t, -1);
}

int32_t rules_legal_rank(const match_t *m, const table_t *t, int32_t id, int32_t *count) BANKED
{
    int32_t n = 0, rank = 0;
    if (t->balls[BALL_CUE].state != BALL_ON_TABLE || !rules_legal_target(m, t, id)) { if (count) *count = 0; return 0; }
    int32_t d0 = legal_dist2(t, id);
    for (int16_t k = 1; k < NUM_BALLS; k++) {
        if (!rules_legal_target(m, t, k)) continue;
        n++;
        int32_t d = legal_dist2(t, k);
        if (d < d0 || (d == d0 && k <= id)) rank++;
    }
    if (count) *count = n;
    return rank;
}
