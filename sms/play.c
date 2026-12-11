/* play.c - Neo-Pool SMS: the game screen (a code bank). TSS Studios.
 *
 * Controls (two buttons and PAUSE), as the Mega Drive game's:
 *   aiming      LEFT/RIGHT turn (faster when held), UP/DOWN power (64 steps, 25% to start; faster when held)
 *               1 = fine aim (LEFT/RIGHT in 1/16384-turn steps), 1 again = play the shot
 *               tap 2 = leave fine aim, or aim at the next ball
 *               hold 2 = the shot menu, one setting per direction: LEFT english (the pad moves the cue's tip on the
 *               ball), RIGHT cue height (UP/DOWN, 4 levels: with side on the ball curls), UP and DOWN spare.
 *               Let go of 2 to close it.
 *   ball in hand  the pad moves the cue ball, 1 places it
 *   PAUSE       resume / music on-off / quit
 * Every move that changes the game (placing, a shot, a decision, a group, the next game) goes through the act_*
 * functions, which also send it over the adapter in an online game (netglue.c); the other console's moves are
 * applied through the same functions (apply_remote). */
#include "common.h"
#include "sound.h"
#include "gfx.h"
#include "netglue.h"
#include "bgballs.h"
#include "guide.h"

static game_t game;
static table_t table;
static cpu_t cpu;
static uint8_t breaker;
static char names_buf[GM_MAX_PLAYERS][6];
static const char *names[GM_MAX_PLAYERS];
static char msg[34];
static uint8_t msg_dirty;

/* aim: 16384 steps a turn (0 = +x, 4096 = +y), power 0..64, spin -5..5 inside a circle, cue height 0..4 */
#define TURN       AIM16_TURN
#define POWER_START 16
#define SPIN_N     5
#define CUE_LEVELS 4
static uint16_t ang;
static uint8_t power, elev;
static int8_t spin_x, spin_y;
static bool fine;
static uint8_t menu;                       /* hold 2: 0 not open, 1 open, 2 english, 3 cue height */
static uint8_t b2_t; static bool b2_down;
static fx dir_x, dir_y;
static bool guide_ok;
static fx place_x, place_y;
static uint8_t last_pots;
static int32_t aimed_at = -1;                /* the ball the guide meets */
static int32_t aimed_target = -1;            /* the ball auto_aim last picked */

enum { ST_AIM, ST_PLACE, ST_CPU, ST_ROLL, ST_DECIDE, ST_CHOOSE, ST_OVER, ST_WAIT };
static uint8_t st;
uint16_t play_loops;                 /* (tests: main loop turns, against frames) */
static uint8_t cpu_on;            /* 0 not begun, 1 thinking, 2 showing its aim */
static uint16_t cpu_wait;
static uint8_t choose_sel;
static bool quit;

/* sprites go through a list, sent in a different order each frame: where more than 8 share a line (the rack,
 * the aim guide through it) they take turns (flicker) instead of some never showing */
static uint8_t sp_x[48], sp_y[48], sp_t[48], sp_n, sp_rot;
static void sp(uint8_t x, uint8_t y, uint8_t t) { if (sp_n < 48) { sp_x[sp_n] = x; sp_y[sp_n] = y; sp_t[sp_n] = t; sp_n++; } }
static void sp_flush(void)
{
    if (!sp_n) return;
    /* the first one (the cue ball) always goes first; the rest take turns */
    spr(sp_x[0], sp_y[0], sp_t[0]);
    if (sp_n > 1) {
        const uint8_t m = (uint8_t)(sp_n - 1);
        uint8_t i = (uint8_t)(sp_rot % m);
        sp_rot += 5;
        for (uint8_t k = 0; k < m; k++) { spr(sp_x[i + 1], sp_y[i + 1], sp_t[i + 1]); if (++i == m) i = 0; }
    }
    sp_n = 0;
}

static void set_msg(const char *s) { while (*s == ' ') s++; str_cpy(msg, s); msg_dirty = 1; }

