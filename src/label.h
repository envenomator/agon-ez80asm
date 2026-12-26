#ifndef LABEL_H
#define LABEL_H

#include "defines.h"

// The key must already be qualified and hash must equal hash256(key).
label_t *lookupHashedLabel(const char *key, uint8_t hash, bool local, bool create);
// Set create only for named references that can be resolved later.
label_t *findLabel(const char *name, bool create);
void initGlobalLabelTable(void);
void initAnonymousLabelTable(void);
void writeAnonymousLabel(uint24_t address);
void *anonymousPosition(void);
void restoreAnonymousPosition(void *position);
uint24_t getGlobalLabelCount(void);
void saveGlobalLabelTable(void);
void advanceAnonymousLabel(void);
void definelabel(uint24_t num);

// Most lines carry no label. Avoid a call for every emitted instruction.
#define DEFINELABEL(num)    do { if(currentline.label) definelabel(num); } while(0)

extern uint24_t labelmemsize;

#endif // LABEL_H
