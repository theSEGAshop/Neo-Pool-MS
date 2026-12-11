/* sound.c - Neo-Pool SMS's sound: a small PSG music player and the sound effects (bank 0; TSS Studios).
 *
 * Music (tools/gen_music.py makes it): per song four streams (tone 0, tone 1, tone 2, noise) of byte codes,
 * read from the music's data bank, which snd_frame maps into slot 2 for the moment it reads:
 *   0x00-0x5F  a note (semitone, 0 = C2) for the current length; on the noise stream: a drum (0 kick, 1 snare,
 *              2 closed hat, 3 open hat, 4 crash)
 *   0x60       a rest for the current length
 *   0x80|n     length = n frames (1..127)
 *   0xF0 v     loudness 0..15 (15 loudest)
 *   0xF1 i     instrument (an envelope, below)
 *   0xF2 lo hi call the pattern at that offset from the song's start (one level)
 *   0xF3       return from a pattern
 *   0xF4 lo hi go to that offset (the song's loop)
 *   0xF5 t     transpose by t semitones (signed)
 * Sound effects take tone channel 2 and the noise channel for a few frames; the music's own use of them is
 * silenced meanwhile and comes back by itself. */
#include <stdint.h>
#include <stdbool.h>
#include "SMSlib.h"
#include "sound.h"

__sfr __at 0x7F psg;

extern uint8_t cur_slot2;                  /* main.c: the bank slot 2 holds for everyone else */
#define SLOT2_REG (*(volatile uint8_t *)0xFFFF)

/* PSG periods for C2..B9 (3579545 / 32 / f), clamped to 10 bits */
static const uint16_t period[96] = {
    1710,1614,1524,1438,1357,1281,1209,1141,1077,1017, 960, 906,
     855, 807, 762, 719, 679, 641, 605, 571, 539, 508, 480, 453,
     428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
     214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113,
     107, 101,  95,  90,  85,  80,  76,  71,  67,  64,  60,  57,
      53,  50,  48,  45,  42,  40,  38,  36,  34,  32,  30,  28,
      27,  25,  24,  22,  21,  20,  19,  18,  17,  16,  15,  14,
      13,  13,  12,  11,  11,  10,   9,   9,   8,   8,   7,   7 };

/* envelopes: loudness drop per frame step, as a list ending in 0xFF (hold the last) */
static const uint8_t env0[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0xFF };              /* pluck */
static const uint8_t env1[] = { 0, 0, 1, 1, 2, 2, 2, 3, 3, 3, 3, 4, 0xFF };                                   /* pad / sustained */
static const uint8_t env2[] = { 0, 2, 4, 6, 8, 10, 12, 15, 0xFF };                                           /* short stab */
static const uint8_t env3[] = { 3, 1, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 0xFF };                        /* swell */
static const uint8_t env4[] = { 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0xFF };  /* bell */
static const uint8_t *const envs[5] = { env0, env1, env2, env3, env4 };

typedef struct {
    const uint8_t *p, *ret;            /* read pointer; return point of a pattern call (0: none) */
    uint8_t len, left;                 /* note length, frames left of this event */
    uint8_t vol, inst, envpos;
    int8_t  tr;
    uint8_t note;                      /* sounding note, 0xFF silent */
} chan_t;

static chan_t ch[4];
static const uint8_t *song;            /* the song's start (in its bank, at slot 2) */
static uint8_t song_bank;
static bool playing, music_on = true;
static uint8_t sfx_left, sfx_kind, sfx_t, sfx_vol;

static void tone(uint8_t c, uint16_t p) { psg = (uint8_t)(0x80 | (c << 5) | (p & 15)); psg = (uint8_t)(p >> 4); }
static void att(uint8_t c, uint8_t a) { psg = (uint8_t)(0x90 | (c << 5) | (a & 15)); }

void snd_init(void)
{
    for (uint8_t c = 0; c < 4; c++) att(c, 15);
    playing = false; sfx_left = 0;
}

void snd_music_enable(bool on)
{
    music_on = on;
    if (!on) for (uint8_t c = 0; c < 4; c++) if (c != 3 || !sfx_left) att(c, 15);
}
bool snd_music_enabled(void) { return music_on; }

/* song: its offset table entry (bank, address) from music.h */
void snd_play(uint8_t bank, const uint8_t *start)
{
    song_bank = bank; song = start;
    SLOT2_REG = bank;
    for (uint8_t c = 0; c < 4; c++) {
        chan_t *k = &ch[c];
        const uint16_t off = start[c * 2] | (start[c * 2 + 1] << 8);
        k->p = start + off; k->ret = 0; k->len = 8; k->left = 1; k->vol = 12; k->inst = 0; k->envpos = 0; k->tr = 0;
        k->note = 0xFF;
    }
    SLOT2_REG = cur_slot2;
    playing = true;
}

void snd_stop(void)
{
    playing = false;
    for (uint8_t c = 0; c < 4; c++) if (c < 2 || !sfx_left) att(c, 15);
}

static void drum(uint8_t d, uint8_t v)
{
    /* kick and snare use tone 2 pitched noise? no: plain white noise at three rates, loudness by envelope */
    psg = (uint8_t)(0xE0 | 0x04 | (d == 0 ? 2 : d == 1 ? 1 : 0));
    att(3, (uint8_t)(15 - v));
}