/* ------------------------------------------------------------------ aim helpers */
static uint8_t cue_pow = 0xFF;               /* the power the cue's dots were placed for (0xFF: place them again) */
static uint8_t curl_wait;                    /* frames until a curled guide is worked out again (pad idle) */
/* a straight guide follows the aim at once; a curled one (a quarter of a second's sums) once the pad is let go */
static void dir_from_ang(void) { aim16_dir(ang, &dir_x, &dir_y); cue_pow = 0xFF; if (elev && spin_x) curl_wait = 6; else guide_ok = false; }

static int8_t current_target(void)
{
    int32_t id = game_next_legal(&game, &table, -1);
    return (int8_t)id;
}

static void auto_aim(int32_t after)
{
    int32_t id = game_next_legal(&game, &table, after);
    if (id < 0 && after >= 0) id = game_next_legal(&game, &table, -1);
    if (id < 0) {                                   /* no legal ball to name: the nearest one */
        fx bd = FX_FROM_INT(1000);
        for (uint8_t i = 1; i < NUM_BALLS; i++) {
            const ball_t *b = &table.balls[i];
            if (b->state != BALL_ON_TABLE) continue;
            fx d = fx_abs(b->x - table.balls[0].x) + fx_abs(b->y - table.balls[0].y);
            if (d < bd) { bd = d; id = i; }
        }
    }
    if (id < 0) { dir_from_ang(); return; }
    const ball_t *c = &table.balls[BALL_CUE], *b = &table.balls[id];
    ang = aim16_of(b->x - c->x, b->y - c->y);
    aimed_target = id;
    dir_from_ang();
}

static void spin_strike(fx *side, fx *top)
{
    *side = (fx)spin_x * (SPIN_MAX_OFFSET / SPIN_N);
    *top = spin_y == 0 ? SPIN_ROLL_TOP : (fx)spin_y * (SPIN_MAX_OFFSET / SPIN_N);
}

static fx shot_power(void) { return (fx)(power < 2 ? 2 : power) << 10; }      /* 0..1.0 */

static void make_guide(void)
{
    fx side, top;
    guide_ok = true;
    spin_strike(&side, &top);
    guide_make(&table, dir_x, dir_y, shot_power(), side, top, elev);
    aimed_at = gd.hit;
}

/* ------------------------------------------------------------------ drawing */
static bool numbered;                         /* game_numbered(), kept for the frame loop */
static uint8_t ball_tile(uint8_t id)
{
    if (numbered || id == 0) return id;
    if (id == BALL_BLACK) return 8;
    return id <= BALL_LAST_RED ? SPR_ENG_RED : SPR_ENG_YEL;
}

/* Balls at rest are painted into the background (bgballs.c), so only moving ones (and the cue ball) are sprites:
 * while the balls roll nothing new is painted, and a painted ball that moves becomes a sprite again. */
static bool bg_redo = true;               /* the table was drawn again: bg_sync next frame */
static uint8_t b_sx[NUM_BALLS], b_sy[NUM_BALLS], b_t[NUM_BALLS];
static uint16_t b_on, b_painted;
static void draw_balls(void)
{
    /* the balls only move while they roll; anything else that moves them (a new rack, the other console's
     * moves, the next visit) goes through start_visit or new_frame, which set bg_redo */
    const bool roll = st == ST_ROLL;
    if (roll || bg_redo) {
        bg_redo = false;
        uint16_t on = 0, bit = 2;
        const ball_t *b = table.balls + 1;
        for (uint8_t i = 1; i < NUM_BALLS; i++, b++, bit <<= 1) {
            if (b->state != BALL_ON_TABLE) continue;
            b_sx[i] = (uint8_t)(px_x(b->x) - 4); b_sy[i] = (uint8_t)(px_y(b->y) - 5); b_t[i] = ball_tile(i);
            on |= bit;
        }
        b_on = on;
        b_painted = bg_sync(b_sx, b_sy, b_t, roll ? (bg_painted() & on) : on);
    }
    const ball_t *c = table.balls;
    if (c->state == BALL_ON_TABLE) sp((uint8_t)(px_x(c->x) - 4), (uint8_t)(px_y(c->y) - 5), 0);   /* the cue ball: a sprite, first */
    uint16_t loose = b_on & ~b_painted;
    for (uint8_t i = 1; loose; i++) { loose >>= 1; if (loose & 1) sp(b_sx[i], b_sy[i], b_t[i]); }
}

