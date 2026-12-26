#ifndef HASH_H
#define HASH_H

#include <stdint.h>

extern const uint8_t pearson[256];

static inline uint8_t hash256(const char *key) {
    uint8_t h = 0;
    while(*key) h = pearson[h ^ (uint8_t)*key++];
    return h;
}

uint8_t lowercaseHash256(const char *key);

#endif // HASH_H
