/* aim.h - aiming direction from an 8-bit angle (256 steps per turn). Integer only. */
#ifndef AIM_H
#define AIM_H

#include "fixed.h"
#include <stdint.h>

/* angle 0 = along +x (towards the rack), 64 = +y (down the screen), 128 = -x, 192 = -y.
 * The result is a unit vector in 16.16 fixed point. */
void aim_dir(uint8_t angle, fx *dx, fx *dy) BANKED;

/* The angle whose direction is closest to the vector (dx, dy): the inverse of aim_dir, used to line the
 * aim up with a ball. A coarse search (every 8th angle) followed by a fine one keeps it cheap. */
uint8_t aim_from_vector(fx dx, fx dy) BANKED;

#endif
