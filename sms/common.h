/* common.h - what Neo-Pool SMS's screens share (main.c, bank 0). TSS Studios. */
#ifndef COMMON_H
#define COMMON_H
#include <stdint.h>
#include <stdbool.h>
#include "SMSlib.h"
#include "fixed.h"

#define NPS_VERSION "V0.2.1"

/* code banks (slot 1) - tools/build.sh links them there */
/* data banks (slot 2) */
#define BANK_GFX   16
#define BANK_MUSIC 17

extern uint8_t cur_slot2;                       /* the bank slot 2 normally holds */
void map_slot2(uint8_t bank);
uint8_t px_x(fx x);                             /* table units -> screen pixels */
uint8_t px_y(fx y);
extern volatile uint16_t frames;                /* vblanks since power-on */
extern bool is_pal;

/* pads: bit per button, from SMSlib (PORT_A_KEY_UP etc.); pad 2 only while the link isn't using port 2 */
extern uint16_t pad_held, pad_pressed;
void wait_frame(void);                          /* to the next vblank, then sprites and pads */
void pad_read(void);
#define K_UP    (PORT_A_KEY_UP | PORT_B_KEY_UP)
#define K_DOWN  (PORT_A_KEY_DOWN | PORT_B_KEY_DOWN)
#define K_LEFT  (PORT_A_KEY_LEFT | PORT_B_KEY_LEFT)
#define K_RIGHT (PORT_A_KEY_RIGHT | PORT_B_KEY_RIGHT)
#define K_1     (PORT_A_KEY_1 | PORT_B_KEY_1)
#define K_2     (PORT_A_KEY_2 | PORT_B_KEY_2)
#define K_PAUSE 0x8000                          /* the console's PAUSE button (an NMI): see main.c */
bool repeat_key(uint16_t k);                    /* pressed, or held long enough to repeat */

/* text: rows of 32 tiles; yellow = the second font; draws on the name table at once (call in the vblank's
 * shadow or with the display off for big changes) */
void txt(uint8_t x, uint8_t y, const char *s, bool yellow);
void txt_center(uint8_t y, const char *s, bool yellow);
void txt_clear(uint8_t x, uint8_t y, uint8_t n);
void txt_num(uint8_t x, uint8_t y, int16_t v, uint8_t width, bool yellow);
void put_tile(uint8_t x, uint8_t y, uint16_t t);
void screen_table(void);                        /* the table and its carpet */
void screen_carpet(void);                       /* only the carpet (menus) */
void sprites_clear(void);
void spr(uint8_t x, uint8_t y, uint8_t tile);   /* one sprite this frame (tile within the sprite set) */

/* small helpers */
void u16_to_str(uint16_t v, char *s);           /* decimal, no padding */
void str_cpy(char *d, const char *s);

/* screens (banked) */
uint8_t screen_splash(void) __banked;
uint8_t screen_title(void) __banked;            /* 0 play, 1 online */
uint8_t screen_menu(void) __banked;             /* 0 back, 1 start */
void    screen_game(void) __banked;
uint8_t screen_online(void) __banked;           /* 0 back, 1 a game was set up (online play starts) */
void    music_title(void);
void    music_game(void);

/* the game the menu set up (play.c reads it) */
#include "modes.h"
#include "aim.h"
extern game_config_t setup;
extern uint8_t setup_humans;                   /* seats 0..humans-1 are people, the rest CPU */
extern bool online;                            /* a game over the adapter (net_sms.c) */
#endif
