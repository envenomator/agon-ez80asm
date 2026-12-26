#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdarg.h>
#include <stddef.h>

// Supported conversions: %s, %c, %d, %u, %lu, %x, %X and %%.
// Integer widths may use spaces or zeroes. Buffer lengths exclude the NUL.
#if defined(__GNUC__) || defined(__clang__)
#define ASM_FORMAT(f, a) __attribute__((format(__printf__, f, a)))
#else
#define ASM_FORMAT(f, a)
#endif
void printText(const char *fmt, ...) ASM_FORMAT(1, 2);
size_t formatText(char *dst, size_t capacity, const char *fmt, ...) ASM_FORMAT(3, 4);
#undef ASM_FORMAT
size_t formatArgs(char *dst, size_t capacity, const char *fmt, va_list args);

#ifndef AGONDEV
void vdp_set_text_colour( int colour );
#else
#include <agon/vdp.h>
#endif


#endif
