/* smsnet.c - the emulator's virtual Neo-Pool-MD adapter in port 2, for Neo-Pool SMS's online play (tests).
 * It follows the lines as adapter/radio/msmc_link.pio does and answers with the adapter's own code
 * (adapter/npsm.c). Two emulators talk through a pair of Unix datagram sockets, which stand in for the
 * adapters' room on the message server: the frames are the ones the adapters send there ('S', 'D', 'P'). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <fcntl.h>
#include "../adapter/npsm.h"

int smsnet_on;
static int sock = -1;
static struct sockaddr_un peer;
static uint32_t now_ms;
static uint8_t tr = 1, th = 1;                 /* the console's lines (1 = high) */
static int stage;                              /* 0 command bits, 1 waiting for the turnaround, 2 streaming */
static int nbits; static uint8_t cmd[8];
static uint8_t outb[64]; static int nnib, inib;
static uint8_t dlines = 0x0F;
static int frames_since_peer = 1000;

static bool relay_send(void *ctx, const uint8_t *f, uint16_t n)
{
    (void)ctx;
    sendto(sock, f, n, 0, (struct sockaddr *)&peer, sizeof peer);
    return true;
}

void smsnet_init(const char *path, int host)
{
    char me[108], other[108];
    snprintf(me, sizeof me, "%s.%s", path, host ? "a" : "b");
    snprintf(other, sizeof other, "%s.%s", path, host ? "b" : "a");
    unlink(me);
    sock = socket(AF_UNIX, SOCK_DGRAM, 0);
    struct sockaddr_un a; memset(&a, 0, sizeof a); a.sun_family = AF_UNIX; strcpy(a.sun_path, me);
    bind(sock, (struct sockaddr *)&a, sizeof a);
    fcntl(sock, F_SETFL, O_NONBLOCK);
    memset(&peer, 0, sizeof peer); peer.sun_family = AF_UNIX; strcpy(peer.sun_path, other);
    npsm_init(relay_send, 0);
    npsm_relay_up(true);
    npsm.wifi = 1;
    smsnet_on = 1;
}

static void edge(int rising)
{
    if (stage == 0) {
        if (!rising) {                           /* the adapter samples TH on TR's falling edge */
            cmd[nbits >> 3] = (uint8_t)((cmd[nbits >> 3] << 1) | th);
            if (++nbits == 64) {
                const uint16_t n = npsm_command(cmd, outb, now_ms);
                nnib = n * 2; inib = 0; nbits = 0; stage = 1;
            }
        }
    } else if (stage == 1) {
        if (!rising) { stage = 2; dlines = (uint8_t)(outb[0] >> 4); inib = 1; }
    } else {
        if (inib >= nnib) {                      /* the end strobe: let go */
            if (!rising) { dlines = 0x0F; stage = 0; }
            return;
        }
        const uint8_t b = outb[inib >> 1];
        dlines = (inib & 1) ? (b & 15) : (b >> 4);
        inib++;
    }
}

void smsnet_write(unsigned char data, unsigned char mask)
{
    const uint8_t ntr = (mask & 0x20) ? ((data >> 5) & 1) : 1;
    const uint8_t nth = (mask & 0x40) ? ((data >> 6) & 1) : 1;
    th = nth;
    if (ntr != tr) { tr = ntr; edge(tr); }
}

unsigned char smsnet_read(void)
{
    return (unsigned char)(0x70 | (dlines & 0x0F) | (tr ? 0x20 : 0) | (th ? 0x40 : 0)) & 0x7F;
}

static uint32_t my_frame, peer_frame;
static int peer_gone;

static void take(const uint8_t *f, ssize_t n)
{
    if (f[0] == 'T') { if (n >= 5) peer_frame = (uint32_t)f[1] | f[2] << 8 | f[3] << 16 | (uint32_t)f[4] << 24; if (peer_frame == 0xFFFFFFFFu) peer_gone = 1; return; }
    if (frames_since_peer > 60 && f[0] != 'P') { uint8_t p = 'P'; npsm_relay_in(&p, 1); }
    frames_since_peer = 0;
    if (f[0] != 'P') npsm_relay_in(f, (uint16_t)n);
    else if (!npsm.peer_here) npsm_relay_in(f, 1);
}

void smsnet_bye(void) { uint8_t t[5] = { 'T', 0xFF, 0xFF, 0xFF, 0xFF }; sendto(sock, t, 5, 0, (struct sockaddr *)&peer, sizeof peer); }

void smsnet_frame(void)
{
    now_ms += 17;
    uint8_t f[256];
    ssize_t n;
    /* the two emulators keep in step frame by frame (the real consoles run at the same speed) */
    my_frame++;
    { uint8_t t[5] = { 'T', (uint8_t)my_frame, (uint8_t)(my_frame >> 8), (uint8_t)(my_frame >> 16), (uint8_t)(my_frame >> 24) };
      sendto(sock, t, 5, 0, (struct sockaddr *)&peer, sizeof peer); }
    for (int spins = 0; !peer_gone && peer_frame < my_frame && spins < 2000000; spins++) {
        if ((n = recv(sock, f, sizeof f, 0)) > 0) take(f, n); else usleep(50);
    }
    while ((n = recv(sock, f, sizeof f, 0)) > 0) {
        if (f[0] == 'T') { take(f, n); continue; }
        take(f, n);
    }
    if (++frames_since_peer > 120 && npsm.peer_here) { uint8_t g = 'G'; npsm_relay_in(&g, 1); }
    if ((now_ms / 17) % 30 == 0) { uint8_t p = 'P'; relay_send(0, &p, 1); }      /* "I'm in the room" */
    static uint8_t last_state = 0xFF, last_armed = 2;
    npsm_frame(now_ms);
    npsm_service();
    if (npsm.state != last_state || npsm.armed != last_armed) {
        fprintf(stderr, "frame %u: state %u armed %u role %u present %u peer %u/%u up %u down %u cmds %u hellos %u bad %u\n",
                my_frame, npsm.state, npsm.armed, npsm.role, npsm.present, npsm.peer_role, npsm.peer_present,
                npsm.to_relay, npsm.from_relay, npsm.commands, npsm.hellos, npsm.bad);
        last_state = npsm.state; last_armed = npsm.armed;
    }
    if (my_frame % 300 == 0) fprintf(stderr, "frame %u: up %u down %u cmds %u bad %u repeats %u resends %u\n", my_frame, npsm.to_relay, npsm.from_relay, npsm.commands, npsm.bad, npsm.repeats, npsm.resends);
}
