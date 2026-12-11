/* net.c - a game between two consoles over the link: lobby and lockstep (see net.h). */
#include "net.h"

enum { T_HELLO = 1, T_SETUP, T_SEATS, T_GO, T_ACT, T_CHECK, T_PAUSE, T_QUIT, T_STATE, T_AIM };
#define PROTO 2
#define CHUNK (LINK_MAX - 6)

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void copy(void *d, const void *s, uint16_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; }
static void zero(void *d, uint16_t n) { uint8_t *a = d; while (n--) *a++ = 0; }

/* ---- the outgoing queue: a SETUP or SEATS not yet sent is replaced by a newer one ---- */
static void enqueue(net_t *t, const uint8_t *m, uint8_t n)
{
    if (m[0] == T_SETUP || m[0] == T_SEATS)
        for (uint8_t k = 0; k < t->qn; k++) {
            const uint8_t i = (uint8_t)((t->qh + k) % NET_Q);
            if (t->q[i][0] == m[0]) { copy(t->q[i], m, n); t->qlen[i] = n; return; }
        }
    if (t->qn >= NET_Q) return;                           /* full: only a stalled link fills it */
    const uint8_t i = (uint8_t)((t->qh + t->qn) % NET_Q);
    copy(t->q[i], m, n); t->qlen[i] = n; t->qn++;
}

static void pump(net_t *t)
{
    if (t->qn && link_can_send(t->l) && link_send(t->l, t->q[t->qh], t->qlen[t->qh])) {
        t->qh = (uint8_t)((t->qh + 1) % NET_Q); t->qn--;
    } else if (!t->qn && t->aim_out_has && t->st == NS_PLAY && link_can_send(t->l)) {
        uint8_t m[3 + NET_AIM_MAX];                    /* watching: only when nothing else waits */
        m[0] = T_AIM; put16(&m[1], t->ev);
        copy(&m[3], t->aim_out, t->aim_out_n);
        if (link_send(t->l, m, (uint8_t)(3 + t->aim_out_n))) t->aim_out_has = false;
    }
}

/* ---- the checksum: everything the rules and the physics carry from one action to the next ---- */
static uint32_t h_add(uint32_t h, uint32_t v)
{
    for (int32_t i = 0; i < 4; i++) { h ^= (uint8_t)(v >> (i * 8)); h *= 16777619u; }
    return h;
}

uint32_t net_hash(const game_t *g, const table_t *tb, uint8_t breaker) BANKED
{
    uint32_t h = 2166136261u;
    for (int32_t i = 0; i < NUM_BALLS; i++) {
        const ball_t *b = &tb->balls[i];
        h = h_add(h, (uint32_t)b->x); h = h_add(h, (uint32_t)b->y);
        h = h_add(h, (uint32_t)b->vx); h = h_add(h, (uint32_t)b->vy);
        h = h_add(h, (uint32_t)b->rx); h = h_add(h, (uint32_t)b->ry); h = h_add(h, (uint32_t)b->sz);
        h = h_add(h, b->state);
    }
    h = h_add(h, breaker);
    h = h_add(h, (uint32_t)game_phase(g)); h = h_add(h, (uint32_t)game_current(g)); h = h_add(h, (uint32_t)game_winner(g));
    if (game_is_english(g)) {
        const match_t *m = &g->eng;
        h = h_add(h, (uint32_t)m->current); h = h_add(h, (uint32_t)m->group[0]); h = h_add(h, (uint32_t)m->group[1]);
        h = h_add(h, (uint32_t)m->shots_left); h = h_add(h, m->open_table); h = h_add(h, m->is_break);
    } else {
        for (int32_t s = 0; s < GM_MAX_PLAYERS; s++) {
            h = h_add(h, (uint32_t)g->score[s]); h = h_add(h, g->fouls[s]); h = h_add(h, g->group[s]);
        }
        h = h_add(h, g->out_mask); h = h_add(h, g->done_mask); h = h_add(h, g->push_ok); h = h_add(h, g->decide);
        h = h_add(h, (uint32_t)g->choose_seat); h = h_add(h, g->open_table); h = h_add(h, g->place_anywhere);
        h = h_add(h, g->rng); h = h_add(h, g->dry_shots); h = h_add(h, g->spot_later);
    }
    return h;
}

