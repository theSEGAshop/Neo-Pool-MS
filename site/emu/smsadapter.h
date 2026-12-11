/* smsadapter.h - the virtual Neo-Pool adapter in the browser's Master System emulator (smsadapter.c). */
#ifndef SMSADAPTER_H
#define SMSADAPTER_H
#include <stdint.h>
#include <stdbool.h>
void smsad_write(unsigned char data, unsigned char mask);    /* Genesis Plus GX's port B handlers */
unsigned char smsad_read(void);
void smsad_init(bool (*out)(void *ctx, const uint8_t *m, uint16_t n), void *ctx);
void smsad_frame(uint32_t now_ms);
void smsad_room(bool in_room, uint16_t epoch, uint32_t now_ms);
void smsad_in(const char *sender, const uint8_t *m, uint16_t n);
uint8_t smsad_status(void);                                  /* NPSM_ST_*: 0 no room .. 3 linked (the LED) */
const char *smsad_debug(void);
#endif
