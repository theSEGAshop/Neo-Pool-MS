#include <stdint.h>
#include <stdbool.h>
#include "SMSlib.h"
#include "physics.h"
#include "bench_scen.h"
volatile uint16_t frames;
static void vb(void){ frames++; }
volatile __at(0xD800) uint32_t res[16];
static table_t t;
void main(void){
  SMS_setFrameInterruptHandler(vb);
  SMS_displayOn();
  table_clear(&t); table_rack(&t); table_place_cue(&t, BAULK_LINE_X - FX_FROM_INT(10), TABLE_H/2);
  static const fx dirs[4][2]={{FX_ONE,FX_FROM_FLOAT(0.01)},{FX_FROM_FLOAT(0.6),FX_FROM_FLOAT(0.8)},{FX_FROM_FLOAT(-0.8),FX_FROM_FLOAT(0.6)},{FX_FROM_FLOAT(0.28),FX_FROM_FLOAT(-0.96)}};
  for(uint8_t s=0;s<4;s++){
    if(t.balls[0].state!=BALL_ON_TABLE) table_place_cue(&t, BAULK_LINE_X - FX_FROM_INT(10), TABLE_H/2);
    table_shoot_spin(&t, dirs[s][0], dirs[s][1], FX_ONE*(4-s)/4, FX_FROM_FLOAT(0.1)*s, SPIN_ROLL_TOP);
    uint16_t steps=0, f0=frames; while(table_is_moving(&t)){ table_step(&t); steps++; }
    res[s*3]=steps; res[s*3+1]=hash_table(&t); res[s*3+2]=(uint16_t)(frames-f0);
  }
  res[15]=0xC0FFEE;
  for(;;);
}
SMS_EMBED_SEGA_ROM_HEADER(9999,0);
