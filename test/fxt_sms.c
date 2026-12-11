#include <stdint.h>
#include "SMSlib.h"
#include "fixed.h"
volatile __at(0xD900) uint16_t prog[2];
#define PROG(i) (prog[0]=(i))
#define PROG2(k) (prog[1]=(k)+1)
#include "fxt.h"
volatile __at(0xD800) uint32_t res[8];
void main(void){ uint32_t o[6]; prog[1]=0xEE; fxt_run(o); for(uint8_t k=0;k<6;k++) res[k]=o[k]; res[7]=0xC0FFEE; for(;;); }
SMS_EMBED_SEGA_ROM_HEADER(9999,0);
