#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fixup.h"
#include "globals.h"
#include "utils.h"
#include "label.h"
#include "io.h"

/* Only forward expressions allocate records. Repeated data has one record.
 * Source buffers are never retained by a fixup. Context restores $, local and
 * macro scopes, anonymous-label position, and the original diagnostic location.
 */
struct fixup {
    fixup_t *next;
    const char *source;
    macro_t *macro;
    union { void *anonymous; label_t *symbol; } target;
    bool simple;
    uint24_t pc, offset, count, expansion;
    unsigned int line, macroline;
    uint8_t depth, kind, opcode;
    bool negative, attached;
    // Trailing storage after this record holds scope and expression for
    // compound fixups, or just the local spelling for simple fixups.
};
fixup_t *lastFixup;
bool expressionUnknown, resolvingFixups;
uint24_t fixupmemsize, fixupmempeak;
static fixup_t *first, *last;

/* Fixups share a lifetime. Keep their addresses stable in chunks and release
 * the chunks together, rather than inserting every record into libc's free
 * list. The union and rounded sizes also align records on host builds. */
#ifndef FIXUP_BLOCK_SIZE
#define FIXUP_BLOCK_SIZE 2048
#endif
typedef struct fixup_block {
    struct fixup_block *next;
    union { fixup_t alignment; char bytes[1]; } data;
} fixup_block_t;
struct fixup_alignment { char byte; fixup_t record; };
static fixup_block_t *blocks;
static char *blockcursor;
static size_t blockremaining;

static fixup_t *allocateFixup(size_t size) {
    const size_t alignment = offsetof(struct fixup_alignment, record);
    const size_t header = offsetof(fixup_block_t, data);
    fixup_t *result;
    size = ((size + alignment - 1) / alignment) * alignment;
    if(size > blockremaining) {
        size_t capacity = size > FIXUP_BLOCK_SIZE ? size : FIXUP_BLOCK_SIZE;
        fixup_block_t *block = NULL;
        /* A mostly empty chunk must not cause an otherwise avoidable OOM.
         * Try the preferred capacity silently, then use the normal error
         * handling for an allocation just large enough for this record. */
        if(capacity > size) block = malloc(header + capacity);
        if(block) fixupmemsize += header + capacity;
        else {
            capacity = size;
            block = allocateMemory(header + capacity, &fixupmemsize);
            if(!block) return NULL;
        }
        block->next = blocks;
        blocks = block;
        blockcursor = block->data.bytes;
        blockremaining = capacity;
    }
    result = (fixup_t *)blockcursor;
    blockcursor += size;
    blockremaining -= size;
    return result;
}

static fixup_t *capture(const char *expression, label_t *symbol) {
    // A global symbol owns its exact spelling until resolution. Local
    // names are qualified in the table, so keep their original spelling.
    bool reuse = symbol && *expression != '@';
    size_t scopeLength = symbol ? 0 : strlen(currentcontentitem->labelscope);
    size_t size = sizeof(fixup_t) + 1;
    if(!symbol) size += scopeLength + 1;
    if(!reuse) size += strlen(expression);
    fixup_t *f = allocateFixup(size);
    if(!f) return NULL;
    memset(f, 0, sizeof(*f));
    f->source = saveSourceName();
    if(!f->source) return NULL;
    f->macro = currentExpandedMacro;
    f->expansion = f->macro ? f->macro->currentExpandID : 0;
    f->simple = symbol != NULL;
    if(symbol) f->target.symbol = symbol;
    else f->target.anonymous = anonymousPosition();
    f->pc = relocate ? relocateBaseAddress + address - relocateOutputBaseAddress : address;
    f->line = currentcontentitem->currentlinenumber;
    f->macroline = macrolinenumber;
    f->depth = contentlevel;
    char *text = (char *)(f + 1);
    if(!symbol) {
        strcpy(text, currentcontentitem->labelscope);
        text += scopeLength + 1;
    }
    if(reuse) *text = 0;
    else strcpy(text, expression);
    if(last) last->next = f;
    else first = f;
    last = f;
    if(fixupmemsize > fixupmempeak) fixupmempeak = fixupmemsize;
    return f;
}

