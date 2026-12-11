/* fineaim.h - high-resolution aiming for the front end's cueing (FINE AIM) mode.
 * An aim angle here is 0..16383 for one turn (AIM16_TURN), 64 times finer than the core's 8-bit angle
 * (aim.h) and in the same orientation: 0 = +x, 4096 = +y (down the screen). A multiple of 64 gives
 * exactly aim_dir(angle / 64) (tests/aimcheck.c checks all 256), so coarse aiming is unchanged.
 * The core takes the shot direction as a vector, so nothing in the core changes. */
#ifndef FINEAIM_H
#define FINEAIM_H
#include <stdint.h>
#include "fixed.h"

#define AIM16_TURN   16384
#define AIM16_COARSE 64            /* one step of the 8-bit angle */

/* unit vector (16.16) for a fine angle */
void aim16_dir(uint16_t a, fx *dx, fx *dy);
/* fine angle closest to the direction of (dx, dy) */
uint16_t aim16_from_vector(fx dx, fx dy);
/* angle in 1/100 degree (0..35998) */
uint16_t aim16_centideg(uint16_t a);
/* asin(s) for 0 <= s <= 1 (16.16), in 1/100 degree (0..9000) */
uint16_t fx_asin_centideg(fx s);

#endif
