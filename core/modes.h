/* modes.h - every game mode behind one interface (platform independent, integer maths only).
 *
 * GM_ENGLISH is the original engine in rules.c, untouched: game_t wraps a match_t and every call is
 * passed straight through, so English 8-ball plays exactly as before. The other modes are new code in
 * modes.c, played on the same physics with the balls numbered by id (1-15, the 8 is id 8).
 * Rule sources and simplifications: see README.md ("Game modes"). */
#ifndef MODES_H
#define MODES_H

#include "rules.h"
#include "cpu.h"

typedef enum {
    GM_ENGLISH = 0, GM_US8, GM_NINE, GM_TEN, GM_SEVEN, GM_ROTATION, GM_STRAIGHT, GM_ONEPOCKET,
    GM_CUTTHROAT, GM_KILLER, GM_THREEBALL, GM_PRACTICE, GM_COUNT
} game_mode_t;

#define GM_MAX_PLAYERS 8         /* seats in a game: 8 only in a LINK PLAY killer game (4 a console) */
#define GM_LOCAL_PLAYERS 4       /* seats on one console: every game set up on its own menu */

/* extra foul bits (FOUL_SCRATCH..FOUL_BAD_BREAK come from rules.h) */
#define FOUL_NO_RAIL  16    /* no ball pocketed and no ball reached a cushion after the first contact */
#define FOUL_THREE    32    /* this was the third foul in a row */

/* what else the last shot did (game_t.last_flags) */
#define GL_RERACK     1     /* the balls were racked again */
#define GL_RESPOT     2     /* one or more balls were spotted */
#define GL_PUSH       4     /* the shot was a push-out: the incoming player chooses */
#define GL_MISSCALL   8     /* the called ball was not pocketed */
#define GL_LIFE       16    /* killer: the shooter lost a life */
#define GL_OUT        32    /* a player was eliminated */
#define GL_BACK       64    /* cut-throat: a foul brought an eliminated player back */
#define GL_INNING     128   /* 3-ball: the shooter's rack is finished */
#define GM_STALEMATE  40    /* shots without a pot before a stalemate re-rack (WPA general rules) */

typedef enum {
    GE_NONE = 0, GE_GAME_BALL, GE_EARLY_8, GE_8_ON_FOUL, GE_THREE_FOULS, GE_SCORE, GE_LAST_STANDING,
    GE_CLEARED, GE_STROKES
} game_end_t;

typedef struct {
    uint8_t mode;
    uint8_t players;     /* seats in play (2 for the two-player games, 3 for cut-throat, 1 for practice) */
    uint8_t cpu_mask;    /* bit n: seat n is played by the computer */
    uint8_t cpu_level;   /* 0 beginner, 1 easy, 2 normal, 3 pro (CPU_LEVELS): see cpu_set_level */
    uint8_t push_out;    /* 9/10/7-ball: push-out after the break allowed */
    uint8_t three_foul;  /* 9/10/7-ball, 14.1, one pocket: three fouls in a row lose (14.1: -15) */
    uint8_t target;      /* 14.1: points; one pocket: balls; killer: lives; 3-ball: stroke cut-off;
                            practice: rack (0 = 15 balls, 1 = 9-ball diamond, 2 = 3 balls) */
    rules_config_t eng;  /* English 8-ball options (the original engine) */
} game_config_t;

typedef struct {
    game_config_t cfg;
    match_t eng;                 /* GM_ENGLISH: the whole game lives here */

    /* ---- the other modes ---- */
    phase_t phase;
    int8_t  current, winner, breaker;
    bool    is_break, shot_was_break;
    bool    open_table;          /* US 8-ball: groups not chosen yet */
    bool    place_anywhere;      /* ball in hand on the whole table (else behind the baulk line) */
    bool    push_ok;             /* the next shot may be declared a push-out */
    bool    push_shot;           /* the shot in progress is a push-out */
    bool    decide;              /* after a push-out: the player at the table may pass it back */
    uint8_t group[GM_MAX_PLAYERS];   /* US 8-ball: 1 solids, 2 stripes; cut-throat: 1..3 */
    int16_t score[GM_MAX_PLAYERS];   /* points / balls / lives / strokes, per mode */
    uint8_t fouls[GM_MAX_PLAYERS];   /* fouls in a row */
    uint8_t out_mask;            /* eliminated seats (killer, cut-throat) */
    uint8_t done_mask;           /* 3-ball: seats that have played their rack */
    int8_t  called;              /* called ball of the shot in progress (10-ball, 14.1), -1 none */
    int8_t  call_pocket;         /* ...and its called pocket (0-5, game_pocket_of order), -1 = any */
    int8_t  choose_seat;         /* cut-throat: the seat that must choose its group now, -1 none */
    uint8_t lowest_at_start;     /* rotation games: ball on at the start of the shot */
    bool    on8_at_start;
    uint16_t spot_later;         /* one pocket: neutral-pocket balls spotted when the inning ends */
    uint32_t rng;                /* random racks */
    int16_t start_x[NUM_BALLS], start_y[NUM_BALLS];   /* positions at the start of the shot, px */

    /* ---- results of the last shot, every mode (UI and stats) ---- */
    int8_t  last_shooter;
    uint8_t last_foul;           /* FOUL_* bits */
    uint8_t last_flags;          /* GL_* bits */
    uint8_t last_pots;           /* object balls credited to the shooter */
    bool    last_break;
    uint16_t last_longest;       /* longest pot of the shot in 1/16 px (start position to pocket) */
    uint8_t end_reason;          /* game_end_t */
    uint8_t visit_run;           /* balls credited in the current visit */
    bool    stalemate;           /* the last shot ended in a stalemate re-rack */
    uint8_t dry_shots;           /* shots since a ball was last pocketed (stalemate rule) */
    int8_t  cpu_seat_level[GM_MAX_PLAYERS];   /* a CPU save's own level for its seat, -1 = cfg.cpu_level */
} game_t;

