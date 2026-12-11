/* net.h - a game of pool between two consoles over the link (src/link.h): the lobby and the lockstep
 * (platform independent; the front end is src/main.c and the LINK PLAY screen in src/title.c).
 *
 * The idea: the physics and rules are exact (integer maths, the same ROM on both), so the consoles never
 * send the table, only what the players do. Each seat belongs to one console, which alone plays it (its
 * pads or its CPU). Every action - placing the cue ball, a shot, a push-out decision, a cut-throat group,
 * the next frame - is applied on the console that made it and sent to the other, which applies it too.
 * After each action has settled (for a shot: the balls have stopped) both consoles send a checksum of the
 * game and the table, and neither may make the next action until it has the other's checksum for this
 * one. So both are always at the same action, and a difference shows at once: the host then sends its
 * whole game and table, which the other console takes. How fast each console plays a shot out does not
 * matter; only the order of the actions does.
 *
 * Lobby: HELLO (the build: both must run the same ROM), then the host's SETUP (mode, rules, how many
 * seats each console has), each console's SEATS (its players and whether it is ready), and the host's
 * GO once both are ready. Statistics stay on each console: it records only its own saves.
 * A lost link (no connection for NET_LOST_FRAMES) or a QUIT from the other console ends the game;
 * neither counts (main.c).
 *
 * Watching: while a player lines up a shot, their console sends what they are doing (net_send_aim: the
 * aim, power, spin, cue ball in hand...) now and then, so the other console can show it. These are
 * only pictures: the latest replaces any not yet sent, they go only when nothing else is waiting for the
 * link, and they never touch the game (the shot itself still arrives as an action). */
#ifndef NET_H
#define NET_H

#include "link.h"
#include "modes.h"

#ifdef __SDCC
#define NET_Q 10                     /* messages waiting for the link (Master System: less RAM) */
#else
#define NET_Q 24
#endif
#define NET_LOST_FRAMES 300          /* frames without a connection: the game is over */
#define NET_NAME 8
#define NET_AIM_MAX 12               /* bytes of a watching message (the front end's own format) */

typedef struct {
    char    name[NET_NAME];          /* a save's name, or blank: P1.. / CPU.. (main.c set_names) */
    uint8_t cpu, level;              /* a computer player, and its level 0-3 (CPU_LEVELS) */
    uint8_t cue;                     /* the reward cue its save uses (items.h id, 0 the game's own): the other
                                        console shows it if its cartridge has that item too */
    uint8_t save;                    /* this console's save in the seat, 0xFF none (never sent) */
} net_seat_t;

enum { NA_PLACE = 1, NA_SHOT, NA_DECIDE, NA_CHOOSE, NA_NEXT, NA_MINI };   /* NA_MINI: the mini games (src/mini_md.inc) */
typedef struct {
    uint8_t kind;
    int8_t  called, call_pocket;     /* NA_SHOT: the called ball, the called pocket (-1: none) */
    uint8_t flag;                    /* NA_SHOT push-out, NA_DECIDE play on, NA_CHOOSE the group */
    int32_t a, b, c, d, e;           /* NA_PLACE x y; NA_SHOT dx dy power side top */
} net_act_t;

enum { NS_OFF, NS_LINKING, NS_LOBBY, NS_PLAY };

