#ifndef HASH_H
#define HASH_H

#include <stdint.h>
#include "ctype_tab.h"

extern const uint8_t pearson[256];

#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline uint8_t hash256(const char *key) {
    uint8_t h = 0;
    while(*key) h = pearson[h ^ (uint8_t)*key++];
    return h;
}

// Built-ins and macros share this hash. Clear the ASCII case bit on
// the first byte and set it on the rest to reduce common collisions.
// Nonletters can also collide, so callers still compare the full names.
// Unroll up to three bytes and skip the final Pearson permutation.
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline uint8_t mnemonicHash256(const char *key) {
    if(!*key) return 0;
    uint8_t h = (uint8_t)*key++ & 0xdf;
    if(!*key) return h;
    h = pearson[h] ^ ((uint8_t)*key++ | 0x20);
    if(!*key) return h;
    h = pearson[h] ^ ((uint8_t)*key++ | 0x20);
    while(*key) h = pearson[h] ^ ((uint8_t)*key++ | 0x20);
    return h;
}

#endif // HASH_H
