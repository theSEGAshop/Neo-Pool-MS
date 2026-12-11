/* net_sms.c - the game's link (src/link.h's functions) over the Neo-Pool-MD adapter on a Master System (bank 0).
 * TSS Studios. The Mega Drive's link.c drives the cable's four data lines; a Master System can't, so here the
 * same functions run the adapter's NPSM transactions instead (adapter/npsm_proto.h, smslink.s), and net.c - the
 * lobby and the lockstep, unchanged from the Mega Drive game - runs on top.
 *
 * Packets go up as [length][payload] in a byte stream, 4 bytes a transaction, kept in step by the U bit; they
 * come down the same way, up to 24 bytes a transaction, kept in step by the D bit. "Connected" is the
 * adapter's word for it: both consoles are on their online screens, one HOST and one JOIN, and the adapters
 * are in the same room. */
#include <stdint.h>
#include <stdbool.h>
#include "link.h"
#include "../adapter/npsm_proto.h"

uint8_t sl_xfer(const uint8_t *cmd, uint8_t *ans);
void sl_release(void);

#define UPQ 160
static uint8_t upq[UPQ]; static uint8_t up_w, up_r, up_used;     /* bytes waiting to go up */
static uint8_t chunk[NPSM_UP_MAX], chunk_n, ubit;                 /* the bytes in flight, and their U */
static uint8_t last_d;                                             /* the D bit of the last chunk taken */
#define RXQ 4
static uint8_t rxp[RXQ][LINK_MAX], rxl[RXQ], rx_h, rx_n;          /* whole packets in */
static uint8_t cur[LINK_MAX], cur_need, cur_got;                   /* the one coming in */
static bool hello_ok, started, host;
static uint8_t status, fails, wifi, quiet;
static uint8_t ans[NPSM_ANSWER_MAX + 4];
uint16_t sl_good, sl_bad;                                          /* (statistics, for the online screen) */

static void streams_reset(void)
{
    up_w = up_r = up_used = 0; chunk_n = 0; ubit = 0; last_d = 1;
    rx_h = rx_n = 0; cur_need = cur_got = 0;
}

void link_init(link_t *l, uint8_t (*rd)(void *), void (*set)(void *, uint8_t), void *ctx)
{
    (void)rd; (void)set; (void)ctx;
    l->state = LK_OFF;
    streams_reset(); hello_ok = false; started = false; status = 0;
}

void link_start(link_t *l, bool h) { host = h; started = true; hello_ok = false; status = 0; fails = 0; streams_reset(); l->state = LK_BEACON; }
void link_stop(link_t *l) { started = false; hello_ok = false; status = 0; l->state = LK_OFF; sl_release(); }
bool link_connected(const link_t *l) { (void)l; return hello_ok && status == NPSM_ST_LINKED; }
uint8_t link_adapter_state(void) { return hello_ok ? (uint8_t)(status | (wifi ? 4 : 0)) : 0xFF; }   /* 0xFF: no adapter */

bool link_can_send(const link_t *l) { (void)l; return UPQ - up_used >= LINK_MAX + 1; }

bool link_send(link_t *l, const uint8_t *p, uint8_t n)
{
    (void)l;
    if (!n || n > LINK_MAX || UPQ - up_used < n + 1) return false;
    upq[up_w] = n; if (++up_w == UPQ) up_w = 0;
    for (uint8_t i = 0; i < n; i++) { upq[up_w] = p[i]; if (++up_w == UPQ) up_w = 0; }
    up_used = (uint8_t)(up_used + n + 1);
    return true;
}

int32_t link_recv(link_t *l, uint8_t *p)
{
    (void)l;
    if (!rx_n) return -1;
    const uint8_t n = rxl[rx_h];
    for (uint8_t i = 0; i < n; i++) p[i] = rxp[rx_h][i];
    rx_h = (uint8_t)((rx_h + 1) % RXQ); rx_n--;
    return n;
}

