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

#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline uint8_t lowercaseHash256(const char *key) {
    uint8_t h = 0;
    while(*key) {
        h = pearson[h ^ TOLOWER(*key)];
        key++;
    }
    return h;
}

#endif // HASH_H
