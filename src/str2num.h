#ifndef STR2NUM_H
#define STR2NUM_H

#include "config.h"
#include "defines.h"

// Transforms a binary/hexadecimal/decimal string to an int24_t number
// option to NOT halt on errors, but just set the err_str2num status - just check if something is a valid number
int32_t str2num(const char *string, uint8_t length); // string token length
/* Invalid conversion results are unspecified; inspect err_str2num first. */
int32_t str2numOrLabel(const char *string, uint8_t length);
int32_t str2hex(const char *string);
bool    isvalidNumber(const char *string);
extern bool err_str2num;

// Invalid digits set the high bit so a single test validates both nibbles.
static inline uint8_t hexDigit(uint8_t c) {
    if((uint8_t)(c - '0') <= 9) return c - '0';
    c |= 0x20;
    return (uint8_t)(c - 'a') <= 5 ? c - 'a' + 10 : 255;
}

// Both digits must have passed hexDigit validation before indexing.
static inline uint8_t hexByte(uint8_t hi, uint8_t lo) {
    static const uint8_t high[] = {
        0x00, 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70,
        0x80, 0x90, 0xa0, 0xb0, 0xc0, 0xd0, 0xe0, 0xf0
    };
    return high[hi] | lo;
}

// Scan a run of digits without consuming the delimiter. Callers must
// check the digit count before using the native-width accumulator.
static inline uint24_t scanHexDigits(char **cursor) {
    char *p = *cursor;
    uint24_t n = 0;
    uint8_t x;
    while((x = hexDigit(*p)) <= 15) {
        n = (n << 4) + x;
        p++;
    }
    *cursor = p;
    return n;
}

static inline uint24_t scanBinaryDigits(char **cursor) {
    char *p = *cursor;
    uint24_t n = 0;
    while((uint8_t)(*p - '0') <= 1) n = n + n + (*p++ - '0');
    *cursor = p;
    return n;
}

#endif // STR2NUM_H