static void draw_aim(void)
{
    static uint8_t cue_x[3], cue_y[3];
    if (!guide_ok) { make_guide(); cue_pow = 0xFF; }
    for (uint8_t k = 0; k < gd.n; k++) sp((uint8_t)(gd.x[k] - 4), (uint8_t)(gd.y[k] - 5), SPR_DOT);
    if (gd.gh_on) sp((uint8_t)(gd.gh_x - 4), (uint8_t)(gd.gh_y - 5), SPR_GHOST);
    /* the cue: dots behind the ball, drawn back with the power (worked out again only when something changes) */
    if (cue_pow != power) {
        cue_pow = power;
        const ball_t *c = &table.balls[BALL_CUE];
        fx d = FX_FROM_INT(5) + ((fx)((uint16_t)power * 3u) << 10);
        for (uint8_t k = 0; k < 3; k++, d += FX_FROM_INT(7)) {
            cue_x[k] = (uint8_t)(px_x(c->x - fx_mul(dir_x, d)) - 4); cue_y[k] = (uint8_t)(px_y(c->y - fx_mul(dir_y, d)) - 5);
        }
    }
    for (uint8_t k = 0; k < 3; k++) sp(cue_x[k], cue_y[k], k == 0 ? SPR_TIP : SPR_CUE);
}

static void draw_hud(void)
{
    /* top: each seat's line (game_seat_info), the player at the table in yellow */
    const uint8_t n = (uint8_t)game_seats(&game);
    char b[34];
    for (uint8_t s = 0; s < n && s < 4; s++) {
        uint16_t icons = 0;
        uint8_t k = 0;
        while (names[s][k] && k < 5) { b[k] = names[s][k]; k++; }
        b[k++] = ' ';
        game_seat_info(&game, &table, s, b + k, (int32_t)(16 - k), &icons);
        const uint8_t x = (s & 1) ? 16 : 1, y = (uint8_t)(s >> 1);
        txt_clear(x, y, 15);
        txt(x, y, b, s == (uint8_t)game_current(&game));
    }
    if (n > 4) { txt_clear(1, 2, 30); u16_to_str(n, b); txt(1, 2, "PLAYERS: ", false); txt(10, 2, b, false); }
}

static void draw_msg(void)
{
    if (!msg_dirty) return;
    msg_dirty = 0;
    txt_clear(0, 22, 32);
    txt_center(22, msg, false);
}

/* row 21: POWER [8 tiles] CUE ^n; row 23: what the buttons do now. Drawn only when they change. */
static uint8_t shown_power = 0xFF, shown_elev = 0xFF, shown_hint = 0xFF;
static void hud_forget(void) { shown_power = shown_elev = shown_hint = 0xFF; }
static void draw_power(void)
{
    if (shown_power != power) {
        shown_power = power;
        txt(1, 21, "POWER", false);
        for (uint8_t k = 0; k < 8; k++) {
            int8_t f = (int8_t)power - (int8_t)(k * 8);
            if (f < 0) f = 0; if (f > 8) f = 8;
            put_tile((uint8_t)(7 + k), 21, (uint16_t)(GFX_BAR0 + f));
        }
    }
    if (shown_elev != elev) {
        shown_elev = elev;
        char b[7] = "CUE ^0";
        if (elev) b[5] = (char)('0' + elev); else { b[4] = '-'; b[5] = 0; }
        txt_clear(16, 21, 7); txt(16, 21, b, menu == 3);
    }
}

static void hint(uint8_t id)
{
    static const char *const h[] = {
        "1:FINE AIM 2:NEXT HOLD 2:MENU",
        "FINE AIM   1:SHOOT   2:BACK",
        "<ENGLISH   2:MENU   CUE UP>",
        "ENGLISH: THE PAD MOVES THE TIP",
        "CUE HEIGHT: UP / DOWN",
        "" };
    if (shown_hint == id) return;
    shown_hint = id;
    txt_clear(0, 23, 32);
    if (h[id][0]) txt_center(23, h[id], id != 0);
}
#define HINT_NONE 5

