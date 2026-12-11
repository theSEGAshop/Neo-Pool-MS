#include <stdio.h>
#include <stdlib.h>
#include "modes.h"
#include "cg_scen.h"
int main(int argc,char**argv){ static uint32_t o[64]; int16_t n=cg_play(atoi(argv[1]),atoi(argv[2]),atoi(argv[3]),1234,atoi(argv[4]),o); printf("shots %d\n",n); for(int i=0;i<n;i++) printf("%08X\n",o[i]); }
