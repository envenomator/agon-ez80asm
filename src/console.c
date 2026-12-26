#include <limits.h>
#include "console.h"
#include <stdio.h>
#include "globals.h"

#ifndef AGONDEV

void vdp_set_text_colour( int colour ) {

	if(coloroutput) {
		switch(colour) {
			case 1: // DARK_RED
				printf("\033[31m");
				break;
			case 3: // DARK_YELLOW
				printf("\033[33m");
				break;
			default:
				printf("\033[39m"); // BRIGHT_WHITE
				break;
		}
	}
}

#endif

// Only the assembler's integer and string formats are supported. Keeping
// these conversions here avoids linking the general printf and float code.
typedef struct {
    char *dst;
    size_t capacity;
    size_t used;
} textOutput;

static void putChar(textOutput *out, char c) {
    if(!out->dst) putchar((unsigned char)c);
    else if(out->used + 1 < out->capacity) out->dst[out->used++] = c;
}

// A NULL destination selects the console. For buffers return the length
// actually stored, excluding the terminating NUL.
size_t formatArgs(char *dst, size_t capacity, const char *fmt, va_list args) {
    textOutput out = {dst, capacity, 0};
    while(*fmt) {
        if(*fmt != '%') {
            putChar(&out, *fmt++);
            continue;
        }
        fmt++;
        char pad = ' ';
        unsigned width = 0;
        if(*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while(*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        char spec = *fmt;
        if(!spec) break;
        fmt++;
        if(spec == 's') {
            const char *s = va_arg(args, const char *);
            if(!s) s = "(null)";
            while(*s) putChar(&out, *s++);
        }
        else if(spec == 'c') putChar(&out, (char)va_arg(args, int));
        else if(spec == '%') putChar(&out, '%');
        else {
            char digits[sizeof(unsigned long) * CHAR_BIT / 3 + 1];
            char *end = digits + sizeof(digits), *p = end;
            bool negative = false;
            if(spec == 'l' && *fmt == 'u') {
                fmt++;
                unsigned long value = va_arg(args, unsigned long);
                do {
                    *--p = '0' + value % 10;
                    value /= 10;
                } while(value);
            }
            else if(spec == 'x' || spec == 'X') {
                const char *hex = spec == 'x' ? "0123456789abcdef" : "0123456789ABCDEF";
                unsigned value = va_arg(args, unsigned);
                do {
                    *--p = hex[value & 15];
                    value >>= 4;
                } while(value);
            }
            else if(spec == 'd' || spec == 'u') {
                unsigned value;
                if(spec == 'd') {
                    int n = va_arg(args, int);
                    negative = n < 0;
                    value = negative ? 0u - (unsigned)n : (unsigned)n;
                }
                else value = va_arg(args, unsigned);
                do {
                    *--p = '0' + value % 10;
                    value /= 10;
                } while(value);
            }
            else {
                putChar(&out, '?');
                break;
            }
            unsigned length = (unsigned)(end - p) + negative;
            if(negative && pad == '0') putChar(&out, '-');
            while(length < width) {
                putChar(&out, pad);
                length++;
            }
            if(negative && pad != '0') putChar(&out, '-');
            while(p != end) putChar(&out, *p++);
        }
    }
    if(dst && capacity) dst[out.used] = 0;
    return out.used;
}

size_t formatText(char *dst, size_t capacity, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    size_t used = formatArgs(dst, capacity, fmt, args);
    va_end(args);
    return used;
}

void printText(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    formatArgs(NULL, 0, fmt, args);
    va_end(args);
}
