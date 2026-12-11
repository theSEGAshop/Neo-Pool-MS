/* smsadapter.c - the Neo-Pool adapter inside the browser's Master System emulator: a virtual Pico in port 2
 * running Neo-Pool SMS's game link (adapter/npsm.c), exactly as the real adapter's npsm mode does.
 *
 * The lines follow adapter/radio/msmc_link.pio: the console clocks 64 command bits on TH with TR's falling edges;
 * the next falling edge turns the link round, after which every TR edge brings the next answer nibble on D0-D3;
 * one more falling edge after the last lets go. The answers are npsm_command's.
 *
 * The room: chan.c carries the frames to the other adapter through the message server, as on the Pico; the
 * bridge (bridge.c) is there only for chan.c, with its taps sending the room's frames to npsm.c - the same way
 * the firmware's npsm_core1 does it. TSS Studios. */
#include "smsadapter.h"
#include "../adapter/npsm.h"
#include "../adapter/bridge.h"
#include "../adapter/chan.h"

static bridge_t br;
static chan_t ch;
static bool ready;
static uint32_t now;
static uint8_t tr = 1, th = 1;
static int stage, nbits, nnib, inib;
static uint8_t cmd[8], outb[64], dlines = 0x0F;

/* the bridge's own link side is never used here: its lines read idle */
static uint8_t hw_read(void *ctx) { (void)ctx; return 0x1F; }
static void hw_set(void *ctx, uint8_t low) { (void)ctx; (void)low; }
static bool bridge_out(void *ctx, const uint8_t *f, uint16_t n) { (void)ctx; return chan_from_bridge(&ch, f, n); }
static bool npsm_out(void *ctx, const uint8_t *f, uint16_t n) { (void)ctx; return chan_from_bridge(&ch, f, n); }
static void tap_in(const uint8_t *f, uint16_t n) { npsm_relay_in(f, n); }
static void tap_up(bool up) { npsm_relay_up(up); npsm.wifi = true; }   /* the page is online: "Wi-Fi" is always up */

void smsad_init(bool (*out)(void *ctx, const uint8_t *m, uint16_t n), void *ctx)
{
    bridge_init(&br, hw_read, hw_set, 0, bridge_out, 0);
    chan_init(&ch, &br, out, ctx);
    npsm_init(npsm_out, 0);
    npsm.wifi = true;
    bridge_tap_in = tap_in; bridge_tap_up = tap_up;
    tr = th = 1; stage = nbits = 0; dlines = 0x0F;
    ready = true;
}

static void edge(int rising)
{
    if (stage == 0) {
        if (!rising) {
            cmd[nbits >> 3] = (uint8_t)((cmd[nbits >> 3] << 1) | th);
            if (++nbits == 64) { nnib = npsm_command(cmd, outb, now) * 2; inib = 0; nbits = 0; stage = 1; }
        }
    } else if (stage == 1) {
        if (!rising) { stage = 2; dlines = (uint8_t)(outb[0] >> 4); inib = 1; }
    } else {
        if (inib >= nnib) { if (!rising) { dlines = 0x0F; stage = 0; } return; }
        const uint8_t b = outb[inib >> 1];
        dlines = (inib & 1) ? (b & 15) : (b >> 4);
        inib++;
    }
}

/* Genesis Plus GX's port B handlers (bit 6 TH, bit 5 TR; mask bit set = the console drives it) */
void smsad_write(unsigned char data, unsigned char mask)
{
    const uint8_t ntr = (mask & 0x20) ? ((data >> 5) & 1) : 1;
    th = (mask & 0x40) ? ((data >> 6) & 1) : 1;
    if (ntr != tr) { tr = ntr; if (ready) edge(tr); }
}

unsigned char smsad_read(void)
{
    return (unsigned char)((0x10 | (dlines & 0x0F) | (tr ? 0x20 : 0) | (th ? 0x40 : 0)) & 0x7F);
}

void smsad_frame(uint32_t now_ms)
{
    if (!ready) return;
    now = now_ms;
    chan_tick(&ch, now);
    npsm_frame(now);
    npsm_service();
}

void smsad_room(bool in_room, uint16_t epoch, uint32_t now_ms)
{
    if (!ready) return;
    now = now_ms;
    if (in_room) chan_up(&ch, true, epoch, now);
    else if (ch.up) chan_up(&ch, false, 0, now);
}

void smsad_in(const char *sender, const uint8_t *m, uint16_t n) { if (ready) chan_in(&ch, sender, m, n); }

uint8_t smsad_status(void) { return ready ? npsm_status() : 0; }

#include <stdio.h>
const char *smsad_debug(void)
{
    static char s[200];
    snprintf(s, sizeof s, "state %u armed %d role %u pres %d peer %u/%u here %d cmds %u hellos %u bad %u up %u down %u chan_up %d",
             npsm.state, npsm.armed, npsm.role, npsm.present, npsm.peer_role, npsm.peer_present, npsm.peer_here,
             npsm.commands, npsm.hellos, npsm.bad, npsm.to_relay, npsm.from_relay, ch.up);
    return s;
}
