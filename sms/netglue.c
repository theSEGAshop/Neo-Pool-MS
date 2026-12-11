/* netglue.c - Neo-Pool SMS online: the PLAY ONLINE screen and the game screen's way to the lockstep (net.c)
 * (a code bank). TSS Studios.
 *
 * Online games go through the Neo-Pool-MD Wi-Fi adapter in port 2 (adapter/npsm.c on the adapter; the lines and
 * the transactions: adapter/npsm_proto.h; this console's side: smslink.s and net_sms.c). Both consoles open
 * PLAY ONLINE, one as HOST (who sets the game) and one as JOIN; their adapters, paired in the same room on the
 * link page, put them in touch. From there it is the Mega Drive game's own lobby and lockstep (net.c). */
#include "common.h"
#include "sound.h"
#include "gfx.h"
#include "netglue.h"
#include "../adapter/npsm_proto.h"

static net_t snet;
static link_t slink;
static uint8_t stage[sizeof(game_t) + sizeof(table_t) + 1];
static uint32_t build_id;
extern uint16_t sl_good, sl_bad;
uint8_t link_adapter_state(void);
void sl_release(void);

/* the game screen's state, for a resync (play.c sets these) */
game_t *ng_game; table_t *ng_table; uint8_t *ng_breaker;

static uint32_t rom_build(void)
{
    /* the same ROM on both consoles: a sum of bank 0 (the engine's maths, the link) and the version */
    const uint8_t *p = (const uint8_t *)0x0000;
    uint16_t a = 1, b = 0;
    for (uint16_t i = 0; i < 0x4000; i++) { a += p[i]; b += a; }
    return ((uint32_t)b << 16 | a) ^ 0x4E50534DUL;   /* "NPSM" */
}

/* ------------------------------------------------------------------ for the game screen */
void ng_frame(void) __banked
{
    net_frame(&snet);
    if (net_need_state(&snet) && ng_game) {
        uint8_t *s = snet.stage;
        const uint8_t *g = (const uint8_t *)ng_game, *t = (const uint8_t *)ng_table;
        for (uint16_t i = 0; i < sizeof(game_t); i++) *s++ = g[i];
        for (uint16_t i = 0; i < sizeof(table_t); i++) *s++ = t[i];
        *s = *ng_breaker;
        net_send_state(&snet);
    }
    if (net_state_ready(&snet) && ng_game) {
        const uint8_t *s = snet.stage;
        uint8_t *g = (uint8_t *)ng_game, *t = (uint8_t *)ng_table;
        for (uint16_t i = 0; i < sizeof(game_t); i++) g[i] = *s++;
        for (uint16_t i = 0; i < sizeof(table_t); i++) t[i] = *s++;
        *ng_breaker = *s;
        net_state_taken(&snet, net_hash(ng_game, ng_table, *ng_breaker));
    }
}
bool ng_can_act(void) __banked { return net_can_act(&snet); }
bool ng_remote(net_act_t *a) __banked { return net_remote(&snet, a); }
void ng_send(uint8_t kind, int8_t called, int8_t callp, uint8_t flag, fx a, fx b, fx c, fx d, fx e) __banked
{
    net_act_t m;
    m.kind = kind; m.called = called; m.call_pocket = callp; m.flag = flag;
    m.a = a; m.b = b; m.c = c; m.d = d; m.e = e;
    net_act(&snet, &m);
}
void ng_settle(uint32_t hash) __banked { net_settle(&snet, hash); }
bool ng_seat_local(uint8_t seat) __banked { return net_seat_local(&snet, seat); }
bool ng_lost(void) __banked { return snet.lost || snet.peer_quit; }
void ng_quit(void) __banked { net_send_quit(&snet); for (uint8_t k = 0; k < 30; k++) { wait_frame(); net_frame(&snet); } }
bool ng_host(void) __banked { return snet.host; }
void ng_debug(char *b) __banked
{
    /* ev settled peer_has peer_ev can_act link */
    b[0] = ' '; b[1] = (char)('0' + (snet.ev % 10)); b[2] = snet.settled ? '1' : '0'; b[3] = snet.peer_has ? '1' : '0';
    b[4] = (char)('0' + (snet.peer_ev % 10)); b[5] = net_can_act(&snet) ? '1' : '0'; b[6] = (char)('0' + (link_adapter_state() & 7));
    b[7] = snet.pend_has ? '1' : '0'; b[8] = snet.lost ? '1' : '0'; b[9] = (char)('0' + snet.st);
    static const char hx[] = "0123456789ABCDEF";
    for (uint8_t i = 0; i < 4; i++) { b[10 + i] = hx[(snet.my_hash >> (12 - 4 * i)) & 15]; b[15 + i] = hx[(snet.peer_hash >> (12 - 4 * i)) & 15]; }
    b[14] = ' '; b[19] = (char)('0' + (snet.desyncs % 10)); b[20] = (char)('0' + snet.resync_wait); b[21] = 0;
}
void ng_close(void) __banked { net_close(&snet); sl_release(); online = false; ng_game = 0; }
void ng_seat_name(uint8_t seat, char *b) __banked
{
    uint8_t n = 0;
    while (n < NET_NAME && snet.seat[seat].name[n] && snet.seat[seat].name[n] != ' ') { b[n] = snet.seat[seat].name[n]; n++; }
    b[n] = 0;
    if (!n) { if (snet.seat[seat].cpu) str_cpy(b, "CPU"); else { b[0] = 'P'; b[1] = (char)('1' + seat); b[2] = 0; } }
    if (n > 5) b[5] = 0;
}

