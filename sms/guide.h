/* guide.h - fine aiming and the aim guide (guide.c, a code bank) */
#ifndef GUIDE_H
#define GUIDE_H
#include <stdint.h>
#include <stdbool.h>
#include "fixed.h"
#include "physics.h"

#define AIM16_TURN 16384u          /* fine angle: 0 = +x, 4096 = +y (down the screen) */

typedef struct {
    uint8_t n, x[12], y[12];       /* the guide's dots, in pixels (centres) */
    bool gh_on;                    /* the ghost ball, where the cue ball meets a ball or a cushion */
    uint8_t gh_x, gh_y;
    fx gh_fx, gh_fy;
    int8_t hit;                    /* the ball the guide meets, -1 = a cushion */
} guide_t;
extern guide_t gd;

/* a fine angle's direction (16.16 vector, length 1 to within 0.01%) */
void aim16_dir(uint16_t a, fx *dx, fx *dy) __banked;
/* the fine angle nearest the direction of (vx, vy) */
uint16_t aim16_of(fx vx, fx vy) __banked;
/* the guide for a shot along (dx, dy): straight, or with the cue raised (elev 1..4) and side on, the curled
 * path the physics will give it (power 0..FX_ONE, side and top as table_shoot_spin takes them) */
void guide_make(table_t *t, fx dx, fx dy, fx power, fx side, fx top, uint8_t elev) __banked;

#endif