static void take_byte(uint8_t b)
{
    if (!cur_need) { if (b && b <= LINK_MAX) { cur_need = b; cur_got = 0; } return; }
    cur[cur_got++] = b;
    if (cur_got == cur_need) {
        const uint8_t i = (uint8_t)((rx_h + rx_n) % RXQ);
        for (uint8_t k = 0; k < cur_need; k++) rxp[i][k] = cur[k];
        rxl[i] = cur_need; rx_n++;
        cur_need = 0;
    }
}

/* one transaction; false if it failed */
static bool xfer(void)
{
    uint8_t cmd[8];
    if (!hello_ok) {
        cmd[0] = 'N'; cmd[1] = 'P'; cmd[2] = 'S'; cmd[3] = 'M'; cmd[4] = NPSM_VERSION; cmd[5] = 0; cmd[6] = 0; cmd[7] = 0;
    } else {
        if (!chunk_n) {
            while (chunk_n < NPSM_UP_MAX && up_used) { chunk[chunk_n++] = upq[up_r]; if (++up_r == UPQ) up_r = 0; up_used--; }
        }
        cmd[0] = NPSM_CMD_FRAME;
        cmd[1] = (uint8_t)((host ? NPSM_R_HOST : NPSM_R_JOIN) | (started ? NPSM_R_PRESENT : 0) | (last_d ? NPSM_R_ACK : 0) | (ubit ? NPSM_R_U : 0));
        cmd[2] = chunk_n;
        for (uint8_t i = 0; i < 4; i++) cmd[3 + i] = i < chunk_n ? chunk[i] : 0;
        cmd[7] = (uint8_t)(npsm_sum(cmd, 7) ^ 0x5A);
    }
    const uint8_t got = sl_xfer(cmd, ans);
    if (got < NPSM_HDR || ans[0] != NPSM_MAGIC || (uint8_t)(npsm_sum(ans, 3) ^ 0x5A) != ans[3]) { sl_bad++; return false; }
    sl_good++;
    const uint8_t st = ans[1], n = ans[2];
    if (!hello_ok) {                                  /* the adapter answered our HELLO: start afresh */
        hello_ok = true; streams_reset();
        status = st & 3; wifi = (st & NPSM_S_WIFI) != 0;
        return true;
    }
    const uint8_t was = status;
    status = st & 3; wifi = (st & NPSM_S_WIFI) != 0;
    if (status != NPSM_ST_LINKED && was == NPSM_ST_LINKED) { up_w = up_r = up_used = 0; chunk_n = 0; rx_n = 0; cur_need = 0; }
    /* our chunk taken? */
    if (chunk_n && ((st & NPSM_S_UPACK) ? 1 : 0) == ubit) { chunk_n = 0; ubit ^= 1; }
    /* theirs: new, whole, and room for it (else not acknowledged: it comes again) */
    const uint8_t d = (st & NPSM_S_D) ? 1 : 0;
    if (n && got >= (uint8_t)(NPSM_HDR + n + 1) && d != last_d && rx_n < RXQ - 1 &&
        (uint8_t)(npsm_sum(ans + NPSM_HDR, n) ^ 0xA5) == ans[NPSM_HDR + n]) {
        for (uint8_t i = 0; i < n; i++) take_byte(ans[NPSM_HDR + i]);
        last_d = d;
    }
    return true;
}

/* once a frame: a transaction, and up to two more while there is something to move */
void link_frame(link_t *l)
{
    (void)l;
    if (!started) return;
    if (quiet) { quiet--; return; }
    for (uint8_t k = 0; k < 3; k++) {
        if (!xfer()) {
            /* TR stays high for the next two frames (over 20 ms): the adapter takes that as "start of a command"
               and puts its state machine back in step (as the Master System Media Centre does) */
            quiet = 2;
            if (++fails >= 20) { hello_ok = false; fails = 0; }    /* the adapter went away: HELLO again */
            return;
        }
        fails = 0;
        if (!hello_ok || (!chunk_n && !up_used && ans[2] < NPSM_DOWN_MAX)) return;
    }
}

void link_service(link_t *l, uint16_t polls) { (void)l; (void)polls; }
uint8_t link_crc8(const uint8_t *p, uint8_t n) { (void)p; (void)n; return 0; }
