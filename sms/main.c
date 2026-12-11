/* main.c - Neo-Pool SMS: start-up, the frame, pads, text and the screens' order (bank 0). TSS Studios.
 *
 * Memory: code bank 0 (this, SMSlib, the maths, the sound, the adapter link) is always there; the pool core and
 * the screens are __banked code in slot 1; graphics and music are data banks paged into slot 2. */
#include "common.h"
#include "sound.h"
#include "gfx.h"

uint8_t cur_slot2 = 2;
volatile uint16_t frames;
bool is_pal;
uint16_t pad_held, pad_pressed;
static uint16_t held_since;
game_config_t setup;
uint8_t setup_humans = 1;
bool online;

#define SLOT2_REG (*(volatile uint8_t *)0xFFFF)
void map_slot2(uint8_t bank) { cur_slot2 = bank; SLOT2_REG = bank; }

/* table units (16.16) to screen pixels: 7/8 scale from the cloth's corner. The whole part comes from the top
 * word (a 32-bit shift by 16 is a loop on SDCC) */
typedef union { fx f; int16_t w[2]; } fxw_t;
uint8_t px_x(fx x) { fxw_t u; u.f = x; int16_t h = u.w[1]; if (h < 0) h = 0; if (h > 256) h = 256; return (uint8_t)(CLOTH_X0 + h - (h >> 3)); }
uint8_t px_y(fx y) { fxw_t u; u.f = y; int16_t h = u.w[1]; if (h < 0) h = 0; if (h > 128) h = 128; return (uint8_t)(CLOTH_Y0 + h - (h >> 3)); }

/* the pad is read every frame here, and presses are kept until the game loop takes them, so a press made while
 * the loop is busy (a guide being worked out, the balls rolling) is never lost */
static volatile uint16_t isr_held, isr_pressed;
static void vblank(void)
{
    frames++;
    const uint16_t k = SMS_getKeysStatus();
    isr_pressed |= k & ~isr_held;
    isr_held = k;
    snd_frame();
}

void pad_read(void)
{
    uint16_t k, p;
    __critical { k = isr_held; p = isr_pressed; isr_pressed = 0; }
    if (online) { k &= 0x003F; p &= 0x003F; }         /* port 2 is the adapter: not a pad */
    if (SMS_queryPauseRequested()) { SMS_resetPauseRequest(); k |= K_PAUSE; pad_pressed |= K_PAUSE; }
    pad_pressed = (pad_pressed & K_PAUSE) | (p & ~K_PAUSE);
    if ((k & ~K_PAUSE) != (pad_held & ~K_PAUSE)) held_since = frames;
    pad_held = k & ~K_PAUSE;
}

bool repeat_key(uint16_t k)
{
    if (pad_pressed & k) return true;
    if (!(pad_held & k)) return false;
    const uint16_t t = frames - held_since;
    return t > 18 && (t & 3) == 0;
}

void wait_frame(void)
{
    SMS_waitForVBlank();
    SMS_copySpritestoSAT();
    pad_pressed &= K_PAUSE;                         /* a pause press lasts until read */
    pad_read();
    SMS_initSprites();
}

void sprites_clear(void) { SMS_initSprites(); SMS_copySpritestoSAT(); }

void spr(uint8_t x, uint8_t y, uint8_t tile) { SMS_addSprite(x, y, tile); }

void put_tile(uint8_t x, uint8_t y, uint16_t t) { SMS_setNextTileatXY(x, y); SMS_setTile(t); }

void txt(uint8_t x, uint8_t y, const char *s, bool yellow)
{
    const uint16_t base = yellow ? GFX_FONT_Y : GFX_FONT_W;
    SMS_setNextTileatXY(x, y);
    while (*s && x < 32) {
        uint8_t c = (uint8_t)*s++;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c < 32 || c > 95) c = '?';
        SMS_setTile(base + c - 32);
        x++;
    }
}

void txt_center(uint8_t y, const char *s, bool yellow)
{
    uint8_t n = 0; while (s[n]) n++;
    txt((uint8_t)(n >= 32 ? 0 : (32 - n) / 2), y, s, yellow);
}

void txt_clear(uint8_t x, uint8_t y, uint8_t n)
{
    SMS_setNextTileatXY(x, y);
    while (n-- && x++ < 32) SMS_setTile(GFX_SOLID);
}

void u16_to_str(uint16_t v, char *s)
{
    char b[6]; uint8_t n = 0;
    do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *s++ = b[--n];
    *s = 0;
}

void str_cpy(char *d, const char *s) { while ((*d++ = *s++)) ; }

void txt_num(uint8_t x, uint8_t y, int16_t v, uint8_t width, bool yellow)
{
    char b[8]; uint8_t i = 0;
    if (v < 0) { b[i++] = '-'; v = -v; }
    u16_to_str((uint16_t)v, b + i);
    uint8_t n = 0; while (b[n]) n++;
    txt_clear(x, y, width);
    txt((uint8_t)(x + (n < width ? width - n : 0)), y, b, yellow);
}

static void load_gfx(void)
{
    const uint8_t keep = cur_slot2;
    map_slot2(BANK_GFX);
    SMS_loadTiles(gfx_bg_tiles, 0, GFX_BG_TILES * 32);
    SMS_loadTiles(gfx_spr_tiles, 256, GFX_SPR_TILES * 32);
    SMS_loadBGPalette(gfx_bg_pal);
    SMS_loadSpritePalette(gfx_spr_pal);
    map_slot2(keep);
}

void screen_table(void)
{
    const uint8_t keep = cur_slot2;
    map_slot2(BANK_GFX);
    SMS_loadTileMap(0, 0, gfx_table_map, 32 * 24 * 2);
    map_slot2(keep);
}

void screen_carpet(void)
{
    /* the carpet is the table screen's top rows, repeated (rows 0-3 have no table in them) */
    const uint8_t keep = cur_slot2;
    map_slot2(BANK_GFX);
    for (uint8_t y = 0; y < 24; y++) SMS_loadTileMap(0, y, gfx_table_map + (y & 1) * 64, 64);
    map_slot2(keep);
}

void main(void)
{
    SMS_displayOff();
    SMS_VRAMmemsetW(0, 0, 16384);
    SMS_useFirstHalfTilesforSprites(false);
    SMS_setSpriteMode(SPRITEMODE_NORMAL);
    SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
    is_pal = false;                                 /* (only the link would care) */
    load_gfx();
    snd_init();
    SMS_setFrameInterruptHandler(vblank);
    sprites_clear();
    SMS_displayOn();

    screen_splash();
    for (;;) {
        uint8_t t = screen_title();
        if (t == 1) {
            if (screen_online()) screen_game();
            online = false;
            continue;
        }
        if (screen_menu()) screen_game();
    }
}

SMS_EMBED_SEGA_ROM_HEADER_16KB(9999, 1);
SMS_EMBED_SDSC_HEADER_16KB(0, 10, 2026, 12, 11, "TSS Studios", "Neo-Pool SMS", "Pool for the Master System, online through the Neo-Pool adapter");
