#include <stdio.h>
#include "console.h"
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <ctype.h>
#include "ctype_tab.h"
#include "config.h"
#include "defines.h"
#include "label.h"
#include "hash.h"
#include "str2num.h"
#include "utils.h"
#include "globals.h"
#include "io.h"
#include "macro.h"
#include "assemble.h"

// Total allocated memory for labels
uint24_t labelmemsize;

// Anonymous labels use stable nodes, so forward references need no disk file.
typedef struct anonymousnode {
    struct anonymousnode *next;
    anonymouslabel_t label;
} anonymousnode_t;
static anonymousnode_t anonymousRoot, *anonymousCurrent;
static label_t an_return;

void *anonymousPosition(void) { return anonymousCurrent; }
void restoreAnonymousPosition(void *position) { anonymousCurrent = position; }

static anonymousnode_t *nextAnonymous(void) {
    if(!anonymousCurrent->next) {
        anonymousCurrent->next = allocateMemory(sizeof(anonymousnode_t), &labelmemsize);
        if(anonymousCurrent->next) memset(anonymousCurrent->next, 0, sizeof(anonymousnode_t));
    }
    return anonymousCurrent->next;
}

// tables
label_t* globalLabelTable[GLOBAL_LABEL_TABLE_SIZE]; // hash table

// Keep the 0..765 byte offset out of the wide-multiply runtime helper.
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline label_t **hashBucket(uint8_t index) {
#ifdef AGONDEV
    _Static_assert(sizeof(globalLabelTable[0]) == 3, "eZ80 pointer stride must be three bytes");
    // Keep the two bytes in memory: recombining them in registers makes
    // LLVM emit a wide left-shift helper. The high byte increments at 86/171.
    volatile uint16_t offset;
    volatile unsigned char *bytes = (volatile unsigned char *)&offset;
    bytes[0] = (uint8_t)(index * 3);
    bytes[1] = (uint8_t)((index > 85) + (index > 170));
    return (label_t **)((unsigned char *)globalLabelTable + offset);
#else
    return &globalLabelTable[index];
#endif
}
uint24_t globalLabelCounter;

void saveGlobalLabelTable(void) {
    int i;
    char *ptr;
    label_t *lbl;
    FILE *fh;
    char buffer[LINEMAX+1];
    char filename[FILENAMEMAXLENGTH + 1];

    strcpy(filename, filebasename);
    strcat(filename, ".symbols");

    fh = fopen(filename, "wb+");
    if(fh == 0) {
        error(message[ERROR_FILEGLOBALLABELS],0);
        return;
    }

    for(i = 0; i < GLOBAL_LABEL_TABLE_SIZE; i++) {
        if(globalLabelTable[i]) {
            lbl = globalLabelTable[i];
            while(lbl) {
                if(!lbl->local) formatText(buffer, sizeof(buffer), "%s $%x\r\n", lbl->name, lbl->address);
                ptr = buffer;
                while(*ptr) fputc(*ptr++, fh);
                lbl = lbl->next;
            }
        }
    }
    fclose(fh);
}

uint24_t getGlobalLabelCount(void) {
    return globalLabelCounter;
}

void initGlobalLabelTable(void) {
    labelmemsize = 0;
    globalLabelCounter = 0;
    labelcollisions = 0;
    memset(globalLabelTable, 0, sizeof(globalLabelTable));
}

void initAnonymousLabelTable(void) {
    memset(&anonymousRoot, 0, sizeof(anonymousRoot));
    anonymousCurrent = &anonymousRoot;
    an_return.defined = true;
}

label_t *lookupHashedLabel(const char *key, uint8_t hash, bool local, bool create) {
    label_t **bucket = hashBucket(hash);
    label_t *node = *bucket;
    while(node) {
        if(node->name[0] == key[0] && strcmp(node->name, key) == 0) return node;
        node = node->next;
    }
    if(!create) return NULL;
    size_t size = strlen(key) + 1;
    node = allocateMemory(sizeof(*node) + size, &labelmemsize);
    if(!node) return NULL;
    memcpy(node->name, key, size);
    node->local = local;
    node->defined = false;
    node->address = 0;
    node->next = *bucket;
    *bucket = node;
    return node;
}

void writeAnonymousLabel(uint24_t labelAddress) {
    anonymousCurrent->label.address = labelAddress;
    anonymousCurrent->label.scope = contentlevel;
    anonymousCurrent->label.defined = true;
}

