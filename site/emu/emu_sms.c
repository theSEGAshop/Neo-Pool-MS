/* emu_sms.c - Neo-Pool SMS in the browser: a small front end for Genesis Plus GX in Master System mode, with
 * the Neo-Pool adapter (smsadapter.c) in port 2, so a browser player can play online against a real Master
 * System with a Pico adapter, or another browser. Made from Neo-Pool MD's adapter/emu/emu.c.
 *
 * Built to WebAssembly by .github/workflows/site.yml (Emscripten), and natively by tests/emu_sms_test.c.
 * The page (../web/index.html) does the rest: the canvas, sound, keys and pads, saves, and the
 * message server. Everything here is driven by the page, one call per video frame:
 *
 *   emu_load(rom, size, rate)  the game (the page has it) and the sound's sample rate; 1 = ok
 *   emu_frame(pad, now_ms)     runs one frame with pad 1 held as given (page bits: 1 U, 2 D, 4 L, 8 R, 0x10 button 1,
 *                              0x20 button 2, 0x80 PAUSE); returns the number
 *                              of stereo sound samples made (emu_audio())
 *   emu_video()                the picture as RGBA, emu_width() x emu_height()
 *   emu_room(in, epoch, now)   the page paired us into a room (or ended it)
 *   emu_in(sender, msg, n)     a message from the room; messages for it come through npl_out (JS)
 *   emu_link_status()          0-3, as the adapter's LED
 *
 * Genesis Plus GX is (c) Charles MacDonald and Eke-Eke, under its own non-commercial licence: free
 * to share, not to sell; changed source must go with it (adapter/emu/README.md). */
#include "shared.h"
#include "smsadapter.h"

#if defined(__wasm__)
/* WebAssembly (clang, wasm32-wasi: build.sh web): the page's loader (nps_emu_loader.js) gives the room's outbox
   as the import env.npl_out, which calls Module.nplOut; the page publishes it to room/<room>/<our id> */
#define EXPORT __attribute__((visibility("default"), used))
__attribute__((import_module("env"), import_name("npl_out"))) int npl_out(const uint8_t *m, int n);
#else
#define EXPORT
static int (*out_fn)(const uint8_t *m, int n);
void emu_set_out(int (*fn)(const uint8_t *, int)) { out_fn = fn; }   /* the native test's outbox */
static int npl_out(const uint8_t *m, int n) { return out_fn ? out_fn(m, n) : 0; }
#endif

t_config config;
static const uint8_t *rom_data;
static int rom_size;
static uint16_t pad1;
static uint32_t frame_ms;

#define BMP_W 320
#define BMP_H 240
static uint32_t pixels[BMP_W * BMP_H];      /* the core draws here (32 bpp, 0x00RRGGBB) */
static uint32_t rgba[BMP_W * BMP_H];        /* the same as RGBA bytes, for a canvas */
static int16_t sound[4096 * 2];          /* a frame of sound: up to 96 kHz / 50 Hz stereo samples */

void error(char *format, ...) { (void)format; }
int emu_input_update(void)
{
    uint16_t v = 0;
    if (pad1 & 0x01) v |= INPUT_UP; if (pad1 & 0x02) v |= INPUT_DOWN; if (pad1 & 0x04) v |= INPUT_LEFT; if (pad1 & 0x08) v |= INPUT_RIGHT;
    if (pad1 & 0x10) v |= INPUT_BUTTON1; if (pad1 & 0x20) v |= INPUT_BUTTON2; if (pad1 & 0x80) v |= INPUT_START;   /* START: PAUSE */
    input.pad[0] = v;
    return 1;
}

/* the core asks for the ROM by file name; it is already in memory */
int load_archive(char *filename, unsigned char *buffer, int maxsize, char *extension)
{
    if (!rom_data || strcmp(filename, "neopool.sms") != 0) return 0;
    const int n = rom_size < maxsize ? rom_size : maxsize;
    memcpy(buffer, rom_data, n);
    if (extension) strcpy(extension, "SMS");
    return n;
}