const char *game_mode_name(int32_t mode) BANKED;      /* "9-BALL" */
int32_t game_seat_level(const game_t *g, int32_t seat) BANKED;   /* the computer's level in that seat */
void game_config_default(game_config_t *c, int32_t mode) BANKED;

void game_init(game_t *g, const game_config_t *cfg) BANKED;
void game_new_frame(game_t *g, table_t *t, int32_t breaker) BANKED;

static inline bool game_is_english(const game_t *g) { return g->cfg.mode == GM_ENGLISH; }
phase_t game_phase(const game_t *g) BANKED;
int32_t  game_current(const game_t *g) BANKED;
int32_t  game_winner(const game_t *g) BANKED;
int32_t  game_seats(const game_t *g) BANKED;
bool game_seat_cpu(const game_t *g, int32_t seat) BANKED;
bool game_numbered(const game_t *g) BANKED;       /* US numbered balls (false: English red/yellow) */
bool game_is_break(const game_t *g) BANKED;

/* ball in hand */
bool game_place_ok(const game_t *g, const table_t *t, fx x, fx y) BANKED;
void game_clamp_place(const game_t *g, fx *x, fx *y) BANKED;
void game_default_cue_pos(const game_t *g, const table_t *t, fx *x, fx *y) BANKED;
bool game_find_free_spot(const game_t *g, const table_t *t, fx *x, fx *y) BANKED;
bool game_place_cue(game_t *g, table_t *t, fx x, fx y) BANKED;
bool game_place_anywhere(const game_t *g) BANKED;

/* shooting: `called` is the called ball (only used where the mode calls shots), `push` declares a
 * push-out (only when game_push_available) */
bool game_needs_call(const game_t *g) BANKED;
bool game_push_available(const game_t *g) BANKED;
/* the shot about to be played is a free shot: the first of the two shots owed after the other player's foul
 * (English 8-ball with TWO SHOTS; the only mode with owed shots) */
bool game_free_shot(const game_t *g) BANKED;
bool game_take_shot(game_t *g, table_t *t, fx dx, fx dy, fx power, fx side, fx top, int32_t called, bool push) BANKED;
bool game_update(game_t *g, table_t *t) BANKED;   /* one frame; true when a shot just ended */
/* after a push-out: play the table (true) or hand it back to the pusher (false) */
bool game_deciding(const game_t *g) BANKED;
void game_decide(game_t *g, bool play_on) BANKED;
/* WPA call shot: the pocket for the called ball of the next shot (set before game_take_shot; -1 = any,
 * the "obvious shot" case). Cleared after every shot. */
void game_set_call_pocket(game_t *g, int32_t pocket) BANKED;
/* Cut-throat: after the break the first player to pot a ball legally chooses one of the three groups,
 * the second chooses between the two left, the third gets the last. While game_choosing() the game
 * waits for game_choose(); game_choice_mask() has bit n set for each group n (1: 1-5, 2: 6-10, 3: 11-15)
 * that may be chosen (groups with balls left on the table, if any). */
bool     game_choosing(const game_t *g) BANKED;
int32_t      game_choose_seat(const game_t *g) BANKED;
uint8_t  game_choice_mask(const game_t *g, const table_t *t) BANKED;
void     game_choose(game_t *g, table_t *t, int32_t grp) BANKED;
int32_t      game_cpu_choice(const game_t *g, const table_t *t) BANKED;    /* the group with the most balls left */
uint16_t game_group_balls(int32_t grp) BANKED;

/* lower-level pieces for tests */
void game_snapshot(game_t *g, const table_t *t, int32_t called, bool push) BANKED;
void game_evaluate(game_t *g, table_t *t) BANKED;

/* targets */
bool game_legal_target(const game_t *g, const table_t *t, int32_t id) BANKED;
uint16_t game_legal_mask(const game_t *g, const table_t *t) BANKED;
int32_t  game_next_legal(const game_t *g, const table_t *t, int32_t after) BANKED;
int32_t  game_legal_rank(const game_t *g, const table_t *t, int32_t id, int32_t *count) BANKED;
int32_t  game_ball_on(const game_t *g, const table_t *t) BANKED;    /* rotation games: the lowest ball, else -1 */
int32_t  game_pocket_of(fx x, fx y) BANKED;                         /* pocket a ball dropped into (cpu.c numbering) */
int32_t  game_own_pocket(const game_t *g, int32_t seat) BANKED;         /* one pocket: the seat's pocket, else -1 */

/* computer player */
void game_cpu_begin(const game_t *g, cpu_t *c, const table_t *t, uint32_t seed) BANKED;
void game_cpu_place(const game_t *g, const table_t *t, fx *x, fx *y) BANKED;
bool game_cpu_play_on(const game_t *g, const table_t *t) BANKED;   /* after a push-out: the CPU's choice to play the table */

/* text for the HUD (names[] = one label per seat) */
void game_shot_message(const game_t *g, const char *const names[], char *buf, int32_t n) BANKED;
void game_end_message(const game_t *g, const char *const names[], char *buf, int32_t n) BANKED;
/* one seat's panel: short status text, and the balls to show as icons (bit per id) */
void game_seat_info(const game_t *g, const table_t *t, int32_t seat, char *buf, int32_t n, uint16_t *icons) BANKED;

#endif
