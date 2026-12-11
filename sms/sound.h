/* sound.h - Neo-Pool SMS's music player and sound effects (sound.c, bank 0). */
#ifndef SOUND_H
#define SOUND_H
#include <stdint.h>
#include <stdbool.h>

enum { SFX_MOVE, SFX_SELECT, SFX_CLICK, SFX_CUSHION, SFX_CUE, SFX_POCKET, SFX_FOUL, SFX_WIN };

void snd_init(void);
void snd_frame(void);                          /* once a frame, from the vblank interrupt */
void snd_play(uint8_t bank, const uint8_t *start);
void snd_stop(void);
void snd_sfx(uint8_t kind, uint8_t vol);       /* vol 0..15 */
void snd_music_enable(bool on);
bool snd_music_enabled(void);

#endif
