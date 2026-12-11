/* rules.h - English 8-ball (pub pool) rules engine, kept separate from the physics.
 *
 * The game loop calls match_update() once per frame. When a shot comes to rest the engine
 * evaluates what happened (from table->ev), applies fouls/groups/turn changes and picks the
 * next phase. Every rule that varies between pubs and leagues is a field in rules_config_t.
 *
 * NOT implemented yet (needs more game-side support): called black pocket, jumped balls,
 * touching/double-hit/push fouls (physical cue actions), conceding, multi-frame matches. */
#ifndef RULES_H
#define RULES_H

#include "physics.h"

enum { BLACK_BREAK_RESPOT = 0, BLACK_BREAK_RERACK = 1 };

typedef struct {
    bool    ball_in_hand;          /* players choose on the setup screen */
    uint8_t shots_after_foul;      /* shots the incoming player owes: 1 = one visit, 2 = "two shots" */
    uint8_t black_on_break;        /* BLACK_BREAK_RESPOT or BLACK_BREAK_RERACK */
    uint8_t break_min_crossed_balls; /* legal break = pot a ball, or drive at least this many object
                                        balls fully past the line between the middle pockets
                                        (Blackball: 2). 0 = no requirement. */
} rules_config_t;

void rules_config_default(rules_config_t *cfg) BANKED;

/* ---- cue-ball placement (behind the baulk line) ---- */
#define DEFAULT_CUE_X FX_FROM_INT(40)

bool rules_cue_placement_ok(const table_t *t, fx x, fx y) BANKED;
void rules_clamp_placement(fx *x, fx *y) BANKED;
bool rules_find_free_cue_spot(const table_t *t, fx *x, fx *y) BANKED;
void rules_default_cue_pos(const table_t *t, fx *x, fx *y) BANKED;

/* ---- groups ---- */
typedef enum { GRP_NONE = 0, GRP_RED, GRP_YELLOW } group_t;

static inline group_t ball_group(int32_t id)
{
    if (id >= BALL_FIRST_RED && id <= BALL_LAST_RED) return GRP_RED;
    if (id >= BALL_FIRST_YELLOW && id <= BALL_LAST_YELLOW) return GRP_YELLOW;
    return GRP_NONE;   /* cue and black */
}

int32_t rules_group_remaining(const table_t *t, group_t g) BANKED;   /* balls of g still on the table */

/* ---- match state ---- */
typedef enum { PHASE_PLACE_CUE, PHASE_AIM, PHASE_MOVING, PHASE_FRAME_OVER } phase_t;
typedef enum { END_NONE = 0, END_BLACK_POTTED, END_BLACK_EARLY, END_BLACK_ON_FOUL } end_reason_t;

enum { FOUL_SCRATCH = 1, FOUL_NO_CONTACT = 2, FOUL_WRONG_FIRST = 4, FOUL_BAD_BREAK = 8 };

typedef struct {
    rules_config_t cfg;
    phase_t  phase;
    int32_t      current;            /* player at the table: 0 or 1 */
    group_t  group[2];           /* GRP_NONE while the table is open */
    bool     open_table;
    bool     is_break;           /* next shot is the opening break */
    int32_t      shots_left;         /* >1: shots still owed after a foul (see rules.c) */
    int32_t      winner;             /* -1 until the frame ends */
    end_reason_t end_reason;

    /* snapshot taken when a shot starts */
    bool     on_black_at_start;
    bool     shot_was_break;

    /* results of the last evaluated shot, for the UI */
    uint8_t  last_foul;          /* FOUL_* bitmask */
    bool     last_rerack;
} match_t;

void match_init(match_t *m, const rules_config_t *cfg) BANKED;
void match_new_frame(match_t *m, table_t *t, int32_t breaker) BANKED;  /* rack + cue ball, PHASE_PLACE_CUE */
bool match_place_cue(match_t *m, table_t *t, fx x, fx y) BANKED;   /* PLACE_CUE -> AIM if legal */
bool match_take_shot(match_t *m, table_t *t, fx dir_x, fx dir_y, fx power) BANKED;   /* natural roll, no English */
/* side: strike point right of centre, top: above centre, as fractions of the ball radius */
bool match_take_shot_spin(match_t *m, table_t *t, fx dir_x, fx dir_y, fx power, fx side, fx top) BANKED;
bool match_update(match_t *m, table_t *t) BANKED;                  /* one frame; true when a shot just ended */

/* Lower-level pieces, exposed so tests can drive the rules with hand-made shot results. */
void match_snapshot_shot(match_t *m, const table_t *t) BANKED;
void match_evaluate(match_t *m, table_t *t) BANKED;

/* Is ball `id` a legal first contact for the player to shoot (match->current)? Open table: any red or
 * yellow; once a group is set, that group; once it is cleared, the black. */
bool rules_legal_target(const match_t *m, const table_t *t, int32_t id) BANKED;

/* The legal ball nearest to the cue ball, or -1 if there is none (or the cue ball is off the table). */
int32_t rules_nearest_legal(const match_t *m, const table_t *t) BANKED;

/* Cycling the focus: the legal ball after `after` going outwards from the cue ball (nearest first,
 * wrapping round to the nearest). after = -1 gives the nearest. Returns -1 if nothing is legal. */
int32_t rules_next_legal(const match_t *m, const table_t *t, int32_t after) BANKED;

/* Position of `id` among the legal balls by distance from the cue ball: returns 1 for the nearest and
 * sets *count to how many legal balls there are. Returns 0 if `id` is not a legal ball. */
int32_t rules_legal_rank(const match_t *m, const table_t *t, int32_t id, int32_t *count) BANKED;

#endif
