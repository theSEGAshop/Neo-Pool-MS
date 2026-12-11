/* fixed.h - 16.16 fixed-point maths (no floating point at runtime).
 * Pure integer code so it behaves identically on a PC and on the Neo Geo's 68000. */
#ifndef FIXED_H
#define FIXED_H

#include <stdint.h>
#ifdef __SDCC
#define __attribute__(x)
#define inline
#define BANKED __banked          /* a function another code bank calls (Master System) */
#else
#define BANKED
#endif

typedef int32_t fx;

/* The fixed-point macros assume a 32-bit int32_t (true for m68k-neogeo-elf-gcc unless built with -mshort). */
#ifndef __SDCC
typedef char fx_needs_32bit_int[sizeof(int32_t) >= 4 ? 1 : -1];
#endif

#define FX_SHIFT 16
#define FX_ONE   ((fx)65536)

/* Compile-time constant helpers (folded by the compiler; no FPU needed). */
#define FX_FROM_INT(i)   ((fx)((i) * 65536))
#define FX_FROM_FLOAT(f) ((fx)((f) * 65536.0 + ((f) >= 0 ? 0.5 : -0.5)))
/* Host-side debugging/tests only. */
#define FX_TO_FLOAT(x)   ((double)(x) / 65536.0)
#define FX_TO_INT(x)     ((s16)((x) >> 16))

/* ---- speed notes (Mega Drive port) ----
 * Every function below returns exactly what the original bit-by-bit versions returned, for every input
 * (tests/fxcheck.c compares them over millions of inputs, on the host and on the 68000 under tests/m68k).
 * They just use the 68000's own 16-bit MULU/DIVU instructions instead of int32_t loops:
 *   fx_mul  skips the partial products whose 16-bit halves are zero (the usual case: most operands < 1.0)
 *   fx_div  int32_t division in base 65536 with DIVU (Knuth's algorithm D) instead of one bit per step
 *   fx_isqrt32  a table estimate, one Newton step with DIVU, then an exact correction to floor(sqrt(n))
 * The C compiler cannot emit DIVU from C (32/16 division), so fx_divu16 uses one line of inline asm on the
 * 68000 and the equivalent C elsewhere. */

/* The 68000 has only a 16x16 -> 32 multiply, so a 64-bit multiply (what ((int64_t)a * b) compiles to)
 * goes through a slow library routine of many multiplies. This builds the same result, floor(a*b / 65536),
 * from 16x16 multiplies on the magnitudes (the casts let the compiler emit a single MULU.W each). */
#ifdef __SDCC
uint32_t mulu16_z80(uint16_t a, uint16_t b);           /* z80math.s */
uint32_t divu16_z80(uint32_t n, uint16_t d);
#define FX_MULU(p, q) mulu16_z80((uint16_t)(p), (uint16_t)(q))
#else
#define FX_MULU(p, q) ((uint32_t)(uint16_t)(p) * (uint32_t)(uint16_t)(q))
#endif
#ifdef __SDCC
fx fx_mul_z80(fx a, fx b);                             /* z80math.s */
#define fx_mul fx_mul_z80
#else
static inline fx fx_mul(fx a, fx b)
{
    uint32_t ua = a < 0 ? 0u - (uint32_t)a : (uint32_t)a;
    uint32_t ub = b < 0 ? 0u - (uint32_t)b : (uint32_t)b;
    uint32_t ah = ua >> 16, bh = ub >> 16;
    uint32_t lo = FX_MULU(ua, ub);
    uint32_t q = lo >> 16;
    if (bh) q += FX_MULU(ua, bh);
    if (ah) { q += FX_MULU(ah, ub); if (bh) q += FX_MULU(ah, bh) << 16; }
    if ((a ^ b) < 0)                              /* negative: floor, so round the magnitude up */
        return (fx)(0u - (q + ((lo & 0xFFFFu) != 0)));
    return (fx)q;
}
#endif

#define fx_abs(a) ((a) < 0 ? -(a) : (a))

