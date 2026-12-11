static uint32_t rs;
static uint32_t rnd32(void){ rs = rs*1664525u + 1013904223u; return rs; }
static void fxt_run(uint32_t *out){
  uint32_t h[6]={0,0,0,0,0,0};
  rs=12345;
  for(uint16_t i=0;i<400;i++){ PROG(i);
    uint32_t a=rnd32(), b=rnd32(); uint8_t sh=(uint8_t)(rnd32()>>27), sh2=(uint8_t)(rnd32()>>27);
    fx x=(fx)a>>sh, y=(fx)b>>sh2;
    PROG2(0); h[0]=h[0]*31+(uint32_t)fx_mul(x,y);
    PROG2(1); if(y) h[1]=h[1]*31+(uint32_t)fx_div(x,y);
    PROG2(2); h[2]=h[2]*31+fx_isqrt32(a>>sh);
    PROG2(3); h[3]=h[3]*31+(uint32_t)fx_len(x>>4,y>>4);
    PROG2(4); h[4]=h[4]*31+(uint32_t)(x/4);
    PROG2(5); h[5]=h[5]*31+(uint32_t)fx_bitlen(a>>sh);
  }
  for(uint8_t k=0;k<6;k++) out[k]=h[k];
}