static void chan_step(uint8_t c)
{
    chan_t *k = &ch[c];
    if (--k->left) return;
    for (;;) {
        uint8_t b = *k->p++;
        if (b < 0x60) {                                  /* a note */
            k->left = k->len; k->envpos = 0;
            if (c == 3) { k->note = b; }
            else { int16_t n = (int16_t)b + k->tr; if (n < 0) n = 0; if (n > 95) n = 95; k->note = (uint8_t)n; }
            return;
        }
        if (b == 0x60) { k->left = k->len; k->note = 0xFF; return; }
        if (b & 0x80 && b < 0xF0) { k->len = b & 0x7F; continue; }
        switch (b) {
        case 0xF0: k->vol = *k->p++; break;
        case 0xF1: k->inst = *k->p++; break;
        case 0xF2: { uint16_t o = k->p[0] | (k->p[1] << 8); k->ret = k->p + 2; k->p = song + o; break; }
        case 0xF3: k->p = k->ret; k->ret = 0; break;
        case 0xF4: { uint16_t o = k->p[0] | (k->p[1] << 8); k->p = song + o; break; }
        case 0xF5: k->tr = (int8_t)*k->p++; break;
        default: k->left = 255; k->note = 0xFF; return;   /* 0xFF: the end (silence) */
        }
    }
}

static void chan_out(uint8_t c)
{
    chan_t *k = &ch[c];
    if (k->note == 0xFF || !music_on) { att(c, 15); return; }
    const uint8_t *e = envs[k->inst < 5 ? k->inst : 0];
    uint8_t drop = e[k->envpos];
    if (e[k->envpos + 1] != 0xFF) k->envpos++;
    int8_t a = (int8_t)(15 - k->vol + drop);
    if (a > 15) a = 15;
    if (c == 3) {
        /* drums: their own short shapes */
        uint8_t t = k->envpos, d = k->note;
        int8_t v = (int8_t)k->vol - (int8_t)(t * (d == 3 ? 1 : d == 4 ? 1 : d == 2 ? 4 : 2));
        if (v <= 0) { att(3, 15); return; }
        psg = (uint8_t)(0xE0 | 0x04 | (d == 0 ? 2 : d == 1 ? 1 : 0));
        att(3, (uint8_t)(15 - v));
        return;
    }
    tone(c, period[k->note]);
    att(c, (uint8_t)a);
}

/* ---- sound effects ---- */
void snd_sfx(uint8_t kind, uint8_t vol)
{
    if (sfx_left && kind < sfx_kind && sfx_kind >= SFX_POCKET) return;   /* a click doesn't cut a pocket/jingle */
    sfx_kind = kind; sfx_t = 0; sfx_vol = vol > 15 ? 15 : vol;
    sfx_left = kind == SFX_WIN ? 60 : kind == SFX_FOUL ? 24 : kind == SFX_POCKET ? 14 : kind == SFX_CUE ? 6 : 4;
}

static void sfx_frame(void)
{
    if (!sfx_left) return;
    const uint8_t t = sfx_t++;
    int8_t v = (int8_t)sfx_vol;
    switch (sfx_kind) {
    case SFX_CLICK:      /* ball on ball: a short high tick */
        tone(2, 40 + t * 6); att(2, (uint8_t)(15 - (v - t * 4 > 0 ? v - t * 4 : 0))); att(3, 15); break;
    case SFX_CUSHION:    /* a dull thud */
        tone(2, 600 + t * 80); att(2, (uint8_t)(15 - (v - t * 3 > 0 ? v - t * 3 : 0)));
        psg = 0xE6; att(3, (uint8_t)(15 - (v - 4 - t * 3 > 0 ? v - 4 - t * 3 : 0))); break;
    case SFX_CUE:        /* the cue's strike */
        tone(2, 200 + t * 30); att(2, (uint8_t)(15 - (v - t * 2 > 0 ? v - t * 2 : 0)));
        psg = 0xE5; att(3, (uint8_t)(t < 3 ? 15 - v + 2 : 15)); break;
    case SFX_POCKET:     /* the drop: a falling rattle */
        tone(2, 300 + t * 25); att(2, (uint8_t)(15 - (v - (t >> 1) > 0 ? v - (t >> 1) : 0)));
        psg = (uint8_t)(0xE4 | (t & 1 ? 1 : 2)); att(3, (uint8_t)(t < 8 ? 15 - v + 3 + (t >> 1) : 15)); break;
    case SFX_MOVE:       /* menu move */
        tone(2, 180); att(2, (uint8_t)(t < 2 ? 5 : 15)); att(3, 15); break;
    case SFX_SELECT:     /* menu select: two notes */
        tone(2, t < 2 ? 160 : 120); att(2, 4 + t); att(3, 15); break;
    case SFX_FOUL: {     /* a low buzz, down */
        tone(2, 700 + t * 20); att(2, (uint8_t)(4 + (t >> 2))); att(3, 15); break; }
    case SFX_WIN: {      /* a little fanfare: C E G C' */
        static const uint16_t fan[4] = { 214, 170, 143, 107 };
        uint8_t n = t / 12; if (n > 3) n = 3;
        tone(2, fan[n]); att(2, (uint8_t)(3 + (t % 12) / 3)); att(3, 15); break; }
    }
    if (--sfx_left == 0) { att(2, 15); att(3, 15); }
}

/* once a frame (main.c's vblank) */
void snd_frame(void)
{
    if (playing) {
        SLOT2_REG = song_bank;
        for (uint8_t c = 0; c < 4; c++) chan_step(c);
        for (uint8_t c = 0; c < 4; c++) if (!(sfx_left && c >= 2)) chan_out(c);
        SLOT2_REG = cur_slot2;
    }
    sfx_frame();
}
