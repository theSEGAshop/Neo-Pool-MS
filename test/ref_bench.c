#include <stdio.h>
#include <stdbool.h>
#include "physics.h"
#include "bench_scen.h"
static table_t t;
int main(void){
  table_clear(&t); table_rack(&t); table_place_cue(&t, BAULK_LINE_X - FX_FROM_INT(10), TABLE_H/2);
  fx dirs[4][2]={{FX_ONE,FX_FROM_FLOAT(0.01)},{FX_FROM_FLOAT(0.6),FX_FROM_FLOAT(0.8)},{FX_FROM_FLOAT(-0.8),FX_FROM_FLOAT(0.6)},{FX_FROM_FLOAT(0.28),FX_FROM_FLOAT(-0.96)}};
  for(int s=0;s<4;s++){
    if(t.balls[0].state!=BALL_ON_TABLE) table_place_cue(&t, BAULK_LINE_X - FX_FROM_INT(10), TABLE_H/2);
    table_shoot_spin(&t, dirs[s][0], dirs[s][1], FX_ONE*(4-s)/4, FX_FROM_FLOAT(0.1)*s, SPIN_ROLL_TOP);
    unsigned steps=0; while(table_is_moving(&t)){ table_step(&t); steps++; }
    printf("shot %d steps %u hash %08X\n", s, steps, hash_table(&t));
  }
}
