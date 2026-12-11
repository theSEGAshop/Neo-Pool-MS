/* osd.h - what Genesis Plus GX asks of its front end, for the Neo-Pool MD browser emulator (emu.c).
 * Modelled on Genesis Plus GX's sdl/osd.h and sdl/config.h. */
#ifndef _OSD_H_
#define _OSD_H_

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <math.h>
#include <zlib.h>
#include "types.h"

#define MAX_INPUTS 8
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef M_PI
#define M_PI 3.1415926535897932385
#endif

typedef struct { uint8 padtype; } t_input_config;

typedef struct {
  uint8 hq_fm, filter, hq_psg, ym2612, ym2413, ym3438, opll, cd_latency;
  int16 psg_preamp, fm_preamp, cdda_volume, pcm_volume;
  uint32 lp_range;
  int16 low_freq, high_freq, lg, mg, hg;
  uint8 mono, system, region_detect, vdp_mode, master_clock, force_dtack, addr_error, bios, lock_on, add_on,
        hot_swap, invert_mouse, gun_cursor[2], overscan, gg_extra, ntsc, lcd, render,
        enhanced_vscroll, enhanced_vscroll_limit;
  t_input_config input[MAX_INPUTS];
} t_config;

extern t_config config;

#define osd_input_update emu_input_update
extern int emu_input_update(void);
extern int load_archive(char *filename, unsigned char *buffer, int maxsize, char *extension);
extern void error(char *format, ...);

/* no BIOS or lock-on files in the browser */
#define GG_ROM      "./ggenie.bin"
#define AR_ROM      "./areplay.bin"
#define SK_ROM      "./sk.bin"
#define SK_UPMEM    "./sk2chip.bin"
#define CD_BIOS_US  "./bios_CD_U.bin"
#define CD_BIOS_EU  "./bios_CD_E.bin"
#define CD_BIOS_JP  "./bios_CD_J.bin"
#define MD_BIOS     "./bios_MD.bin"
#define MS_BIOS_US  "./bios_U.sms"
#define MS_BIOS_EU  "./bios_E.sms"
#define MS_BIOS_JP  "./bios_J.sms"
#define GG_BIOS     "./bios.gg"

#endif