#if defined(__SDCC) && !defined(FXLIB_IMPL)
/* Master System: one copy of each, in fxlib.c (bank 0), rather than one in every file */
uint32_t fx_divu16(uint32_t n, uint16_t d);
int32_t fx_bitlen(uint32_t v);
fx fx_div(fx a, fx b);
uint32_t fx_isqrt32(uint32_t n);
fx fx_len(fx x, fx y);
#else
#ifdef FXLIB_IMPL
#define FXFN
#else
#define FXFN static inline
#endif
/* n / d and n % d for a 32-bit n and 16-bit d, as (remainder << 16) | quotient. The quotient must fit
 * in 16 bits, i.e. (n >> 16) < d. One DIVU instruction on the 68000. */
FXFN uint32_t fx_divu16(uint32_t n, uint16_t d)
{
#ifdef __m68k__
    __asm__("divu.w %1,%0" : "+d"(n) : "d"(d) : "cc");
    return n;
#elif defined(__SDCC)
    return divu16_z80(n, d);
#else
    return ((n % d) << 16) | (n / d);
#endif
}

/* Number of significant bits in v (0 for 0). */
FXFN int32_t fx_bitlen(uint32_t v)
{
    static const uint8_t bl8[256] = {
        0,1,2,2,3,3,3,3,4,4,4,4,4,4,4,4,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,
        6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,
        7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
        7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8 };
    uint16_t h = (uint16_t)(v >> 16);
    if (h) return h >> 8 ? 24 + bl8[h >> 8] : 16 + bl8[h];
    uint16_t l = (uint16_t)v;
    return l >> 8 ? 8 + bl8[l >> 8] : bl8[l];
}

/* (a << 16) / b, truncating toward zero: the same results as ((int64_t)a * 65536) / b, including the low
 * 32 bits when the quotient overflows (the original did this one bit at a time, which also avoided the
 * compiler's 64-bit division routine, __divdi3, that gave wrong results on the Neo Geo build). b must not
 * be 0. With q = |a| / |b| and r = |a| % |b| the answer is (q << 16) + (r << 16) / |b|. */
FXFN fx fx_div(fx a, fx b)
{
    uint32_t ua = a < 0 ? 0u - (uint32_t)a : (uint32_t)a;
    uint32_t ub = b < 0 ? 0u - (uint32_t)b : (uint32_t)b;
    uint32_t q;
    if (ub <= 0xFFFFu) {                         /* 16-bit divisor: three base-65536 digits, one DIVU each */
        uint32_t t = ua >> 16, hi = 0;
        if (t >= ub) { t = fx_divu16(t, (uint16_t)ub); hi = t >> 16; } else hi = t;    /* overflow digit dropped */
        t = fx_divu16((hi << 16) | (ua & 0xFFFFu), (uint16_t)ub);
        q = t << 16;                                                  /* middle digit */
        q |= (uint16_t)fx_divu16(t & 0xFFFF0000u, (uint16_t)ub);      /* low digit from the remainder */
    } else {
        /* integer part: |a| / |b| < 65536 here, usually 0 or 1, so a few shift-and-subtract steps */
        uint32_t r = ua, d = ub, ip = 0;
        if (r >= d) {
            int32_t n = 0;
            while (!(d & 0x80000000u) && (d << 1) <= r) { d <<= 1; n++; }
            for (;;) {
                ip <<= 1;
                if (r >= d) { r -= d; ip |= 1u; }
                if (n-- == 0) break;
                d >>= 1;
            }
        }
        /* fraction digit (r << 16) / ub with r < ub: one step of Knuth's algorithm D. Shift the divisor
         * until its top bit is set (r shifts with it and still fits, being smaller), estimate the digit
         * from the top halves with DIVU, then correct it with the low half of the divisor. */
        int32_t s = 32 - fx_bitlen(ub);                   /* 0..15 */
        uint32_t v = ub << s, n = r << s;
        uint16_t v1 = (uint16_t)(v >> 16), v0 = (uint16_t)v;
        uint32_t qh, rh;
        if ((n >> 16) >= v1) { qh = 0xFFFFu; rh = v1 + (n & 0xFFFFu); }      /* top halves equal (n < v) */
        else { uint32_t t = fx_divu16(n, v1); qh = (uint16_t)t; rh = t >> 16; }
        /* qh * v <= n << 16 must hold; while it does not, the estimate is one too big */
        while (rh <= 0xFFFFu && FX_MULU(qh, v0) > (rh << 16)) { qh--; rh += v1; }
        q = (ip << 16) + qh;
    }
    return (fx)((a ^ b) < 0 ? 0u - q : q);
}

