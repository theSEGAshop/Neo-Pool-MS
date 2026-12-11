#include <stdint.h>
#include <stdbool.h>
#include "SMSlib.h"
#include "modes.h"
#include "cg_scen.h"
volatile __at(0xD000) uint32_t res[64];
volatile __at(0xD100) int16_t res_n;
volatile __at(0xD102) uint16_t done_flag;
volatile __at(0xD104) uint16_t frames;
static void vb(void){ frames++; }
void main(void){ static uint32_t o[40]; done_flag=0; frames=0; SMS_setFrameInterruptHandler(vb); SMS_displayOn(); res_n=cg_play(MODE,LEVEL,0,1234,NSHOT,o); { uint16_t f=frames; SMS_setFrameInterruptHandler(0); frames=f; } for(uint8_t i=0;i<40;i++) res[i]=o[i]; done_flag=0xBEEF; for(;;); }
SMS_EMBED_SEGA_ROM_HEADER_16KB(9999,0);