static void draw_spin(void)
{
    /* the HUD's cue ball picture (bottom right) with the strike point */
    static const int8_t off[6] = { 0, 1, 2, 4, 5, 6 };
    const int8_t ox = spin_x < 0 ? -off[-spin_x] : off[spin_x], oy = spin_y < 0 ? -off[-spin_y] : off[spin_y];
    spr((uint8_t)(228 + ox), (uint8_t)(168 - oy), SPR_SPIN);          /* first: earlier sprites are in front */
    spr(224, 164, SPR_BIGCUE); spr(232, 164, SPR_BIGCUE + 1);
    spr(224, 172, SPR_BIGCUE + 2); spr(232, 172, SPR_BIGCUE + 3);
}

/* ------------------------------------------------------------------ the moves */
static void settle_now(void) { if (online) ng_settle(net_hash(&game, &table, breaker)); }

static bool act_place(fx x, fx y)
{
    if (!game_place_cue(&game, &table, x, y)) return false;
    if (online) ng_send(NA_PLACE, -1, -1, 0, x, y, 0, 0, 0);
    settle_now();
    return true;
}

static bool act_shot(fx dx, fx dy, fx pwr, fx side, fx top, int8_t call, int8_t callp, uint8_t el)
{
    if (game_needs_call(&game)) game_set_call_pocket(&game, callp);
    if (!game_take_shot(&game, &table, dx, dy, pwr, side, top, call, false)) return false;
    if (el) table_shot_curl(&table, (fx)el * (FX_ONE / 4));
    if (online) ng_send(NA_SHOT, call, callp, (uint8_t)(el << 1), dx, dy, pwr, side, top);
    snd_sfx(SFX_CUE, (uint8_t)(6 + (pwr >> 13)));
    last_pots = 0;
    st = ST_ROLL;
    set_msg("");
    return true;
}

static void act_decide(bool on) { game_decide(&game, on); if (online) ng_send(NA_DECIDE, -1, -1, on, 0, 0, 0, 0, 0); settle_now(); }
static void act_choose(uint8_t g) { game_choose(&game, &table, g); if (online) ng_send(NA_CHOOSE, -1, -1, g, 0, 0, 0, 0, 0); settle_now(); }

static void start_visit(void);

static void new_frame(void)
{
    table_clear(&table);
    game_new_frame(&game, &table, breaker);
    bg_redo = true;
    last_pots = 0;
}

static void act_next(void)
{
    breaker = (uint8_t)((breaker + 1) % game_seats(&game));
    new_frame();
    if (online) ng_send(NA_NEXT, -1, -1, 0, 0, 0, 0, 0, 0);
    settle_now();
}

static void apply_remote(const net_act_t *a)
{
    const bool keep = online;
    online = false;                                  /* the act_* calls mustn't send it back */
    switch (a->kind) {
    case NA_PLACE:  act_place(a->a, a->b); break;
    case NA_SHOT:   act_shot(a->a, a->b, a->c, a->d, a->e, a->called, a->call_pocket, (uint8_t)(a->flag >> 1)); break;
    case NA_DECIDE: act_decide(a->flag != 0); break;
    case NA_CHOOSE: act_choose(a->flag); break;
    case NA_NEXT:   act_next(); break;
    default: break;
    }
    online = keep;
    if (a->kind != NA_SHOT || game_phase(&game) != PHASE_MOVING) settle_now();
}

/* ------------------------------------------------------------------ whose turn, and what now */
static bool seat_cpu(uint8_t s) { return game_seat_cpu(&game, s); }
static bool seat_here(uint8_t s) { return !online || ng_seat_local(s); }

static void start_visit(void)
{
    const uint8_t s = (uint8_t)game_current(&game);
    bg_redo = true;
    power = POWER_START; spin_x = spin_y = 0; elev = 0; fine = false; menu = 0; b2_down = false;
    gd.gh_on = false; gd.n = 0; cpu_on = 0;
    if (game_phase(&game) == PHASE_FRAME_OVER) { st = ST_OVER; return; }
    if (game_choosing(&game)) { st = ST_CHOOSE; choose_sel = 0; return; }
    if (game_deciding(&game)) { st = ST_DECIDE; return; }
    if (!seat_here(s)) { st = ST_WAIT; return; }
    if (game_phase(&game) == PHASE_PLACE_CUE) {
        if (seat_cpu(s)) { st = ST_CPU; return; }
        game_default_cue_pos(&game, &table, &place_x, &place_y);
        st = ST_PLACE; return;
    }
    if (seat_cpu(s)) { st = ST_CPU; return; }
    auto_aim(-1);
    st = ST_AIM;
}