/* ------------------------------------------------------------------ the PLAY ONLINE screen */
/* A switch, not a pointer table: the table's pointers came out wrong in this bank on SDCC 4.2. */
static const char *mode_txt(uint8_t i)
{
    switch (i) { case 1: return "9-BALL"; case 2: return "3-BALL"; case 3: return "CUT-THROAT"; case 4: return "KILLER"; default: return "ENGLISH 8-BALL"; }
}
static const uint8_t mode_id[5] = { GM_ENGLISH, GM_NINE, GM_THREEBALL, GM_CUTTHROAT, GM_KILLER };

static void adapter_line(void)
{
    const uint8_t a = link_adapter_state();
    const char *s;
    if (a == 0xFF) s = "NO ADAPTER ANSWERING IN PORT 2";
    else switch (a & 3) {
        case NPSM_ST_NONET:  s = (a & 4) ? "WI-FI OK: PAIR ON THE MS PAGE" : "ADAPTER: NO WI-FI YET"; break;
        case NPSM_ST_ALONE:  s = "WAITING FOR THE OTHER ADAPTER"; break;
        case NPSM_ST_PEER:   s = "OTHER ADAPTER FOUND: HOST+JOIN?"; break;
        default:             s = "LINKED TO THE OTHER CONSOLE"; break;
    }
    txt_clear(0, 17, 32);
    txt_center(17, s, (a & 3) == NPSM_ST_LINKED && a != 0xFF);
}

static uint8_t o_mode, o_lives = 3;

static void set_game(void)
{
    game_config_t c;
    game_config_default(&c, mode_id[o_mode]);
    c.push_out = 0;
    if (mode_id[o_mode] == GM_KILLER) c.target = o_lives;
    /* seats: the host's first. Cut-throat needs three: the host's second seat is its CPU */
    const uint8_t n = mode_id[o_mode] == GM_CUTTHROAT ? 3 : 2, h = n == 3 ? 2 : 1;
    c.players = n;
    net_set_game(&snet, &c, n, h);
}

static void set_my_seats(void)
{
    const uint8_t first = net_my_first(&snet), cnt = net_my_count(&snet);
    for (uint8_t k = 0; k < cnt; k++) {
        net_seat_t s;
        for (uint8_t i = 0; i < NET_NAME; i++) s.name[i] = 0;
        s.cpu = k > 0; s.level = 1; s.cue = 0; s.save = 0xFF;
        if (!s.cpu) { s.name[0] = snet.host ? 'H' : 'J'; s.name[1] = 'O'; s.name[2] = snet.host ? 'S' : 'I'; s.name[3] = snet.host ? 'T' : 'N'; }
        net_set_seat(&snet, (uint8_t)(first + k), &s);
    }
}

