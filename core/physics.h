/* physics.h - deterministic 2D pool physics core (platform independent).
 *
 * GEOMETRY COMES FROM REAL STANDARDS AND IS NOT A TUNING KNOB.
 * Table: 7ft English pool table, playing area 78" x 39" measured between cushion noses.
 * Scale: 256 units = 78", so 1 unit = 0.3047" and 1 unit = 1 screen pixel on the Neo Geo.
 * Balls: 2" object balls, 1 7/8" cue ball. Pockets: every mouth is 1.6 x the object-ball
 * diameter (3.2"), measured tip to tip of the cushion noses. All feel adjustments belong in
 * the physics constants further down (friction, restitution), never in the sizes above.
 *
 * Units per frame, 60 Hz. Spin (milestone 9): top/back spin and side spin ("English"), see the
 * spin notes below. Rules live in rules.c, not here. */
#ifndef PHYSICS_H
#define PHYSICS_H

#include "fixed.h"
#include <stdbool.h>
#include <stdint.h>

/* Ball ids: 0 cue, 1-7 reds, 8-14 yellows, 15 black. */
#define NUM_BALLS         16
#define BALL_CUE          0
#define BALL_FIRST_RED    1
#define BALL_LAST_RED     7
#define BALL_FIRST_YELLOW 8
#define BALL_LAST_YELLOW  14
#define BALL_BLACK        15

/* ---- table and ball geometry (do not tune) ---- */
#define TABLE_W   FX_FROM_INT(256)             /* 78" */
#define TABLE_H   FX_FROM_INT(128)             /* 39" */
#define BALL_R    FX_FROM_FLOAT(3.28205)       /* 1"     x 256/78 */
#define BALL_D    (2 * BALL_R)
#define CUE_R     FX_FROM_FLOAT(3.07692)       /* 15/16" x 256/78 */
#define CUE_D     (2 * CUE_R)
#define POCKET_MOUTH (BALL_D * 8 / 5)          /* 1.6 x object-ball diameter, all six pockets */

/* Corner pocket: the mouth is the diagonal between the two cushion noses, so each nose sits
 * mouth / sqrt(2) from the corner along its cushion. Side pocket: noses mouth/2 either side
 * of the table's centre line. */
#define CORNER_NOSE ((fx)(((int64_t)POCKET_MOUTH * 46341) >> 16))   /* x 0.70711 */

/* Markings (WPA Blackball): baulk line 1/5 of the length from the baulk cushion; the black
 * spot is where the diagonals from the middle pockets to the far corners cross (3/4 length). */
#define BAULK_LINE_X  (TABLE_W / 5)
#define FOOT_SPOT_X   (TABLE_W * 3 / 4)

/* Rack: balls touch. The black sits on the black spot (centre of the third row). */
#define RACK_ROW_DX   ((fx)(((int64_t)BALL_D * 56756) >> 16))       /* x 0.86603 */
#define RACK_APEX_X   (FOOT_SPOT_X - 2 * RACK_ROW_DX)

static inline fx ball_radius(int32_t id) { return id == BALL_CUE ? CUE_R : BALL_R; }

/* ---- physics feel constants (these ARE the tuning knobs; units per frame) ----
 * Each can be overridden at build time, e.g. gcc -DFRICTION_DECEL='FX_FROM_FLOAT(0.008)'. */
#ifndef FRICTION_DECEL
#define FRICTION_DECEL FX_FROM_FLOAT(0.004)   /* rolling resistance (retuned with spin, see below) */
#endif
#ifndef STOP_SPEED
#define STOP_SPEED     FX_FROM_FLOAT(0.05)
#endif
#ifndef BALL_E
#define BALL_E         FX_FROM_FLOAT(0.96)   /* ball-ball restitution */
#endif
#ifndef CUSHION_E
#define CUSHION_E      FX_FROM_FLOAT(0.80)   /* cushion face restitution */
#endif
#ifndef JAW_E
#define JAW_E          CUSHION_E             /* restitution when a ball strikes a cushion nose */
#endif
#ifndef MAX_SHOT_SPEED
#define MAX_SHOT_SPEED FX_FROM_FLOAT(12.0)  /* a struck ball now slides for a while, which costs 2/7 of its
                                               speed, so a full-power break needs more speed than it did
                                               before spin to spread the rack as it used to */
#endif
#ifndef PHYS_SUBSTEPS
#define PHYS_SUBSTEPS  4   /* the fastest ball moves 3 units per substep, so nothing tunnels. Must be 1, 2, 4 or 8:
                              a substep's move is then a shift, not a multiply (the 68000 has no fast multiply) */
#endif
typedef char phys_substeps_is_a_power_of_two[(PHYS_SUBSTEPS & (PHYS_SUBSTEPS - 1)) == 0 ? 1 : -1];

/* Rolling resistance is applied to each rolling ball once every FRICTION_PERIOD frames, with that many
 * frames' worth of deceleration at once: the same slowing, a quarter of the square roots and divisions. */
#define FRICTION_PERIOD 4

