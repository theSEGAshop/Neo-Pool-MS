#include "fineaim.h"
#include "aim.h"
#include "sin16k.h"

static fx sin16(uint16_t a)
{
    a &= AIM16_TURN - 1;
    uint16_t k = a & 4095;
    switch (a >> 12) {
    case 0:  return qsin[k];
    case 1:  return qsin[4096 - k];
    case 2:  return -qsin[k];
    default: return -qsin[4096 - k];
    }
}

void aim16_dir(uint16_t a, fx *dx, fx *dy)
{
    *dx = sin16((uint16_t)(a + 4096));      /* cos */
    *dy = sin16(a);
}

/* cross(dir(a), v): > 0 while dir(a) is still short of v (turning towards +angle) */
static int32_t cross16(uint16_t a, fx dx, fx dy)
{
    fx cx, cy;
    aim16_dir(a, &cx, &cy);
    return fx_mul(cx, dy) - fx_mul(cy, dx);
}

uint16_t aim16_from_vector(fx dx, fx dy)
{
    /* the core's coarse search lands within one coarse step of the answer; inside +-64 fine steps of it
     * the cross product falls through zero once, so bisect for the sign change, then take the nearer side.
     * (bisect within the range; if v is outside it the end nearer to v is returned) */
    uint16_t c = (uint16_t)(aim_from_vector(dx, dy) * AIM16_COARSE);
    int32_t lo = -AIM16_COARSE, hi = AIM16_COARSE;       /* cross(lo) > 0 >= cross(hi), if v is in range */
    if (cross16((uint16_t)(c + lo), dx, dy) <= 0) return (uint16_t)((c + lo) & (AIM16_TURN - 1));
    if (cross16((uint16_t)(c + hi), dx, dy) > 0)  return (uint16_t)((c + hi) & (AIM16_TURN - 1));
    while (hi - lo > 1) {
        int32_t m = (lo + hi) / 2;
        if (cross16((uint16_t)(c + m), dx, dy) > 0) lo = m; else hi = m;
    }
    int32_t el = cross16((uint16_t)(c + lo), dx, dy), eh = -cross16((uint16_t)(c + hi), dx, dy);
    int32_t best = el < eh ? lo : hi;                    /* smaller sine of the miss angle */
    return (uint16_t)((c + best) & (AIM16_TURN - 1));
}

uint16_t aim16_centideg(uint16_t a)
{
    a &= AIM16_TURN - 1;
    /* 36000 / 16384 = 1125 / 512 exactly */
    uint32_t v = ((uint32_t)a * 1125u + 256u) >> 9;
    return (uint16_t)(v >= 36000u ? 0 : v);
}

uint16_t fx_asin_centideg(fx s)
{
    if (s <= 0) return 0;
    if (s >= FX_ONE) return 9000;
    int32_t lo = 0, hi = 4096;                           /* qsin[lo] <= s < qsin[hi] */
    while (hi - lo > 1) {
        int32_t m = (lo + hi) / 2;
        if (qsin[m] <= s) lo = m; else hi = m;
    }
    int32_t k = (s - qsin[lo] < qsin[hi] - s) ? lo : hi;
    return (uint16_t)(((uint32_t)k * 1125u + 256u) >> 9);   /* 9000 / 4096 = 1125 / 512 */
}