typedef struct {
    link_t  *l;
    bool     host;
    uint32_t build;
    uint8_t  st;
    bool     hello_sent, hello_ok, build_bad;
    uint16_t down;                   /* frames without a connection */

    /* lobby (the host's choices; the joiner sees them) */
    game_config_t cfg;
    uint8_t  n, h;                   /* seats in the game; the host's seats (0..h-1, the joiner's h..n-1) */
    uint8_t  setup_ver;              /* the host's choices, numbered: a joiner's READY is for one version */
    net_seat_t seat[GM_MAX_PLAYERS];
    bool     ready_me, ready_peer, go;
    uint8_t  peer_ver;               /* host: the setup version the joiner's seats are for */
    bool     setup_seen;             /* joiner: a SETUP has arrived */

    /* play */
    uint16_t ev;                     /* actions applied */
    bool     settled;                /* the last action has settled (and its CHECK is sent) */
    uint32_t my_hash;
    bool     peer_has; uint16_t peer_ev; uint32_t peer_hash;
    bool     pend_has; uint16_t pend_ev; net_act_t pend;   /* the other console's next action */
    bool     peer_paused, peer_quit, lost;
    bool     peer_quit_done;          /* the other console left after the game had finished there */
    uint32_t desyncs;
    uint16_t checked_ev;             /* the action whose checksums were compared last (0xFFFF none) */
    bool     want_state;             /* host: the front end should pack its state and send it */
    bool     resync_wait;            /* joiner: the host's state is on its way */
    bool     state_ready;            /* joiner: all of it is in the stage buffer */
    uint8_t *stage; uint16_t state_size;   /* the front end's buffer for a packed game+table */
    uint16_t stage_got;

    /* watching (net_send_aim / net_aim) */
    uint8_t  aim_out[NET_AIM_MAX], aim_out_n; bool aim_out_has;
    uint8_t  aim_in[NET_AIM_MAX], aim_in_n; bool aim_in_new;

    /* messages waiting for the link (one goes at a time) */
    uint8_t  q[NET_Q][LINK_MAX];
    uint8_t  qlen[24], qh, qn;
} net_t;

void net_init(net_t *t, link_t *l, uint32_t build, uint8_t *stage, uint16_t state_size) BANKED;
void net_open(net_t *t, bool host) BANKED;        /* starts the link, as HOST or JOIN */
void net_close(net_t *t) BANKED;
void net_frame(net_t *t) BANKED;                  /* once a video frame: the link's frame, messages in and out */
bool net_connected(const net_t *t) BANKED;        /* linked and the other console runs the same build */

/* lobby: the host sets the game; each console its own seats (local index 0.. of its own seats) */
void net_set_game(net_t *t, const game_config_t *cfg, uint8_t n, uint8_t h) BANKED;
uint8_t net_my_first(const net_t *t) BANKED;      /* this console's first seat */
uint8_t net_my_count(const net_t *t) BANKED;      /* ...and how many */
void net_set_seat(net_t *t, uint8_t seat, const net_seat_t *s) BANKED;
void net_set_ready(net_t *t, bool ready) BANKED;
bool net_peer_ready(const net_t *t) BANKED;
bool net_go(net_t *t) BANKED;                     /* TRUE once, when the game starts (both consoles): the front end
                                              starts the match and settles action 0 (the first rack) */
void net_game_config(const net_t *t, game_config_t *cfg) BANKED;   /* the agreed config, CPU seats marked */

/* play */
bool net_seat_local(const net_t *t, int32_t seat) BANKED;
bool net_can_act(const net_t *t) BANKED;          /* this console may make the next action */
void net_act(net_t *t, const net_act_t *a) BANKED;   /* a local action, just applied: send it */
bool net_remote(net_t *t, net_act_t *a) BANKED;   /* the other console's next action, to apply now */
void net_settle(net_t *t, uint32_t hash) BANKED;  /* the last action has settled: this is the state's checksum */
void net_send_pause(net_t *t, bool paused) BANKED;

/* watching: the player at the table's current aim, as the front end packs it (at most NET_AIM_MAX
 * bytes; sent when the link is otherwise idle, replacing any not yet sent), and the other console's
 * latest for the action now being played (returns its length once per new message, else 0) */
void net_send_aim(net_t *t, const uint8_t *p, uint8_t n) BANKED;
uint8_t net_aim(net_t *t, uint8_t *p) BANKED;
bool net_agreed(const net_t *t) BANKED;     /* both have played out the last action and their checksums match */
void net_send_quit(net_t *t) BANKED;
void net_send_quit_done(net_t *t) BANKED;   /* quit after the game finished: the other may still be playing out the end */

/* a resync: the host, when net_need_state, packs its game+table into t->stage and calls net_send_state;
 * the joiner, when net_state_ready, unpacks t->stage and calls net_state_taken with the new checksum */
bool net_need_state(net_t *t) BANKED;
void net_send_state(net_t *t) BANKED;
bool net_state_ready(const net_t *t) BANKED;
void net_state_taken(net_t *t, uint32_t hash) BANKED;

uint32_t net_hash(const game_t *g, const table_t *tb, uint8_t breaker) BANKED;

#endif