/* ---- spin ----
 * Each ball carries three spin numbers, all in the same units as velocity (units per frame):
 *   rx, ry  "roll vector": the velocity the ball would have if it were rolling without slipping
 *           with its current top/back spin. Rolling naturally means (rx, ry) == (vx, vy).
 *           Top spin (follow) has r bigger than v along the travel direction, back spin (draw) has
 *           it smaller or reversed. The slip v - r is what the cloth's sliding friction removes.
 *   sz      side spin (English), radius x angular velocity. Positive = clockwise as seen on screen.
 * A cue strike at height `top` above the ball's centre and `side` to the right of it (both as a
 * fraction of the ball radius, inside a circle of radius SPIN_MAX_OFFSET) gives
 *   roll = 2.5 x speed x top   and   side spin = 2.5 x speed x side.
 * top = SPIN_ROLL_TOP (0.4) is the natural roll point: the ball starts rolling with no slip. */
#ifndef SLIDE_DECEL
#define SLIDE_DECEL     FX_FROM_FLOAT(0.07)   /* cloth sliding friction (mu ~ 0.2), speed lost per frame */
#endif
#ifndef SIDE_SPIN_DECAY
#define SIDE_SPIN_DECAY FX_FROM_FLOAT(0.04)   /* side spin lost per frame while moving (cloth drag) */
#endif
#ifndef BALL_FRIC
#define BALL_FRIC       FX_FROM_FLOAT(0.06)   /* ball-ball friction: throw and spin transfer */
#endif
#ifndef CUSHION_FRIC
#define CUSHION_FRIC    FX_FROM_FLOAT(0.14)   /* ball-cushion friction: English changes the rebound */
#endif
#define SPIN_MAX_OFFSET FX_FROM_FLOAT(0.5)    /* strike points further out than this would miscue */
#define SPIN_ROLL_TOP   FX_FROM_FLOAT(0.4)    /* natural roll point, as a fraction of the radius */

enum { BALL_ON_TABLE = 0, BALL_POTTED = 1 };

typedef struct {
    fx x, y;     /* centre */
    fx vx, vy;   /* velocity, units per frame */
    fx rx, ry;   /* roll vector (top/back spin), see the spin notes above */
    fx sz;       /* side spin */
    uint8_t state;
} ball_t;

/* What happened during the current shot; the rules module reads this. */
typedef struct {
    int8_t   first_contact;             /* first ball the cue ball hit, -1 = none */
    uint8_t  potted[NUM_BALLS];         /* ids in the order they were potted */
    uint8_t  potted_count;
    uint16_t cushion_mask;              /* bit n set: ball n touched a cushion or nose */
    uint16_t cushion_after_contact_mask;/* ...after the cue ball's first contact */
    uint16_t crossed_centre_mask;       /* bit n set: ball n got fully past the line between the
                                           middle pockets (its whole body in the baulk half) */
} shot_events_t;

typedef struct {
    ball_t balls[NUM_BALLS];
    shot_events_t ev;
    uint32_t frame;
    uint8_t ord[NUM_BALLS];             /* ball ids sorted by x (kept between steps, so re-sorting is cheap) */
    uint8_t ord_ok;                     /* 0 until ord has been set up */
} table_t;

/* Sound hooks for the front end: the hardest impacts since it last cleared them, as approach speeds
 * along the contact normal (units per frame). Written by table_step, never read by the simulation,
 * and kept outside table_t, so results are bit-for-bit the same with or without a reader. */
typedef struct { fx ball_hit, cushion_hit; } phys_sound_t;
extern phys_sound_t phys_sound;
/* Contacts for the mini games (src/mini.c): bit j of phys_touch[i] is set when balls i and j struck each other
 * (approaching) since the reader last cleared it. Like phys_sound it is written by table_step and never read by
 * the simulation, so results are bit-for-bit the same with or without a reader. */
extern uint16_t phys_touch[NUM_BALLS];

void table_clear(table_t *t) BANKED;                       /* every ball off the table */
void table_rack(table_t *t) BANKED;                        /* place balls 1-15 in the rack */
void table_place_cue(table_t *t, fx x, fx y) BANKED;
void table_set_ball(table_t *t, int32_t id, fx x, fx y) BANKED;/* handy for tests/practice */
bool table_shoot(table_t *t, fx dir_x, fx dir_y, fx power) BANKED; /* power 0..FX_ONE; natural roll, no English */
/* Same, striking the cue ball `side` right of centre and `top` above centre (fractions of the radius;
 * 0,0 is a centre-ball stun shot, SPIN_ROLL_TOP is a natural roll, negative top is draw). */
bool table_shoot_spin(table_t *t, fx dir_x, fx dir_y, fx power, fx side, fx top) BANKED;
/* Curl (swerve / masse): call straight after a successful table_shoot_spin. elev 0..FX_ONE is how far the
 * back of the cue is raised (0 = level, nothing changes). An elevated cue with side tilts the ball's spin
 * axis, held here as a sideways part of the roll vector: the cloth's sliding friction then bends the path
 * towards the side struck, as a parabola (the slip keeps its direction while it closes), until the ball
 * grips and runs on straight. Right-hand side curls right. */
#ifndef CURL_MAX
#define CURL_MAX FX_FROM_FLOAT(1.2)          /* sideways roll at full elevation, x the side spin */
#endif
void table_shot_curl(table_t *t, fx elev) BANKED;
void table_step(table_t *t) BANKED;                        /* advance one 60 Hz frame */
bool table_is_moving(const table_t *t) BANKED;

/* True if a ball of radius r centred at (x,y) would sit on the playing surface, clear of every
 * cushion face and nose and outside the pocket openings. */
bool table_cushion_clear(fx x, fx y, fx r) BANKED;

#endif