static bool link_out(void *ctx, const uint8_t *m, uint16_t n) { (void)ctx; return npl_out(m, n) != 0; }

static void defaults(void)
{
    memset(&config, 0, sizeof config);
    config.psg_preamp = 150; config.fm_preamp = 100; config.cdda_volume = 100; config.pcm_volume = 100;
    config.hq_fm = 1; config.hq_psg = 1; config.filter = 1;
    config.low_freq = 200; config.high_freq = 8000; config.lg = 100; config.mg = 100; config.hg = 100;
    config.lp_range = 0x9999;
    config.ym2612 = YM2612_DISCRETE; config.ym2413 = 0;
    config.system = SYSTEM_SMS2; config.region_detect = 1; config.bios = 0;
    config.overscan = 0;
    input.system[0] = SYSTEM_GAMEPAD;
    input.system[1] = SYSTEM_NPLINK;                 /* port 2: the Neo-Pool adapter */
    for (int i = 0; i < MAX_INPUTS; i++) config.input[i].padtype = DEVICE_PAD2B;
}

EXPORT int emu_load(const uint8_t *rom, int size, int rate)
{
    rom_data = rom; rom_size = size;
    defaults();
    memset(&bitmap, 0, sizeof bitmap);
    bitmap.width = BMP_W; bitmap.height = BMP_H; bitmap.pitch = BMP_W * 4;
    bitmap.data = (uint8 *)pixels;
    bitmap.viewport.changed = 3;
    if (!load_rom("neopool.sms")) return 0;
    audio_init(rate > 0 ? rate : 48000, 0);
    smsad_init(link_out, 0);
    system_init();
    system_reset();
    return 1;
}

EXPORT int emu_frame(int pad, uint32_t now_ms)
{
    pad1 = (uint16_t)pad;
    frame_ms = now_ms;
    system_frame_sms(0);
    smsad_frame(now_ms);
    return audio_update(sound);
}

EXPORT void emu_reset(void) { system_reset(); }

EXPORT const uint8_t *emu_video(void)
{
    const int w = bitmap.viewport.w, h = bitmap.viewport.h, x0 = bitmap.viewport.x, y0 = bitmap.viewport.y;
    for (int y = 0; y < h; y++) {
        const uint32_t *s = &pixels[(y + y0) * BMP_W + x0];
        uint32_t *d = &rgba[y * w];
        for (int x = 0; x < w; x++) {
            const uint32_t p = s[x];
            d[x] = 0xFF000000u | ((p & 0xFF) << 16) | (p & 0xFF00) | ((p >> 16) & 0xFF);   /* little-endian RGBA */
        }
    }
    return (const uint8_t *)rgba;
}
EXPORT int emu_width(void) { return bitmap.viewport.w; }
EXPORT int emu_height(void) { return bitmap.viewport.h; }
EXPORT const int16_t *emu_audio(void) { return sound; }

/* the Z80's work RAM, for tests */
EXPORT uint8_t emu_ram(uint32_t addr) { return work_ram[addr & 0x1FFF]; }

EXPORT void emu_room(int in_room, int epoch, uint32_t now_ms) { smsad_room(in_room != 0, (uint16_t)epoch, now_ms); }
EXPORT void emu_in(const char *sender, const uint8_t *m, int n) { smsad_in(sender, m, (uint16_t)n); }
EXPORT int emu_link_status(void) { return smsad_status(); }

/* where emu_in's arguments go: the page writes the sender and message here */
static uint8_t inbox[512];
static char inbox_from[16];
EXPORT uint8_t *emu_inbox(void) { return inbox; }
EXPORT char *emu_inbox_from(void) { return inbox_from; }
EXPORT void emu_in_box(int n) { if (n > 0 && n <= (int)sizeof inbox) smsad_in(inbox_from, inbox, (uint16_t)n); }

EXPORT const char *emu_link_debug(void) { return smsad_debug(); }
