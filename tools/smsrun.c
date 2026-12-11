/* smsrun.c - headless Master System runner (Genesis Plus GX) for testing the Neo-Pool SMS ROM.
 *
 *   smsrun ROM FRAMES [script] [-o outdir] [-pal] [-net SOCKPATH host|join]
 *
 * script lines:  F <frame> <pad1-hex>   hold pad 1 bits from that frame (U=1 D=2 L=4 R=8 B1=0x10 B2=0x20 PAUSE=0x80)
 *                S <frame>              save a screenshot outdir/shot_<frame>.ppm
 *                R <frame> <addr-hex> <n>  print n bytes of work RAM at addr (0xC000-0xDFFF)
 * Port 2 holds the virtual Neo-Pool adapter (smsnet.c) when -net is given, else nothing. */
#include <stdint.h>
#include "shared.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

t_config config;
static uint8_t *rom; static int rom_n;
static uint32_t pixels[320 * 240];
static int16_t sndbuf[8192];
static uint16_t pad1;
extern unsigned long long *z80_prof;
static const char *profout;
static FILE *wavf; static long wavn;

void error(char *f, ...) { (void)f; }
int emu_input_update(void) { input.pad[0] = pad1; return 1; }
int load_archive(char *fn, unsigned char *buf, int max, char *ext)
{
    (void)fn; int n = rom_n < max ? rom_n : max; memcpy(buf, rom, n); if (ext) strcpy(ext, "SMS"); return n;
}

/* the virtual adapter (smsnet.c) */
void smsnet_init(const char *sock, int host);
void smsnet_frame(void);
unsigned char smsnet_read(void);
void smsnet_write(unsigned char data, unsigned char mask);
extern int smsnet_on;

static void shot(const char *dir, int f)
{
    char p[512]; snprintf(p, sizeof p, "%s/shot_%05d.ppm", dir, f);
    FILE *o = fopen(p, "wb"); if (!o) return;
    int w = bitmap.viewport.w, h = bitmap.viewport.h, x0 = bitmap.viewport.x, y0 = bitmap.viewport.y;
    fprintf(o, "P6 %d %d 255\n", w, h);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint32_t c = pixels[(y + y0) * 320 + x + x0];
        fputc((c >> 16) & 255, o); fputc((c >> 8) & 255, o); fputc(c & 255, o);
    }
    fclose(o);
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage\n"); return 1; }
    FILE *f = fopen(argv[1], "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); rom_n = ftell(f); fseek(f, 0, SEEK_SET);
    rom = malloc(rom_n); fread(rom, 1, rom_n, f); fclose(f);
    int frames = atoi(argv[2]);
    const char *script = NULL, *outdir = ".", *sock = NULL; int pal = 0, host = 0;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "-o")) outdir = argv[++i];
        else if (!strcmp(argv[i], "-pal")) pal = 1;
        else if (!strcmp(argv[i], "-wav")) { wavf = fopen(argv[++i], "wb"); fwrite("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x02\0\x44\xac\0\0\x10\xb1\x02\0\x04\0\x10\0data\0\0\0\0", 1, 44, wavf); }
        else if (!strcmp(argv[i], "-prof")) { profout = argv[++i]; z80_prof = calloc(0x10000 + 64 * 16384, 8); }
        else if (!strcmp(argv[i], "-net")) { sock = argv[++i]; host = !strcmp(argv[++i], "host"); }
        else script = argv[i];
    }
    memset(&config, 0, sizeof config);
    config.psg_preamp = 150; config.fm_preamp = 100; config.hq_psg = 1;
    config.region_detect = pal ? 2 : 1;   /* 1 USA, 2 EUROPE */
    config.master_clock = 0; config.vdp_mode = 0;
    config.system = SYSTEM_SMS2; config.bios = 0;
    config.overscan = 0; config.lp_range = 0x9999; config.ym2413 = 0;
    input.system[0] = SYSTEM_GAMEPAD;
    input.system[1] = sock ? SYSTEM_NPLINK : NO_SYSTEM;
    for (int i = 0; i < MAX_INPUTS; i++) config.input[i].padtype = DEVICE_PAD2B;
    memset(&bitmap, 0, sizeof bitmap);
    bitmap.width = 320; bitmap.height = 240; bitmap.pitch = 320 * 4; bitmap.data = (uint8 *)pixels;
    bitmap.viewport.changed = 3;
    if (!load_rom("game.sms")) { fprintf(stderr, "load failed\n"); return 1; }
    audio_init(44100, 0);
    if (sock) smsnet_init(sock, host);
    system_init(); system_reset();

    /* script */
    static int sf[4096]; static unsigned sv[4096]; int sn = 0;
    static int shf[4096]; int shn = 0;
    static int rf[512]; static unsigned ra[512]; static int rn_[512]; int rn = 0;
    if (script) {
        FILE *s = fopen(script, "r"); char line[256];
        while (s && fgets(line, sizeof line, s)) {
            int fr; unsigned v; int n;
            if (sscanf(line, "F %d %x", &fr, &v) == 2) { sf[sn] = fr; sv[sn++] = v; }
            else if (sscanf(line, "S %d", &fr) == 1) shf[shn++] = fr;
            else if (sscanf(line, "R %d %x %d", &fr, &v, &n) == 3) { rf[rn] = fr; ra[rn] = v; rn_[rn++] = n; }
        }
        if (s) fclose(s);
    }
    int si = 0;
    for (int fr = 0; fr < frames; fr++) {
        while (si < sn && sf[si] <= fr) { uint16_t v = 0, b = sv[si++];
            if (b & 1) v |= INPUT_UP; if (b & 2) v |= INPUT_DOWN; if (b & 4) v |= INPUT_LEFT; if (b & 8) v |= INPUT_RIGHT;
            if (b & 0x10) v |= INPUT_BUTTON1; if (b & 0x20) v |= INPUT_BUTTON2; if (b & 0x80) v |= INPUT_START;
            pad1 = v; }
        system_frame_sms(0);
        { int ns = audio_update(sndbuf); if (wavf) { fwrite(sndbuf, 4, ns, wavf); wavn += ns; } }
        if (sock) smsnet_frame();
        for (int k = 0; k < shn; k++) if (shf[k] == fr) shot(outdir, fr);
        for (int k = 0; k < rn; k++) if (rf[k] == fr) {
            printf("RAM %d %04X:", fr, ra[k]);
            for (int j = 0; j < rn_[k]; j++) printf(" %02X", work_ram[(ra[k] + j) & 0x1FFF]);
            printf("\n"); fflush(stdout);
        }
    }
    shot(outdir, frames);
    if (wavf) { uint32_t d = (uint32_t)wavn * 4, r = d + 36; fseek(wavf, 4, SEEK_SET); fwrite(&r, 4, 1, wavf); fseek(wavf, 40, SEEK_SET); fwrite(&d, 4, 1, wavf); fclose(wavf); }
    if (sock) { extern void smsnet_bye(void); smsnet_bye(); }
    if (profout) { FILE *pf = fopen(profout, "w"); for (int a = 0; a < 0x10000 + 64 * 16384; a++) if (z80_prof[a]) { unsigned k = a < 0x10000 ? (unsigned)a : ((unsigned)(a - 0x10000) >> 14) << 16 | (0x4000 + ((a - 0x10000) & 0x3FFF)); fprintf(pf, "%06X %llu\n", k, z80_prof[a]); } fclose(pf); }
    return 0;
}
