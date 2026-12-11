/* netglue.h - the game screen's way to the online game (netglue.c): offline these say "local, go ahead". */
#ifndef NETGLUE_H
#define NETGLUE_H
#include "net.h"
void ng_frame(void) __banked;
bool ng_can_act(void) __banked;
bool ng_remote(net_act_t *a) __banked;
void ng_send(uint8_t kind, int8_t called, int8_t callp, uint8_t flag, fx a, fx b, fx c, fx d, fx e) __banked;
void ng_settle(uint32_t hash) __banked;
bool ng_seat_local(uint8_t seat) __banked;
bool ng_lost(void) __banked;
void ng_quit(void) __banked;
bool ng_host(void) __banked;
void ng_seat_name(uint8_t seat, char *b) __banked;
void ng_close(void) __banked;
void ng_debug(char *b) __banked;
extern game_t *ng_game; extern table_t *ng_table; extern uint8_t *ng_breaker;
#endif