bool insertLabel(const char *labelname, uint8_t len, uint24_t labelAddress, bool local){
    uint8_t index = hash256(labelname);
    label_t **bucket = hashBucket(index);
    label_t *tmp = *bucket, *tail = NULL;
    uint24_t collisions = 0;

    /* Retain the insertion slot while checking for an existing definition.
     * Forward references must keep their original record and address. */
    while(tmp != NULL) {
        if(tmp->name[0] == labelname[0] && strcmp(tmp->name, labelname) == 0) {
            if(tmp->defined) { error(message[ERROR_LABELDEFINED], "%s", labelname); return false; }
            tmp->address = labelAddress;
            tmp->local = local;
            tmp->defined = true;
            globalLabelCounter++;
            return true;
        }
        collisions++;
        tail = tmp;
        tmp = tmp->next;
    }

    tmp = allocateMemory(sizeof(*tmp) + len + 1, &labelmemsize);
    if(!tmp) return false;
    memcpy(tmp->name, labelname, len + 1);
    tmp->local = local;
    tmp->defined = true;
    tmp->address = labelAddress;
    tmp->next = NULL;
    if(tail) tail->next = tmp;
    else *bucket = tmp;
    labelcollisions += collisions;
    globalLabelCounter++;
    return true;
}

static uint8_t qualifyLocal(char *compound, const char *name) {
    const char *scope = currentcontentitem->labelscope[0] ? currentcontentitem->labelscope : currentcontentitem->name;
    if(!currentExpandedMacro) return strcompound(compound, scope, name);
    formatText(compound, MAXNAMELENGTH * 2 + 1, "%X%s%s", currentExpandedMacro->currentExpandID, scope, name);
    return strlen(compound);
}

bool insertLocalLabel(const char *name, uint24_t labelAddress) {
    char compound[MAXNAMELENGTH * 2 + 1];
    uint8_t len = qualifyLocal(compound, name);
    return insertLabel(compound, len, labelAddress, true);
}

static label_t *findLocalLabel(const char *name, bool create) {
    char compound[MAXNAMELENGTH * 2 + 1];
    qualifyLocal(compound, name);
    return lookupHashedLabel(compound, hash256(compound), true, create);
}

label_t *findLabel(const char *name, bool create) {
    if(name[0] == '@') {
        if(((TOLOWER(name[1]) == 'f') || (TOLOWER(name[1]) == 'n')) && name[2] == 0) {
            anonymousnode_t *node = nextAnonymous();
            if(node && node->label.defined && node->label.scope == contentlevel) {
                an_return.address = node->label.address;
                return &an_return;
            }
            return NULL;
        }
        if(((TOLOWER(name[1]) == 'b') || (TOLOWER(name[1]) == 'p')) && name[2] == 0) {
            if(anonymousCurrent->label.defined && anonymousCurrent->label.scope == contentlevel) {
                an_return.address = anonymousCurrent->label.address;
                return &an_return;
            }
            return NULL;
        }
        return findLocalLabel(name, create);
    }
    else return lookupHashedLabel(name, hash256(name), false, create);
}

void advanceAnonymousLabel(void) {
    if(currentline.label) {
        if(currentline.label[0] == '@') {
            if(currentline.label[1] == '@') {
                if(inConditionalSection != CONDITIONSTATE_FALSE) {
                    anonymousnode_t *node = nextAnonymous();
                    if(node) anonymousCurrent = node;
                }
            }
        }
    }
}

void definelabel(uint24_t num){
    size_t len;

    if(currentline.label == NULL) return;

    len = strlen(currentline.label);
    if(len > MAXNAMELENGTH) {
        error(message[ERROR_LABELTOOLONG], "%s", currentline.label);
        return;
    }

    if(relocate) num = relocateBaseAddress + (num - relocateOutputBaseAddress);
    if(currentline.label[0] == '@') {
        if(currentline.label[1] == '@') {
            if(currentExpandedMacro) {
                error(message[ERROR_MACRO_NOANONYMOUSLABELS],0);
                return;
            }
            writeAnonymousLabel(num);
            return;
        }
        if(insertLocalLabel(currentline.label, num) == false) {
            error(message[ERROR_CREATINGLABEL],0);
            return;
        }
        return;
    }
    if(currentline.label[0] == '$') {
        error(message[ERROR_INVALIDLABEL],"%s",currentline.label);
        return;
    }
    if(currentExpandedMacro) {
        error(message[ERROR_MACRO_NOGLOBALLABELS],0);
        return;
    }
    str2numOrLabel(currentline.label, len);
    if(!err_str2num) { // labels can't have a valid number format
        error(message[ERROR_INVALIDLABEL],"%s",currentline.label);
        return;
    }
    if(insertLabel(currentline.label, len, num, false) == false){
        error(message[ERROR_CREATINGLABEL],0);
        return;
    }

    if(currentline.label) {
        strcpy(currentcontentitem->labelscope, currentline.label);
    }

    return;
}