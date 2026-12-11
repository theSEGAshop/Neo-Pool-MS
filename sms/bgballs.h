/* bgballs.h - balls at rest painted into the background (bgballs.c) */
#ifndef BGBALLS_H
#define BGBALLS_H
#include <stdint.h>
void bg_reset(void) __banked;                 /* after the table screen is drawn: nothing painted */
/* sx, sy, tile: where each ball's sprite would go (as spr() takes them); want: the balls to paint.
 * Painted balls that moved, changed or aren't wanted any more go back to sprites. Returns the painted ones. */
uint16_t bg_sync(const uint8_t *sx, const uint8_t *sy, const uint8_t *tile, uint16_t want) __banked;
uint16_t bg_painted(void) __banked;
#endif