static void end_shot(void)
{
    char b[34];
    game_shot_message(&game, names, b, 32);
    set_msg(b);
    if (game.last_foul) snd_sfx(SFX_FOUL, 12);
    if (game_phase(&game) == PHASE_FRAME_OVER) {
        game_end_message(&game, names, b, 32);
        set_msg(b);
        snd_sfx(SFX_WIN, 12);
    }
    settle_now();
    draw_hud();
    start_visit();
}

/* ------------------------------------------------------------------ the states */
/* LEFT/RIGHT, UP/DOWN held: how much this frame (0 most frames at first, then faster) */
static uint8_t held_lr, held_ud;
static uint8_t speed_of(uint8_t *held, bool down, bool pressed, const uint8_t *steps)
{
    if (!down) { *held = 0; return 0; }
    if (*held < 255) (*held)++;
    if (pressed) return steps[0];
    if (*held > 90) return steps[3];
    if (*held > 40) return steps[2];
    if (*held > 14) return (*held & 1) ? steps[1] : 0;
    return 0;
}

static bool spin_ok(int8_t x, int8_t y) { return x * x + y * y <= SPIN_N * SPIN_N + 1; }

static void shoot(void)
{
    fx side, top;
    spin_strike(&side, &top);
    if (!guide_ok) make_guide();
    const int8_t call = (int8_t)(aimed_at > 0 ? aimed_at : current_target());
    int8_t callp = -1;
    if (game_needs_call(&game) && aimed_at > 0) {        /* the pocket the object ball is heading for */
        const ball_t *b = &table.balls[aimed_at];
        callp = (int8_t)game_pocket_of(b->x + (b->x - gd.gh_fx) * 6, b->y + (b->y - gd.gh_fy) * 6);
    }
    act_shot(dir_x, dir_y, shot_power(), side, top, call, callp, elev);
}

static void shot_menu(void)
{
    if (menu <= 1) {
        if (pad_pressed & K_LEFT) { menu = 2; snd_sfx(SFX_SELECT, 8); return; }
        if (pad_pressed & K_RIGHT) { menu = 3; shown_elev = 0xFF; snd_sfx(SFX_SELECT, 8); return; }
        if (menu == 0 && (b2_t >= 12 || (pad_pressed & (K_UP | K_DOWN)))) menu = 1;   /* UP/DOWN: spare */
        return;
    }
    if (menu == 2) {
        int8_t x = spin_x, y = spin_y;
        if (repeat_key(K_UP)) y++;
        if (repeat_key(K_DOWN)) y--;
        if (repeat_key(K_LEFT)) x--;
        if (repeat_key(K_RIGHT)) x++;
        if (x > SPIN_N) x = SPIN_N; if (x < -SPIN_N) x = -SPIN_N;
        if (y > SPIN_N) y = SPIN_N; if (y < -SPIN_N) y = -SPIN_N;
        if ((x != spin_x || y != spin_y) && spin_ok(x, y)) { spin_x = x; spin_y = y; curl_wait = 6; snd_sfx(SFX_MOVE, 4); }
        return;
    }
    if ((pad_pressed & K_UP) && elev < CUE_LEVELS) { elev++; curl_wait = 6; snd_sfx(SFX_MOVE, 6); }
    if ((pad_pressed & K_DOWN) && elev > 0) { elev--; curl_wait = 6; snd_sfx(SFX_MOVE, 6); }
}