/* ---- setup ---- */
void net_init(net_t *t, link_t *l, uint32_t build, uint8_t *stage, uint16_t state_size) BANKED
{
    zero(t, sizeof *t);
    t->l = l; t->build = build; t->stage = stage; t->state_size = state_size;
    t->st = NS_OFF;
}

static void lobby_reset(net_t *t)
{
    t->hello_sent = t->hello_ok = t->build_bad = false;
    t->ready_me = t->ready_peer = t->go = false;
    t->setup_seen = false; t->peer_ver = 0xFF;
    t->qh = t->qn = 0;
}

void net_open(net_t *t, bool host) BANKED
{
    t->host = host;
    lobby_reset(t);
    t->st = NS_LINKING; t->down = 0; t->lost = t->peer_quit = t->peer_quit_done = t->peer_paused = false;
    for (int32_t s = 0; s < GM_MAX_PLAYERS; s++) { zero(&t->seat[s], sizeof t->seat[s]); t->seat[s].save = 0xFF; }
    link_start(t->l, host);
}

void net_close(net_t *t) BANKED { link_stop(t->l); t->st = NS_OFF; }

bool net_connected(const net_t *t) BANKED { return link_connected(t->l) && t->hello_ok && !t->build_bad; }

uint8_t net_my_first(const net_t *t) BANKED { return t->host ? 0 : t->h; }
uint8_t net_my_count(const net_t *t) BANKED { return t->host ? t->h : (uint8_t)(t->n - t->h); }
bool net_seat_local(const net_t *t, int32_t seat) BANKED { return t->host ? seat < t->h : seat >= t->h; }

static void send_setup(net_t *t)
{
    uint8_t m[LINK_MAX];
    m[0] = T_SETUP; m[1] = t->setup_ver; m[2] = t->n; m[3] = t->h;
    copy(&m[4], &t->cfg, sizeof t->cfg);
    enqueue(t, m, (uint8_t)(4 + sizeof t->cfg));
}

static void send_seats(net_t *t)
{
    uint8_t m[LINK_MAX];
    const uint8_t first = net_my_first(t), cnt = net_my_count(t);
    m[0] = T_SEATS; m[1] = t->host ? t->setup_ver : t->peer_ver; m[2] = t->ready_me; m[3] = first; m[4] = cnt;
    uint8_t n = 5;
    for (uint8_t k = 0; k < cnt && k < GM_MAX_PLAYERS; k++) {
        const net_seat_t *s = &t->seat[first + k];
        copy(&m[n], s->name, NET_NAME); n += NET_NAME;
        m[n++] = (uint8_t)((s->cpu ? 1 : 0) | (s->level << 1));   /* 10 bytes a seat: 4 seats fit a packet */
        m[n++] = s->cue;
    }
    enqueue(t, m, n);
}

void net_set_game(net_t *t, const game_config_t *cfg, uint8_t n, uint8_t h) BANKED
{
    if (!t->host) return;
    const uint8_t *a = (const uint8_t *)cfg, *b = (const uint8_t *)&t->cfg;
    bool same = n == t->n && h == t->h;
    for (uint16_t i = 0; same && i < sizeof *cfg; i++) same = a[i] == b[i];
    if (same && t->setup_seen) return;
    copy(&t->cfg, cfg, sizeof *cfg);
    t->n = n; t->h = h;
    t->setup_ver++; t->setup_seen = true;
    t->ready_me = t->ready_peer = false;               /* a change: both have to say ready again */
    send_setup(t);
    send_seats(t);
}

