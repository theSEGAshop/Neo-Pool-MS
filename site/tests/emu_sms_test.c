/* emu_sms_test.c - two browser emulators (built natively) playing Neo-Pool SMS online through their virtual
 * adapters and the room's messages, the way the page carries them (here a pair of Unix sockets stands in for the
 * message server). Each process is one browser:
 *   emu_sms_test ROM FRAMES SCRIPT OUT.ppm SOCK host|join
 * SCRIPT: "F frame pad" lines (page bits). Prints the adapter's state now and then. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <fcntl.h>
int emu_load(const uint8_t *rom, int size, int rate);
int emu_frame(int pad, uint32_t now_ms);
const uint8_t *emu_video(void); int emu_width(void); int emu_height(void);
void emu_room(int in_room, int epoch, uint32_t now_ms);
void emu_in(const char *sender, const uint8_t *m, int n);
int emu_link_status(void); const char *emu_link_debug(void);
void emu_set_out(int (*fn)(const uint8_t *, int));
static int sock; static struct sockaddr_un peer;
static int out(const uint8_t *m, int n) { uint8_t b[600]; b[0] = 'M'; memcpy(b + 1, m, n); sendto(sock, b, n + 1, 0, (struct sockaddr *)&peer, sizeof peer); return 1; }
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *rom = malloc(n); fread(rom, 1, n, f); fclose(f);
    int frames = atoi(argv[2]); int host = !strcmp(argv[6], "host");
    char me[108], other[108]; snprintf(me, sizeof me, "%s.%s", argv[5], host ? "a" : "b"); snprintf(other, sizeof other, "%s.%s", argv[5], host ? "b" : "a");
    unlink(me); sock = socket(AF_UNIX, SOCK_DGRAM, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX }; strcpy(a.sun_path, me); bind(sock, (struct sockaddr *)&a, sizeof a);
    fcntl(sock, F_SETFL, O_NONBLOCK); peer.sun_family = AF_UNIX; strcpy(peer.sun_path, other);
    static int sf[512], sv[512]; int sn = 0; FILE *s = fopen(argv[3], "r"); char line[100];
    while (s && fgets(line, sizeof line, s)) { int fr; unsigned v; if (sscanf(line, "F %d %x", &fr, &v) == 2) { sf[sn] = fr; sv[sn++] = v; } }
    if (!emu_load(rom, (int)n, 44100)) { printf("load failed\n"); return 1; }
    emu_set_out(out);
    const char *them = host ? "bbbbbbbb" : "aaaaaaaa";
    int pad = 0, si = 0; uint32_t peer_frame = 0;
    for (int fr = 1; fr <= frames; fr++) {
        uint32_t now = (uint32_t)fr * 17;
        if (fr == 30) emu_room(1, host ? 111 : 222, now);
        while (si < sn && sf[si] <= fr) pad = sv[si++];
        /* lockstep with the other process */
        uint8_t t[5] = { 'T', fr, fr >> 8, fr >> 16, fr >> 24 }; sendto(sock, t, 5, 0, (struct sockaddr *)&peer, sizeof peer);
        uint8_t b[700]; ssize_t r;
        for (int k = 0; k < 4000000 && peer_frame < (uint32_t)fr; k++) {
            if ((r = recv(sock, b, sizeof b, 0)) > 0) { if (b[0] == 'T') peer_frame = b[1] | b[2] << 8 | b[3] << 16 | (uint32_t)b[4] << 24; else emu_in(them, b + 1, (int)r - 1); }
            else usleep(20);
        }
        while ((r = recv(sock, b, sizeof b, 0)) > 0) { if (b[0] == 'T') peer_frame = b[1] | b[2] << 8 | b[3] << 16 | (uint32_t)b[4] << 24; else emu_in(them, b + 1, (int)r - 1); }
        emu_frame(pad, now);
        if (fr % 500 == 0) printf("%s frame %d status %d: %s\n", host ? "host" : "join", fr, emu_link_status(), emu_link_debug());
    }
    uint8_t t[5] = { 'T', 0xFF, 0xFF, 0xFF, 0xFF }; sendto(sock, t, 5, 0, (struct sockaddr *)&peer, sizeof peer);
    const uint8_t *v = emu_video(); int w = emu_width(), h = emu_height();
    FILE *o = fopen(argv[4], "wb"); fprintf(o, "P6 %d %d 255\n", w, h);
    for (int i = 0; i < w * h; i++) { fputc(v[i * 4], o); fputc(v[i * 4 + 1], o); fputc(v[i * 4 + 2], o); }
    fclose(o); return 0;
}