static void do_aim(void)
{
    /* button 2: a tap leaves fine aim (or aims at the next ball), a hold opens the shot menu */
    if (pad_pressed & K_2) { b2_down = true; b2_t = 0; menu = 0; }
    if (b2_down) {
        if (pad_held & K_2) {
            if (b2_t < 255) b2_t++;
            shot_menu();
            hint(menu == 0 ? (fine ? 1 : 0) : (uint8_t)(menu + 1));
            return;
        }
        b2_down = false;
        if (menu == 0) {
            if (fine) { fine = false; snd_sfx(SFX_MOVE, 6); }
            else { auto_aim(aimed_target); snd_sfx(SFX_MOVE, 6); }
        }
        if (menu == 3) shown_elev = 0xFF;
        menu = 0;
    }
    hint(fine ? 1 : 0);
    /* a curled guide is worked out again once the settings stop changing (it takes about a quarter of a second) */
    if (curl_wait && !(pad_held & (K_UP | K_DOWN | K_LEFT | K_RIGHT)) && --curl_wait == 0) guide_ok = false;
    static const uint8_t coarse[4] = { 16, 32, 64, 96 }, finer[4] = { 1, 1, 4, 16 }, pw[4] = { 1, 1, 1, 2 };
    const uint8_t a = speed_of(&held_lr, (pad_held & (K_LEFT | K_RIGHT)) != 0, (pad_pressed & (K_LEFT | K_RIGHT)) != 0, fine ? finer : coarse);
    if (a) { ang = (uint16_t)((ang + ((pad_held & K_LEFT) ? (uint16_t)(TURN - a) : a)) & (TURN - 1)); dir_from_ang(); }
    const uint8_t p = speed_of(&held_ud, (pad_held & (K_UP | K_DOWN)) != 0, (pad_pressed & (K_UP | K_DOWN)) != 0, pw);
    if (p) {
        int8_t v = (int8_t)power + ((pad_held & K_UP) ? (int8_t)p : -(int8_t)p);
        if (v < 0) v = 0; if (v > 64) v = 64;
        if ((uint8_t)v != power) { power = (uint8_t)v; if (elev && spin_x) curl_wait = 6; }
    }
    if (pad_pressed & K_1) {
        if (!fine) { fine = true; snd_sfx(SFX_SELECT, 6); }
        else { hint(HINT_NONE); if (curl_wait) { curl_wait = 0; guide_ok = false; } shoot(); }
    }
}

static void do_place(void)
{
    const fx step = (pad_held & K_2) ? FX_ONE * 3 : FX_ONE;
    if (pad_held & K_LEFT) place_x -= step;
    if (pad_held & K_RIGHT) place_x += step;
    if (pad_held & K_UP) place_y -= step;
    if (pad_held & K_DOWN) place_y += step;
    game_clamp_place(&game, &place_x, &place_y);
    table.balls[BALL_CUE].x = place_x; table.balls[BALL_CUE].y = place_y;
    table.balls[BALL_CUE].state = BALL_ON_TABLE;
    if (pad_pressed & K_1) {
        if (act_place(place_x, place_y)) { snd_sfx(SFX_SELECT, 10); start_visit(); }
        else snd_sfx(SFX_FOUL, 8);
    }
}

static cpu_shot_t cshot;
static void do_cpu(void)
{
    const uint8_t s = (uint8_t)game_current(&game);
    if (game_phase(&game) == PHASE_PLACE_CUE) {
        fx x, y;
        game_cpu_place(&game, &table, &x, &y);
        if (!act_place(x, y)) { game_default_cue_pos(&game, &table, &x, &y); act_place(x, y); }
        return;
    }
    if (cpu_on == 0) {
        game_cpu_begin(&game, &cpu, &table, (uint32_t)frames * 77u + s);
        cpu_on = 1;
        set_msg("CPU IS THINKING...");
        return;
    }
    if (cpu_on == 1) {
        if (!cpu_think(&cpu, &game.eng, &table)) return;
        cpu_get_shot(&cpu, &cshot);
        dir_x = cshot.dx; dir_y = cshot.dy; guide_ok = false;
        ang = (uint16_t)((uint16_t)aim_from_vector(cshot.dx, cshot.dy) << 2);
        power = (uint8_t)(cshot.power >> 10); elev = cshot.elev;
        spin_x = (int8_t)(cshot.side / (SPIN_MAX_OFFSET / SPIN_N)); spin_y = cshot.top == SPIN_ROLL_TOP ? 0 : (int8_t)(cshot.top / (SPIN_MAX_OFFSET / SPIN_N));
        cpu_on = 2; cpu_wait = 40;
        set_msg("");
        return;
    }
    if (--cpu_wait) return;
    if (game_needs_call(&game)) game_set_call_pocket(&game, cpu_target_pocket(&cpu));
    act_shot(cshot.dx, cshot.dy, cshot.power, cshot.side, cshot.top, (int8_t)cpu_target(&cpu), (int8_t)cpu_target_pocket(&cpu), cshot.elev);
}