void net_set_seat(net_t *t, uint8_t seat, const net_seat_t *s) BANKED
{
    if (seat >= GM_MAX_PLAYERS || !net_seat_local(t, seat)) return;
    net_seat_t *d = &t->seat[seat];
    bool same = d->cpu == s->cpu && d->level == s->level && d->save == s->save;
    for (int32_t i = 0; same && i < NET_NAME; i++) same = d->name[i] == s->name[i];
    if (same) return;
    *d = *s;
    if (t->ready_me) t->ready_me = false;
    send_seats(t);
}

void net_set_ready(net_t *t, bool ready) BANKED
{
    if (ready && !t->host && !t->setup_seen) return;  /* nothing to be ready for yet */
    if (t->ready_me == ready) return;
    t->ready_me = ready;
    send_seats(t);
}

bool net_peer_ready(const net_t *t) BANKED { return t->ready_peer && (!t->host || t->peer_ver == t->setup_ver); }

static void play_reset(net_t *t)
{
    t->st = NS_PLAY;
    t->ev = 0; t->settled = false; t->peer_has = false; t->pend_has = false;
    t->checked_ev = 0xFFFF; t->want_state = t->resync_wait = t->state_ready = false; t->stage_got = 0;
    t->peer_paused = false;
}

bool net_go(net_t *t) BANKED
{
    if (t->host && t->st == NS_LOBBY && !t->go && t->ready_me && net_peer_ready(t) && net_connected(t)) {
        uint8_t m[2] = { T_GO, t->setup_ver };
        enqueue(t, m, 2);
        t->go = true;
        play_reset(t);
        return true;
    }
    if (!t->host && t->go && t->st == NS_LOBBY) { play_reset(t); return true; }
    return false;
}

void net_game_config(const net_t *t, game_config_t *cfg) BANKED
{
    *cfg = t->cfg;
    cfg->cpu_mask = 0;
    for (int32_t s = 0; s < t->n && s < GM_MAX_PLAYERS; s++) if (t->seat[s].cpu) cfg->cpu_mask |= (uint8_t)(1u << s);
}

/* ---- play ---- */
static void compare(net_t *t)
{
    if (!t->settled || !t->peer_has || t->peer_ev != t->ev || t->checked_ev == t->ev) return;
    t->checked_ev = t->ev;
    if (t->peer_hash == t->my_hash) return;
    t->desyncs++;
    if (t->host) t->want_state = true;                 /* ours is the one both keep */
    else { t->resync_wait = true; t->stage_got = 0; t->state_ready = false; }
}

/* both consoles have played out the same action and compared their checksums (same result: they agree on
 * the game, so on its winner), and no resync is under way */
bool net_agreed(const net_t *t) BANKED
{
    return t->st == NS_PLAY && t->settled && t->peer_has && t->peer_ev == t->ev && t->checked_ev == t->ev &&
           !t->resync_wait && !t->want_state;
}

bool net_can_act(const net_t *t) BANKED
{
    return t->st == NS_PLAY && !t->lost && !t->peer_quit && t->settled && t->peer_has && t->peer_ev == t->ev &&
           !t->resync_wait && !t->want_state && !t->pend_has && !t->peer_paused;
}

void net_act(net_t *t, const net_act_t *a) BANKED
{
    t->ev++; t->settled = false;
    t->aim_out_has = false;                            /* the aim that led to it is old news */
    uint8_t m[LINK_MAX];
    m[0] = T_ACT; put16(&m[1], t->ev);
    m[3] = a->kind; m[4] = (uint8_t)a->called; m[5] = (uint8_t)a->call_pocket; m[6] = a->flag;
    put32(&m[7], (uint32_t)a->a); put32(&m[11], (uint32_t)a->b); put32(&m[15], (uint32_t)a->c);
    put32(&m[19], (uint32_t)a->d); put32(&m[23], (uint32_t)a->e);
    enqueue(t, m, 27);
}