uint8_t screen_online(void) __banked
{
    SMS_displayOff();
    screen_carpet();
    txt_center(2, "PLAY ONLINE", true);
    txt_center(4, "THROUGH THE NEO-POOL ADAPTER", false);
    txt_center(5, "IN CONTROL PORT 2", false);
    txt_center(21, "1: CHOOSE   2: BACK", false);
    sprites_clear();
    SMS_displayOn();
    if (!build_id) build_id = rom_build();

    /* HOST or JOIN */
    uint8_t sel = 0;
    for (;;) {
        txt(9, 9, sel == 0 ? "> HOST A GAME" : "  HOST A GAME", sel == 0);
        txt(9, 11, sel == 1 ? "> JOIN A GAME" : "  JOIN A GAME", sel == 1);
        wait_frame();
        if (pad_pressed & (K_UP | K_DOWN)) { sel ^= 1; snd_sfx(SFX_MOVE, 6); }
        if (pad_pressed & K_2) return 0;
        if (pad_pressed & K_1) break;
    }
    snd_sfx(SFX_SELECT, 10);
    online = true;
    net_init(&snet, &slink, build_id, stage, (uint16_t)sizeof stage);
    net_open(&snet, sel == 0);
    txt_clear(0, 9, 32); txt_clear(0, 11, 32);
    if (snet.host) set_game();
    uint8_t row = 0; bool seats_done = false, ready = false; uint16_t drawn = 0xFFFF;
    for (;;) {
        wait_frame();
        net_frame(&snet);
        if ((frames & 15) == 0) adapter_line();
        if (pad_pressed & K_2) {
            if (ready) { ready = false; net_set_ready(&snet, false); snd_sfx(SFX_MOVE, 6); }
            else { net_close(&snet); sl_release(); online = false; return 0; }
        }
        if (!net_connected(&snet)) {
            seats_done = false; drawn = 0xFFFF;
            if (snet.build_bad) { txt_clear(0, 13, 32); txt_center(13, "THE OTHER CONSOLE HAS ANOTHER ROM", false); }
            else { txt_clear(0, 13, 32); txt_center(13, snet.host ? "YOU HOST: THE OTHER PLAYER JOINS" : "YOU JOIN: THE OTHER PLAYER HOSTS", false); }
            continue;
        }
        if (!seats_done) { set_my_seats(); seats_done = true; }
        /* the game: the host chooses, the joiner sees it */
        const uint8_t m = snet.cfg.mode;
        uint8_t mi = 0; for (uint8_t k = 0; k < 5; k++) if (mode_id[k] == m) mi = k;
        /* redraw only when something changed: rewriting every frame lost characters on the way to the VDP */
        const uint16_t sig = (uint16_t)(mi | (row << 3) | (ready << 4) | (net_peer_ready(&snet) << 5) | ((uint16_t)snet.cfg.target << 8));
        if (sig != drawn) {
        drawn = sig;
        txt_clear(0, 9, 32); txt(4, 9, "GAME", row == 0 && snet.host); txt(13, 9, mode_txt(mi), row == 0 && snet.host);
        txt_clear(0, 11, 32);
        if (m == GM_KILLER) { char b[4]; u16_to_str(snet.cfg.target, b); txt(4, 11, "LIVES", row == 1 && snet.host); txt(13, 11, b, row == 1 && snet.host); }
        txt_clear(0, 13, 32);
        txt_center(13, ready ? (net_peer_ready(&snet) ? "STARTING..." : "READY: WAITING FOR THEM") :
                              (net_peer_ready(&snet) ? "THEY'RE READY: PRESS 1" : "PRESS 1 WHEN READY"), ready);
        }
        if (snet.host && !ready) {
            if (pad_pressed & (K_UP | K_DOWN)) { row = (uint8_t)(m == GM_KILLER ? row ^ 1 : 0); }
            int8_t d = (pad_pressed & K_LEFT) ? -1 : (pad_pressed & K_RIGHT) ? 1 : 0;
            if (d) {
                if (row == 0) o_mode = (uint8_t)((o_mode + 5 + d) % 5);
                else { o_lives = (uint8_t)(o_lives + d); if (o_lives < 1) o_lives = 5; if (o_lives > 5) o_lives = 1; }
                set_game(); seats_done = false; snd_sfx(SFX_MOVE, 6);
            }
        }
        if ((pad_pressed & K_1) && !ready) { ready = true; net_set_ready(&snet, true); snd_sfx(SFX_SELECT, 10); }
        if (net_go(&snet)) {
            net_game_config(&snet, &setup);
            setup_humans = 1;
            return 1;
        }
    }
}
