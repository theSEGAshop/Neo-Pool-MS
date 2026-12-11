/* cpu.h - computer opponent for Neo-Pool (platform independent, integer maths only).
 *
 * The CPU picks a shot the way a decent club player would: for every ball it is allowed to hit
 * and every pocket it works out the "ghost ball" position (where the cue ball must be at the
 * moment of impact to send the object ball at the pocket), rejects shots with a bad cut angle,
 * a blocked line, or a ghost ball that does not fit on the table, and keeps the best-scoring one.
 * If nothing can be potted it plays safe: the nearest legal ball, gently.
 *
 * Thinking is split into small steps so the game loop can run one step per frame instead of
 * stalling the 68000 for several frames:
 *     cpu_begin(...);  while (!cpu_think(...)) { draw a frame };  cpu_get_shot(...);
 */
#ifndef CPU_H
#define CPU_H

#include "rules.h"

typedef struct {
    fx dx, dy;        /* aim direction (not necessarily unit length) */
    fx power;         /* 0..FX_ONE, as match_take_shot_spin expects */
    fx side, top;     /* strike point on the cue ball, fractions of its radius */
    uint8_t elev;     /* cue raised 0..4 (curl, with side), as main.c's cue levels */
    bool push;        /* a push-out */
} cpu_shot_t;

#define CPU_MAX_TARGETS 14
#define CPU_POCKETS     6
#define CPU_BANKS       3                /* PRO: one-cushion bank candidates tried */

/* a shot being tried on the scratch table (cpu.c's shot trials) */
typedef struct {
    int8_t  id;                          /* the object ball */
    uint8_t elev;
    bool    all_balls;                   /* contact trials keep every ball (curl: the one in the way matters) */
    fx      ux, uy;                      /* the aim before any turn */
    fx      power, side, top;
    fx      want_x, want_y;              /* where the object ball should head: the pocket, or its mirror image */
} cpu_plan_t;

typedef struct { fx vx, vy, px, py, cosv; int32_t total_px; } pot_geom_t;

/* What a CPU has learned from its tests: for each kind of shot (6 cut angles x 3 paces x 3 spins), how far
 * the object ball comes off the ghost-ball line (1/1024 radian), and how many times it has seen one. Kept
 * with a CPU save (stats.h), so a CPU save gets better with play; CPUs without a save learn per session. */
#define CPU_LEARN_N 54
typedef struct { int8_t bias[CPU_LEARN_N]; uint8_t n[CPU_LEARN_N]; } cpu_learn_t;

typedef struct {
    uint8_t  targets[CPU_MAX_TARGETS];   /* legal object balls */
    int32_t      n_targets;
    int32_t      step;                       /* next step to run */
    int32_t      steps_total;
    bool     done;
    bool     have_pot, have_fb;
    int32_t      pot_score, fb_score;
    cpu_shot_t pot, fb;
    uint32_t rng;
    /* added for the other game modes (cpu_begin sets the values that keep the original behaviour) */
    uint8_t  pocket_mask;                /* pockets it may aim at, bit per pocket (0x3F = all) */
    uint16_t prefer_mask, avoid_mask;    /* balls worth potting more / never to pot */
    int8_t   pot_id, fb_id;              /* object ball of each candidate shot */
    int8_t   pot_pocket;                 /* pocket of the pot candidate (call shot) */
    bool     kicks;                      /* look for one-cushion kicks when a legal ball is hidden */
    uint8_t  dry;                        /* shots since anything was potted (cpu_set_dry; 0 = not tracked) */
    bool     is_break, pro, push_ok, no_test;    /* the break; PRO level; a push-out is allowed (cpu_allow_push) */
    /* the one test (cpu.c): the chosen pot's exact aim, the plan, the test in progress */
    cpu_learn_t *learn;                  /* what this CPU has learned (cpu_set_learn), or none */
    fx       pot_ux, pot_uy, want_x, want_y;
    cpu_plan_t pl;
    uint8_t  ps, kind, test_kind;        /* stage; pot / curl / bank; contact-only or played-out test */
    int32_t      slot;                       /* the learned bias's slot for this shot */
    fx       gain, a0;                   /* object-ball turn per cue turn; the first aim's turn */
    int8_t   cut_sign;                   /* which way the ball is cut (learned biases are thin / thick) */
    uint8_t  tr_kind; uint16_t tr_frames; int8_t tr_hit; fx tr_err;
    /* PRO */
    int32_t      pos_score[3];               /* the leave read for follow, stun, screw */
    bool     have_curl; int8_t curl_pocket, curl_dir; cpu_plan_t curl;
    uint8_t  n_bank; int8_t bank_pocket[CPU_BANKS]; int32_t bank_score[CPU_BANKS]; cpu_plan_t bank[CPU_BANKS];
    bool     have_push; cpu_plan_t push_plan;
    table_t  sim;                        /* the scratch table */
} cpu_t;

