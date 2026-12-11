#include "common.h"
#include "netglue.h"
void ng_frame(void) __banked {}
bool ng_can_act(void) __banked { return true; }
bool ng_remote(net_act_t *a) __banked { (void)a; return false; }
void ng_send(uint8_t kind, int8_t called, int8_t callp, uint8_t flag, fx a, fx b, fx c, fx d, fx e) __banked { (void)kind;(void)called;(void)callp;(void)flag;(void)a;(void)b;(void)c;(void)d;(void)e; }
void ng_settle(uint32_t hash) __banked { (void)hash; }
bool ng_seat_local(uint8_t seat) __banked { (void)seat; return true; }
bool ng_lost(void) __banked { return false; }
void ng_quit(void) __banked {}
bool ng_host(void) __banked { return true; }
void ng_seat_name(uint8_t seat, char *b) __banked { b[0]='P'; b[1]=(char)('1'+seat); b[2]=0; }
uint8_t screen_online(void) __banked { return 0; }
uint32_t net_hash(const game_t *g, const table_t *tb, uint8_t breaker) BANKED { (void)g;(void)tb;(void)breaker; return 0; }
void ng_close(void) __banked {}
game_t *ng_game; table_t *ng_table; uint8_t *ng_breaker;