fixup_t *captureFixup(const char *expression) { return capture(expression, NULL); }
fixup_t *captureSymbolFixup(label_t *symbol, const char *name) { return capture(name, symbol); }

void negateFixup(fixup_t *f) { if(f) f->negative = true; }

void attachFixup(fixup_t *f, uint8_t kind, uint24_t count, uint8_t opcode) {
    attachFixupAt(f, kind, count, opcode, ioOutputPosition() + remaining_dsspaces);
}

void attachFixupAt(fixup_t *f, uint8_t kind, uint24_t count, uint8_t opcode, uint24_t offset) {
    if(!f) return;
    f->offset = offset;
    f->kind = kind;
    f->count = count;
    f->opcode = opcode;
    f->attached = true;
}

static void restoreContext(const fixup_t *f) {
    static contentitem_t context;
    currentcontentitem = &context;
    context.name = f->source;
    currentcontentitem->currentlinenumber = f->line;
    if(f->simple) currentcontentitem->labelscope[0] = 0;
    else strcpy(currentcontentitem->labelscope, (const char *)(f + 1));
    currentExpandedMacro = f->macro;
    if(f->macro) f->macro->currentExpandID = f->expansion;
    macrolinenumber = f->macroline;
    contentlevel = f->depth;
    if(!f->simple) restoreAnonymousPosition(f->target.anonymous);
    address = f->pc;
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int32_t resolveExpression(fixup_t *f, const char *source) {
    char expression[MACROLINEMAX + 1];
    restoreContext(f);
    strcpy(expression, source);
    return getExpressionValue(expression, REQUIRED_NOW);
}

// Keep the value behind a pointer: inlining these checks lets the eZ80
// compiler replace byte loads with expensive 32-bit shift helpers.
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static bool fixupOutOfRange(const int32_t *value, uint8_t width) {
    switch(width) {
        case 1: return OUTOFRANGE8(value);
        case 2: return OUTOFRANGE16(value);
        case 3: return OUTOFRANGE24(value);
        default: return false;
    }
}

// Once a fixup is resolved its count can hold an exclusive end offset.
// Link only completed records: the current record's next pointer must
// remain intact until the resolution loop advances. Blocks own the storage.
static fixup_t *rangeHead, *rangeTail;

static void addListingRange(fixup_t *f, uint24_t end) {
    if(rangeTail && f->offset <= rangeTail->count) {
        // Indexed BIT can capture the opcode before the preceding displacement.
        // A one-byte reversal cannot cross the gap to an earlier range.
        if(f->offset < rangeTail->offset) {
            if(rangeTail->offset - f->offset > 1) {
                // For larger reversals conservatively cover all earlier gaps.
                rangeHead->count = rangeTail->count;
                rangeTail = rangeHead;
            }
            if(f->offset < rangeTail->offset) rangeTail->offset = f->offset;
        }
        if(end > rangeTail->count) rangeTail->count = end;
        return;
    }
    if(rangeTail) rangeTail->next = f;
    else rangeHead = f;
    rangeTail = f;
    f->count = end;
}

bool nextListingRange(uint24_t *start, uint24_t *end) {
    if(!rangeHead) return false;
    *start = rangeHead->offset;
    *end = rangeHead->count;
    rangeHead = rangeHead == rangeTail ? NULL : rangeHead->next;
    return true;
}

void resolveFixups(void) {
    fixup_t *f;
    uint24_t savedAddress = address;
    bool savedRelocate = relocate;
    resolvingFixups = true;
    relocate = false; // pc already contains the relocated logical address
    for(f = first; f && !errorcount; f = f->next) {
        const char *expression = (const char *)(f + 1);
        int32_t value;
        uint24_t offset, count;
        uint8_t width;
        if(f->simple) {
            if(!*expression) expression = f->target.symbol->name;
            if(!f->target.symbol->defined) {
                restoreContext(f);
                error(message[ERROR_IDENTIFIER], "%s", expression);
                break;
            }
            value = f->target.symbol->address;
        }
        else {
            expression += strlen(expression) + 1;
            value = resolveExpression(f, expression);
        }
        if(errorcount) break;
        if(f->negative) value = -(int24_t)value;
        if(!f->attached) continue;
        width = f->kind;
#define FIX_ERROR(...) do { if(f->simple) restoreContext(f); error(__VA_ARGS__); } while(0)
#define FIX_WARNING(...) do { if(f->simple) restoreContext(f); warning(__VA_ARGS__); } while(0)
        switch(f->kind) {
            case FIX_DS:
                if(f->count && value != f->opcode)
                    FIX_WARNING(message[WARNING_UNSUPPORTED_INITIALIZER], "%s", expression);
                continue;
            case 1:
                if(!ignore_truncation_warnings && fixupOutOfRange(&value, 1)) {
                    if(f->simple) restoreContext(f);
                    validateRange8bit(&value, expression);
                }
                break;
            case 2:
                if(!ignore_truncation_warnings && fixupOutOfRange(&value, 2)) {
                    if(f->simple) restoreContext(f);
                    validateRange16bit(&value, expression);
                }
                break;
            case 3:
                if(!ignore_truncation_warnings && fixupOutOfRange(&value, 3)) {
                    if(f->simple) restoreContext(f);
                    validateRange24bit(&value, expression);
                }
                break;
            case 4: break;
            case FIX_REL:
                value -= f->pc + 2;
                if(value < -128 || value > 127) FIX_ERROR(message[ERROR_RELATIVEJUMPTOOLARGE], 0);
                width = 1;
                break;
            case FIX_DISP:
                value = (int24_t)value;
                if(value < -128 || value > 127) FIX_ERROR(message[ERROR_DISPLACEMENT_RANGE], "%d", value);
                width = 1;
                break;
            case FIX_BIT: {
                static const uint8_t bits[] = {0, 8, 16, 24, 32, 40, 48, 56};
                if(value < 0 || value > 7) { FIX_ERROR(message[ERROR_INVALIDBITNUMBER], "%s", expression); break; }
                value = f->opcode | bits[(uint8_t)value];
                width = 1;
                break;
            }
            case FIX_RST:
                if(value < 0 || value > 0x38 || (value & 7)) FIX_ERROR(message[ERROR_ILLEGALRESTARTADDRESS], "%s", expression);
                value = (uint8_t)value | f->opcode;
                width = 1;
                break;
            case FIX_IM: {
                static const uint8_t modes[] = {0, 0x10, 0x18};
                if(value < 0 || value > 2) FIX_ERROR(message[ERROR_ILLEGALINTERRUPTMODE], "%s", expression);
                else value = f->opcode | modes[(uint8_t)value];
                width = 1;
                break;
            }
        }
#undef FIX_ERROR
#undef FIX_WARNING
        if(errorcount) break;
        // Disk failures report immediately inside I/O; establish their context
        // only for spilled output. Resident patches cannot need file operations.
        if(f->simple && ioOutputPosition() > OUTPUT_BUFFERSIZE) restoreContext(f);
        offset = f->offset;
        count = f->count;
        while(count-- && !errorcount) {
            ioPatchValue(offset, &value, width);
            offset += width;
        }
        if(listing && offset > f->offset) addListingRange(f, offset);
    }
    address = savedAddress;
    relocate = savedRelocate;
    currentcontentitem = NULL;
    currentExpandedMacro = NULL;
    contentlevel = 0;
    resolvingFixups = false;
}

void freeFixups(void) {
    while(blocks) {
        fixup_block_t *next = blocks->next;
        free(blocks);
        blocks = next;
    }
    blockcursor = NULL;
    blockremaining = 0;
    rangeHead = rangeTail = NULL;
    first = last = lastFixup = NULL;
    fixupmemsize = 0;
}