/* Integer square root of a 32-bit value: floor(sqrt(n)). */
FXFN uint32_t fx_isqrt32(uint32_t n)
{
    /* ceil(16 * sqrt(m + 1)) for m = 0..255: an upper bound for 16 * sqrt of anything below m + 1 */
    static const uint16_t sq16[256] = {
         16, 23, 28, 32, 36, 40, 43, 46, 48, 51, 54, 56, 58, 60, 62, 64, 66, 68, 70, 72, 74, 76, 77, 79,
         80, 82, 84, 85, 87, 88, 90, 91, 92, 94, 95, 96, 98, 99,100,102,103,104,105,107,108,109,110,111,
        112,114,115,116,117,118,119,120,121,122,123,124,125,126,127,128,129,130,131,132,133,134,135,136,
        137,138,139,140,141,142,143,144,144,145,146,147,148,149,150,151,151,152,153,154,155,156,156,157,
        158,159,160,160,161,162,163,164,164,165,166,167,168,168,169,170,171,171,172,173,174,174,175,176,
        176,177,178,179,179,180,181,182,182,183,184,184,185,186,186,187,188,188,189,190,190,191,192,192,
        193,194,194,195,196,196,197,198,198,199,200,200,201,202,202,203,204,204,205,205,206,207,207,208,
        208,209,210,210,211,212,212,213,213,214,215,215,216,216,217,218,218,219,219,220,220,221,222,222,
        223,223,224,224,225,226,226,227,227,228,228,229,230,230,231,231,232,232,233,233,234,235,235,236,
        236,237,237,238,238,239,239,240,240,241,242,242,243,243,244,244,245,245,246,246,247,247,248,248,
        249,249,250,250,251,251,252,252,253,253,254,254,255,255,256,256 };
    if (n >= 4294836225u) return 65535;                /* 65535^2: the largest possible root */
    int32_t e = fx_bitlen(n) - 8;
    if (e < 0) e = 0;
    e += e & 1;                                        /* even, so the root of 2^e is a shift */
    uint32_t x = (((uint32_t)sq16[n >> e] << (e >> 1)) + 15) >> 4;   /* >= sqrt(n), within about 1% */
    if (x > 65535u) x = 65535u;
    if (x == 0) return 0;
    x = (x + (uint16_t)fx_divu16(n, (uint16_t)x)) >> 1;   /* Newton: still >= floor(sqrt(n)), now close */
    while (FX_MULU(x, x) > n) x--;
    while (x < 65535u && FX_MULU(x + 1, x + 1) <= n) x++;
    return x;
}

/* Length of vector (x,y). Both magnitudes are shifted right until they fit in 15 bits so that the
 * squares add up inside 32 bits (cheap 16x16 multiplies, no 64-bit maths), then the root is shifted
 * back. Exact when the inputs are small (|x|,|y| < 0.5); otherwise within one part in ~30000. */
FXFN fx fx_len(fx x, fx y)
{
    uint32_t ax = x < 0 ? 0u - (uint32_t)x : (uint32_t)x;
    uint32_t ay = y < 0 ? 0u - (uint32_t)y : (uint32_t)y;
    uint32_t m = ax | ay;
    int32_t sh = 0;
    if (m >= 0x8000u) { sh = fx_bitlen(m) - 15; ax >>= sh; ay >>= sh; }
    return (fx)(fx_isqrt32(FX_MULU(ax, ax) + FX_MULU(ay, ay)) << sh);
}

#endif

#endif