static void do_roll(void)
{
    phys_sound.ball_hit = phys_sound.cushion_hit = 0;
    const bool done = game_update(&game, &table);
    if (phys_sound.ball_hit) snd_sfx(SFX_CLICK, (uint8_t)(4 + (phys_sound.ball_hit >> 15)));
    else if (phys_sound.cushion_hit) snd_sfx(SFX_CUSHION, (uint8_t)(4 + (phys_sound.cushion_hit >> 15)));
    if (table.ev.potted_count != last_pots) { last_pots = table.ev.potted_count; snd_sfx(SFX_POCKET, 13); }
    if (done) end_shot();
}

static void do_decide(void)
{
    const uint8_t s = (uint8_t)game_current(&game);
    if (!seat_here(s)) return;
    if (seat_cpu(s)) { act_decide(game_cpu_play_on(&game, &table)); start_visit(); return; }
    set_msg("PLAY ON? 1: YES  2: PASS BACK");
    if (pad_pressed & K_1) { act_decide(true); start_visit(); }
    else if (pad_pressed & K_2) { act_decide(false); start_visit(); }
}

static void do_choose(void)
{
    const uint8_t s = (uint8_t)game_choose_seat(&game);
    const uint8_t mask = game_choice_mask(&game, &table);
    static const char *const gname[4] = { "", "1-5", "6-10", "11-15" };
    if (!seat_here(s)) return;
    if (seat_cpu(s)) { act_choose((uint8_t)game_cpu_choice(&game, &table)); start_visit(); return; }
    if (!(mask & (1 << choose_sel))) { for (uint8_t g = 1; g <= 3; g++) if (mask & (1 << g)) { choose_sel = g; break; } }
    if (pad_pressed & (K_LEFT | K_RIGHT)) {
        uint8_t g = choose_sel;
        for (uint8_t k = 0; k < 3; k++) { g = (uint8_t)((pad_pressed & K_RIGHT) ? (g % 3) + 1 : (g + 1) % 3 + 1); if (mask & (1 << g)) break; }
        choose_sel = g; snd_sfx(SFX_MOVE, 6);
    }
    char b[34]; str_cpy(b, names[s]);
    uint8_t n = 0; while (b[n]) n++;
    str_cpy(b + n, ": TAKE BALLS < ");
    while (b[n]) n++;
    str_cpy(b + n, gname[choose_sel]); while (b[n]) n++;
    str_cpy(b + n, " >");
    set_msg(b);
    if (pad_pressed & K_1) { act_choose(choose_sel); snd_sfx(SFX_SELECT, 10); draw_hud(); start_visit(); }
}

static uint16_t over_t;
static void do_over(void)
{
    if (!online && setup_humans == 0 && ++over_t > 300) { over_t = 0; act_next(); draw_hud(); set_msg(""); txt_clear(0, 23, 32); start_visit(); return; }   /* CPU demo: on to the next */
    txt_clear(0, 23, 32);
    txt_center(23, "1: PLAY AGAIN   2: MENU", true);
    if (online && !ng_seat_local(breaker == game_seats(&game) - 1 ? 0 : (uint8_t)(breaker + 1)) && !ng_host()) return;
    if (pad_pressed & K_1) { txt_clear(0, 23, 32); act_next(); draw_hud(); set_msg(""); start_visit(); }
    else if (pad_pressed & K_2) quit = true;
}

static void pause_menu(void)
{
    uint8_t sel = 0;
    snd_sfx(SFX_SELECT, 8);
    for (;;) {
        txt_clear(0, 23, 32);
        txt(1, 23, sel == 0 ? ">RESUME" : " RESUME", sel == 0);
        txt(10, 23, sel == 1 ? (snd_music_enabled() ? ">MUSIC ON " : ">MUSIC OFF") : (snd_music_enabled() ? " MUSIC ON " : " MUSIC OFF"), sel == 1);
        txt(22, 23, sel == 2 ? ">QUIT" : " QUIT", sel == 2);
        wait_frame();
        if (online) ng_frame();
        if (pad_pressed & K_LEFT) { sel = sel ? sel - 1 : 2; snd_sfx(SFX_MOVE, 6); }
        if (pad_pressed & K_RIGHT) { sel = sel < 2 ? sel + 1 : 0; snd_sfx(SFX_MOVE, 6); }
        if (pad_pressed & (K_1 | K_PAUSE)) {
            if (sel == 1 && !(pad_pressed & K_PAUSE)) { snd_music_enable(!snd_music_enabled()); continue; }
            if (sel == 2 && !(pad_pressed & K_PAUSE)) { quit = true; if (online) ng_quit(); }
            break;
        }
        if (pad_pressed & K_2) break;
    }
    pad_pressed = 0;
    txt_clear(0, 23, 32);
}

