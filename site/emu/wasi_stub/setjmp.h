/* setjmp.h for the clang WebAssembly build: wasi-libc has none. Only the 68000's address-error path uses it,
   which the Master System never runs; a longjmp here would be a bug, so it stops. */
#ifndef NPS_SETJMP_H
#define NPS_SETJMP_H
typedef int jmp_buf[1];
#define setjmp(b) 0
static inline void longjmp(jmp_buf b, int v) { (void)b; (void)v; __builtin_trap(); }
#endif