bool net_remote(net_t *t, net_act_t *a) BANKED
{
    if (!t->pend_has || !t->settled || t->resync_wait) return false;
    if (t->pend_ev != (uint16_t)(t->ev + 1)) { t->pend_has = false; return false; }   /* not ours to apply: dropped */
    *a = t->pend; t->pend_has = false;
    t->ev++; t->settled = false;
    t->aim_in_new = false;                             /* watching the shot just made is over */
    return true;
}

void net_settle(net_t *t, uint32_t hash) BANKED
{
    if (t->st != NS_PLAY) return;
    t->my_hash = hash; t->settled = true;
    uint8_t m[7];
    m[0] = T_CHECK; put16(&m[1], t->ev); put32(&m[3], hash);
    enqueue(t, m, 7);
    compare(t);
}

void net_send_aim(net_t *t, const uint8_t *p, uint8_t n) BANKED
{
    if (t->st != NS_PLAY || n > NET_AIM_MAX) return;
    copy(t->aim_out, p, n); t->aim_out_n = n; t->aim_out_has = true;
}

uint8_t net_aim(net_t *t, uint8_t *p) BANKED
{
    if (!t->aim_in_new) return 0;
    t->aim_in_new = false;
    copy(p, t->aim_in, t->aim_in_n);
    return t->aim_in_n;
}

void net_send_pause(net_t *t, bool paused) BANKED { uint8_t m[2] = { T_PAUSE, paused }; enqueue(t, m, 2); }
void net_send_quit(net_t *t) BANKED { uint8_t m[1] = { T_QUIT }; enqueue(t, m, 1); }
void net_send_quit_done(net_t *t) BANKED { uint8_t m[2] = { T_QUIT, 1 }; enqueue(t, m, 2); }

bool net_need_state(net_t *t) BANKED { return t->want_state; }

void net_send_state(net_t *t) BANKED
{
    t->want_state = false;
    for (uint16_t off = 0; off < t->state_size; off = (uint16_t)(off + CHUNK)) {
        uint8_t m[LINK_MAX];
        const uint16_t n = (uint16_t)(t->state_size - off < CHUNK ? t->state_size - off : CHUNK);
        m[0] = T_STATE; put16(&m[1], t->ev); put16(&m[3], off); m[5] = (uint8_t)n;
        copy(&m[6], t->stage + off, n);
        enqueue(t, m, (uint8_t)(6 + n));
    }
}

bool net_state_ready(const net_t *t) BANKED { return t->resync_wait && t->state_ready; }

void net_state_taken(net_t *t, uint32_t hash) BANKED
{
    t->resync_wait = false; t->state_ready = false;
    t->my_hash = hash;                                 /* now the host's; say so */
    uint8_t m[7];
    m[0] = T_CHECK; put16(&m[1], t->ev); put32(&m[3], hash);
    enqueue(t, m, 7);
}