void screen_game(void) __banked
{
    ng_game = &game; ng_table = &table; ng_breaker = &breaker;
    game_init(&game, &setup);
    numbered = game_numbered(&game);
    breaker = 0;
    for (uint8_t s = 0; s < GM_MAX_PLAYERS; s++) {
        char *b = names_buf[s];
        if (online) { ng_seat_name(s, b); }
        else if (game_seat_cpu(&game, s)) { str_cpy(b, "CPU"); b[3] = (char)('1' + s); b[4] = 0; }
        else { b[0] = 'P'; b[1] = (char)('1' + s); b[2] = 0; }
        names[s] = b;
    }
    SMS_displayOff();
    screen_table();
    bg_reset(); bg_redo = true;
    hud_forget();
    sprites_clear();
    new_frame();
    settle_now();
    quit = false;
    set_msg("");
    draw_hud();
    SMS_displayOn();
    music_game();
    start_visit();
    while (!quit) {
        wait_frame();
        play_loops++;
        if (online) {
            ng_frame();
            if (ng_lost()) { set_msg("THE LINK WAS LOST"); draw_msg(); for (uint8_t k = 0; k < 120; k++) wait_frame(); break; }
            if (st != ST_ROLL) {
                net_act_t a;
                if (ng_remote(&a)) { apply_remote(&a); draw_hud(); if (st != ST_ROLL) start_visit(); }
            }
        }
        if (pad_pressed & K_PAUSE) { pad_pressed &= ~K_PAUSE; pause_menu(); if (quit) break; hud_forget(); }
        const bool may_act = !online || ng_can_act();
        /* online, the game can't act for a moment after each move (until the other console has it): presses made
         * then are kept for when it can, rather than lost */
        static uint16_t kept;
        pad_pressed |= kept; kept = 0;
        if (!may_act && (st == ST_AIM || st == ST_PLACE || st == ST_DECIDE || st == ST_CHOOSE)) kept = pad_pressed & (K_1 | K_2);
        switch (st) {
        case ST_AIM:    if (may_act) do_aim(); break;
        case ST_PLACE:  if (may_act) do_place(); break;
        case ST_CPU:    if (may_act) do_cpu(); break;
        case ST_ROLL:   do_roll(); break;
        case ST_DECIDE: if (may_act) do_decide(); break;
        case ST_CHOOSE: if (may_act) do_choose(); break;
        case ST_OVER:   do_over(); break;
        case ST_WAIT:   if (!msg[0]) set_msg("THE OTHER PLAYER IS UP"); break;
        }
        if (st != ST_AIM) hint(HINT_NONE);
        draw_balls();
        if (st == ST_AIM || (st == ST_CPU && cpu_on == 2)) draw_aim();
        sp_flush();
        if (st == ST_AIM) draw_spin();
        if (st == ST_AIM || (st == ST_CPU && cpu_on == 2)) draw_power();
        draw_msg();
#ifdef NPS_DEBUG
        txt_num(0, 23, st, 2, true); txt_num(3, 23, (int16_t)game_phase(&game), 2, true); txt_num(6, 23, (int16_t)game_current(&game), 2, true); txt_num(9, 23, (int16_t)(dir_x >> 8), 5, true); txt_num(15, 23, (int16_t)(dir_y >> 8), 5, true); txt_num(21, 23, gd.n, 3, true); txt_num(25, 23, (int16_t)ang, 5, true); if (online) { char db[24]; ng_debug(db); txt(0, 23, db, false); }
#endif
    }
    snd_stop();
    sprites_clear();
    if (online) ng_close();
}
