#include <stdio.h>
#include "fixed.h"
#define PROG(i)
#define PROG2(k)
#include "fxt.h"
int main(void){ uint32_t o[6]; fxt_run(o); for(int k=0;k<6;k++) printf("%08X ",o[k]); printf("\n"); }