/* ---- incoming ---- */
static void got(net_t *t, const uint8_t *m, int32_t n)
{
    switch (m[0]) {
    case T_HELLO:
        if (n >= 7) { t->hello_ok = true; t->build_bad = m[1] != PROTO || get32(&m[2]) != t->build; }
        break;
    case T_SETUP:
        if (!t->host && n >= (int32_t)(4 + sizeof t->cfg)) {
            t->peer_ver = m[1]; t->n = m[2]; t->h = m[3];
            copy(&t->cfg, &m[4], sizeof t->cfg);
            t->setup_seen = true;
            t->ready_me = false;                       /* the game changed: ready again */
            send_seats(t);
        }
        break;
    case T_SEATS:
        if (n >= 5) {
            if (t->host) t->peer_ver = m[1];
            t->ready_peer = m[2] != 0;
            const uint8_t first = m[3], cnt = m[4];
            for (uint8_t k = 0; k < cnt && first + k < GM_MAX_PLAYERS && 5 + (k + 1) * 10 <= n; k++) {
                if (net_seat_local(t, first + k)) continue;
                net_seat_t *s = &t->seat[first + k];
                copy(s->name, &m[5 + k * 10], NET_NAME);
                s->cpu = m[5 + k * 10 + 8] & 1; s->level = (uint8_t)((m[5 + k * 10 + 8] >> 1) & 3);
                s->cue = m[5 + k * 10 + 9]; s->save = 0xFF;
            }
        }
        break;
    case T_GO:
        /* the host only starts once it has seen us ready for this setup; follow it even if we have just
           un-readied (it is already playing and waiting for us) */
        if (!t->host && t->st == NS_LOBBY && n >= 2 && m[1] == t->peer_ver) t->go = true;
        break;
    case T_ACT:
        if (t->st == NS_PLAY && n >= 27) {
            net_act_t *a = &t->pend;
            t->pend_ev = get16(&m[1]);
            a->kind = m[3]; a->called = (int8_t)m[4]; a->call_pocket = (int8_t)m[5]; a->flag = m[6];
            a->a = (int32_t)get32(&m[7]); a->b = (int32_t)get32(&m[11]); a->c = (int32_t)get32(&m[15]);
            a->d = (int32_t)get32(&m[19]); a->e = (int32_t)get32(&m[23]);
            t->pend_has = true;
        }
        break;
    case T_CHECK:
        if (t->st == NS_PLAY && n >= 7) {
            const uint16_t ev = get16(&m[1]);
            const bool again = t->peer_has && ev == t->peer_ev;   /* the joiner's checksum after a resync */
            t->peer_has = true; t->peer_ev = ev; t->peer_hash = get32(&m[3]);
            if (!again) compare(t);
        }
        break;
    case T_PAUSE: if (n >= 2) t->peer_paused = m[1] != 0; break;
    case T_AIM:                                        /* only for the action being played now */
        if (t->st == NS_PLAY && n >= 3 && n - 3 <= NET_AIM_MAX && get16(&m[1]) == t->ev) {
            copy(t->aim_in, &m[3], (uint16_t)(n - 3)); t->aim_in_n = (uint8_t)(n - 3); t->aim_in_new = true;
        }
        break;
    case T_QUIT: t->peer_quit = true; t->peer_quit_done = n >= 2 && m[1] == 1; break;
    case T_STATE:
        if (!t->host && t->resync_wait && n >= 6) {
            const uint16_t off = get16(&m[3]), len = m[5];
            if (off + len <= t->state_size && 6 + len <= n) {
                copy(t->stage + off, &m[6], len);
                t->stage_got = (uint16_t)(t->stage_got + len);
                if (t->stage_got >= t->state_size) t->state_ready = true;
            }
        }
        break;
    default: break;
    }
}

void net_frame(net_t *t) BANKED
{
    if (t->st == NS_OFF) return;
    link_frame(t->l);
    if (!link_connected(t->l)) {
        if (t->down < 0xFFFF) t->down++;
        if (t->down > NET_LOST_FRAMES) {
            if (t->st == NS_PLAY) t->lost = true;
            else if (t->st == NS_LOBBY) { t->st = NS_LINKING; lobby_reset(t); }   /* the lobby starts over */
        }
        return;
    }
    t->down = 0;
    if (t->st == NS_LINKING) t->st = NS_LOBBY;
    if (!t->hello_sent) {
        uint8_t m[7] = { T_HELLO, PROTO, 0, 0, 0, 0, t->host };
        put32(&m[2], t->build);
        enqueue(t, m, 7);
        t->hello_sent = true;
        if (t->host && t->setup_seen) { send_setup(t); }
        send_seats(t);
    }
    uint8_t m[LINK_MAX];
    int32_t n;
    for (int32_t k = 0; k < 4 && (n = link_recv(t->l, m)) >= 0; k++) {
        if (n > 0) got(t, m, n);
        if (t->pend_has) break;                        /* one action waits at a time: the rest stay in the link */
    }
    pump(t);
}
