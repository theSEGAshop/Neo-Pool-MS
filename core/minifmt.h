/* minifmt.h - a very small snprintf for the Neo Geo front end.
 *
 * The C library's snprintf drags in the full printf machinery (floating point, locales, wide characters)
 * and costs tens of thousands of 68000 cycles per call - a text refresh used to spend about a third of
 * every frame in it. This one understands only what the game uses:  %s  %c  %d  %u  %%  with an
 * optional '-' (left-justify) and field width, e.g. "%-16s" or "%-10d".
 * The output is always NUL-terminated and never longer than `size`. */
#ifndef MINIFMT_H
#define MINIFMT_H

#include <stdarg.h>

static int32_t mini_snprintf(char *out, int32_t size, const char *fmt, ...)
{
    va_list ap;
    int32_t n = 0;
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt != '%') { if (n < size - 1) out[n] = *fmt; n++; continue; }
        fmt++;
        int32_t left = 0, width = 0;
        if (*fmt == '-') { left = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); fmt++; }
        char num[12];
        const char *s = num;
        int32_t len;
        switch (*fmt) {
        case 's': s = va_arg(ap, const char *); for (len = 0; s[len]; len++) ; break;
        case 'c': num[0] = (char)va_arg(ap, int32_t); len = 1; break;
        case 'd': case 'u': {
            int32_t v = va_arg(ap, int32_t);           /* (every caller passes a 32-bit number: modes.c casts them) */
            uint32_t u = v < 0 ? (uint32_t)-v : (uint32_t)v;
            char tmp[12]; int32_t k = 0;
            do { tmp[k++] = (char)('0' + (u % 10)); u /= 10; } while (u);
            len = 0;
            if (v < 0) num[len++] = '-';
            while (k) num[len++] = tmp[--k];
            break;
        }
        case '%': num[0] = '%'; len = 1; break;
        default:  num[0] = *fmt; len = 1; if (!*fmt) fmt--; break;       /* unknown: print it, never run off the end */
        }
        if (!left) for (int32_t p = len; p < width; p++) { if (n < size - 1) out[n] = ' '; n++; }
        for (int32_t i = 0; i < len; i++) { if (n < size - 1) out[n] = s[i]; n++; }
        if (left) for (int32_t p = len; p < width; p++) { if (n < size - 1) out[n] = ' '; n++; }
    }
    va_end(ap);
    if (size > 0) out[n < size - 1 ? n : size - 1] = 0;
    return n;
}

#endif