/* Skill levels. BEGINNER, EASY and NORMAL differ in aiming error only; PRO aims as NORMAL does and also
 * plays position (stun / follow / screw), one-cushion banks and curl round a ball in the way, and takes
 * push-outs. */
#define CPU_LEVELS 4
enum { CPU_BEGINNER, CPU_EASY, CPU_NORMAL, CPU_PRO };
void cpu_set_level(int32_t level) BANKED;

/* Where the CPU puts the cue ball when it has ball in hand (behind the baulk line). */
void cpu_place(const table_t *t, fx *x, fx *y) BANKED;

/* Start thinking about the shot for match->current. `seed` varies the small aiming errors. */
void cpu_begin(cpu_t *c, const match_t *m, const table_t *t, uint32_t seed) BANKED;

/* The same for any game mode: `legal` = bit per ball it may hit first, `pockets` = pockets it may pot into,
 * balls in `prefer` score higher, balls in `avoid` are never aimed at for a pot. On the break it aims
 * at (bx, by) at full power. */
void cpu_begin_custom(cpu_t *c, const table_t *t, uint16_t legal, uint8_t pockets, uint16_t prefer,
                      uint16_t avoid, bool is_break, fx bx, fx by, uint32_t seed) BANKED;

/* Let the CPU try one-cushion kicks at hidden balls (call after cpu_begin_custom; not used by English). */
void cpu_enable_kicks(cpu_t *c) BANKED;

/* How many shots have gone by without a pot (call after cpu_begin_custom). When nothing can be potted and
 * this grows, the CPU's safeties stop being gentle full-ball touches - two CPUs used to repeat the same
 * one forever (balls frozen on a cushion, the cue ball coming back to the same spot) until the stalemate
 * rule re-racked - and become firmer cut shots off one side of the ball that break the layout up. */
void cpu_set_dry(cpu_t *c, int32_t dry_shots) BANKED;

/* PRO: a push-out may be played this shot (call after cpu_begin_custom). */
void cpu_allow_push(cpu_t *c, bool allowed) BANKED;

/* Where this CPU keeps what it learns from its tests (call after cpu_begin_custom; NULL: it learns nothing). */
void cpu_set_learn(cpu_t *c, cpu_learn_t *learn) BANKED;

/* PRO, after the other player's push-out: is there a pot worth taking from here? (otherwise pass it back) */
bool cpu_worth_playing(const table_t *t, uint16_t legal, uint8_t pockets, uint16_t avoid) BANKED;

/* The ball the chosen shot aims at (its called ball), or -1. Valid once cpu_think has returned true. */
int32_t cpu_target(const cpu_t *c) BANKED;
int32_t cpu_target_pocket(const cpu_t *c) BANKED;           /* the pocket it is potting into, -1 for a safety */

/* Ball in hand anywhere on the table: a spot for a straight-in pot on a legal ball. False if none found. */
bool cpu_place_free(const table_t *t, uint16_t legal, uint8_t pockets, fx *x, fx *y) BANKED;

/* One small step of thinking. Returns true once a shot is ready. */
bool cpu_think(cpu_t *c, const match_t *m, const table_t *t) BANKED;

/* The chosen shot (valid once cpu_think has returned true). */
void cpu_get_shot(const cpu_t *c, cpu_shot_t *out) BANKED;

#endif
