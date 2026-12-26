#include <stdio.h>
#include "console.h"
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include "config.h"
#include "defines.h"
#include "listing.h"
#include "ctype_tab.h"
#include "globals.h"
#include "utils.h"
#include "io.h"
#include "fixup.h"

// Local variables
static size_t sourceLength;
char     _listLine[LINEBUFFERSIZE];
uint24_t _listAddress;
uint8_t  _listObjects[LISTING_OBJECTS_PER_LINE];
uint8_t  _listLineObjectCount;
uint24_t  _listLineNumber;
uint24_t _listSourceLineNumber;

// Index by byte to avoid per-digit shifts and masks.
#define HEX_ROW(h) h "0" h "1" h "2" h "3" h "4" h "5" h "6" h "7" \
                   h "8" h "9" h "A" h "B" h "C" h "D" h "E" h "F"
static const char hexPairs[] =
    HEX_ROW("0") HEX_ROW("1") HEX_ROW("2") HEX_ROW("3")
    HEX_ROW("4") HEX_ROW("5") HEX_ROW("6") HEX_ROW("7")
    HEX_ROW("8") HEX_ROW("9") HEX_ROW("A") HEX_ROW("B")
    HEX_ROW("C") HEX_ROW("D") HEX_ROW("E") HEX_ROW("F");
#undef HEX_ROW

static inline const char *hexPair(uint8_t value) {
    return hexPairs + 2 * (unsigned int)value;
}

static char buffer[(LINEMAX * 2) + 1];
static char *cursor = buffer;

static void flushRows(void) {
    if(cursor != buffer) ioWrite(FILE_LISTING, buffer, cursor - buffer);
    cursor = buffer;
}

static char *reserveRow(size_t length) {
    if(length > (size_t)(buffer + sizeof(buffer) - cursor)) flushRows();
    return cursor;
}

void listInit(void) {
    static const char header[] = "PC     Output      Line\n\r";
    memcpy(buffer, header, sizeof(header) - 1);
    cursor = buffer + sizeof(header) - 1;
    sourceLength = 0;
}

void listStartLine(const char *line, size_t length, unsigned int linenumber) {
    sourceLength = length;
    while(sourceLength && ISSPACE(line[sourceLength - 1])) sourceLength--;
    memcpy(_listLine, line, sourceLength);
    _listAddress = address;
    _listSourceLineNumber = currentExpandedMacro?_listSourceLineNumber:linenumber; // remember upstream linenumber during macro expansion
    _listLineObjectCount = 0;
    _listLineNumber = 0;
}

static char *putHexByte(char *p, uint8_t value) {
    memcpy(p, hexPair(value), 2);
    p += 2;
    *p++ = ' ';
    return p;
}

void listPrintDSLines(int number, int value) {
    while(number > 0) {
        char *row = reserveRow(8 + 3 * LISTING_OBJECTS_PER_LINE);
        memset(row, ' ', 7);
        char *p = row + 7;
        for(unsigned int i = 0; i < LISTING_OBJECTS_PER_LINE && number; i++, number--)
            p = putHexByte(p, value);
        *p++ = '\n';
        cursor = p;
    }
}

// Most line numbers are consecutive. Reformat on include/return, macro
// expansion or a change of width. Four digits is a minimum, not a limit.
static char *putLineNumber(char *p, unsigned int number) {
    static unsigned int previous;
    static char decimal[sizeof(unsigned int) * 3 + 1] = "0000";
    static uint8_t width = 4;
    if(number && number == previous + 1) {
        char *d = decimal + width;
        while(d > decimal && d[-1] == '9') *--d = '0';
        if(d > decimal) d[-1]++;
        else width = formatText(decimal, sizeof(decimal), "%04u", number);
    }
    else width = formatText(decimal, sizeof(decimal), "%04u", number);
    previous = number;
    memcpy(p, decimal, width);
    return p + width;
}

static inline void putAddress(char *row) {
    // A byte view avoids wide shifts on little-endian targets. The
    // constant probe lets the compiler select the layout at build time.
    static const uint24_t probe = 0x010203;
    const unsigned char *order = (const unsigned char *)&probe;
    if(order[0] == 3 && order[1] == 2 && order[2] == 1) {
        const unsigned char *bytes = (const unsigned char *)&_listAddress;
        memcpy(row, hexPair(bytes[2]), 2);
        memcpy(row + 2, hexPair(bytes[1]), 2);
        memcpy(row + 4, hexPair(bytes[0]), 2);
    }
    else {
        memcpy(row, hexPair((uint8_t)(_listAddress >> 16)), 2);
        memcpy(row + 2, hexPair((uint8_t)(_listAddress >> 8)), 2);
        memcpy(row + 4, hexPair((uint8_t)_listAddress), 2);
    }
}

// Use fixed column offsets for the standard four-byte layout. Avoid
// multiplying by three for every row on the eZ80.
static inline char *putObjects(char *p) {
#if LISTING_OBJECTS_PER_LINE == 4
    if(_listLineObjectCount < 4) memset(p, ' ', 12);
    if(_listLineObjectCount >= 1) putHexByte(p, _listObjects[0]);
    if(_listLineObjectCount >= 2) putHexByte(p + 3, _listObjects[1]);
    if(_listLineObjectCount >= 3) putHexByte(p + 6, _listObjects[2]);
    if(_listLineObjectCount >= 4) putHexByte(p + 9, _listObjects[3]);
    p += 12;
#else
    char *end = p + 3 * LISTING_OBJECTS_PER_LINE;
    const uint8_t *object = _listObjects;
    const uint8_t *limit = object + _listLineObjectCount;
    while(object < limit) p = putHexByte(p, *object++);
    if(p < end) memset(p, ' ', end - p);
    p = end;
#endif
    return p;
}

// Reserve the full row before appending, including address, object columns,
// line number (up to 10 digits), nesting markers and LF.
void listPrintLine(void) {
    size_t columns = 7 + 3 * LISTING_OBJECTS_PER_LINE + 1;
    char *row = reserveRow(_listLineNumber ? columns :
                           columns + sizeof(unsigned int) * 3 + MAXPROCESSDEPTH + 3 + sourceLength);
    if(_listLineNumber == 0) {
        putAddress(row);
        row[6] = ' ';
    }
    else memset(row, ' ', 7);
    char *p = putObjects(row + 7);
    if(_listLineNumber == 0) {
        p = putLineNumber(p, currentExpandedMacro ? macrolinenumber : _listSourceLineNumber);
        if(!currentExpandedMacro) {
            memset(p, ' ', MAXPROCESSDEPTH + 2);
            if(contentlevel > 1) memset(p, '*', contentlevel - 1);
            p += MAXPROCESSDEPTH + 2;
        }
        else {
            unsigned int i = 1;
            for(; i < contentlevel; i++) *p++ = '*';
            if(macrolevel < 10) {
                *p++ = 'M';
                *p++ = '0' + macrolevel;
                *p++ = ' ';
            }
            else p += formatText(p, sizeof("M255 "), "M%d ", macrolevel);
            for(; i < MAXPROCESSDEPTH; i++) *p++ = ' ';
        }
        memcpy(p, _listLine, sourceLength);
        p += sourceLength;
    }
    *p++ = '\n';
    cursor = p;
    _listLineObjectCount = 0;
    _listLineNumber++;
}

void listPrintComment(const char *src) {
    flushRows();
    int length = formatText(buffer, sizeof(buffer), "                       M%d %s\n", macrolevel, src);
    ioWrite(FILE_LISTING, buffer, length);
}

void listEndLine(void) {
    if(_listLineNumber == 0) listPrintLine(); // unfinished first line
    if((_listLineNumber) && (_listLineObjectCount)) listPrintLine(); // unfinished last line
}

void listEmit8bit(uint8_t value) {
    if(_listLineObjectCount == LISTING_OBJECTS_PER_LINE) {
        listPrintLine();
    }
    _listObjects[_listLineObjectCount++] = value; 
}

// A window can start or end partway through a listing row. Leave
// incomplete rows for the next chunk or listEndLine().
void listEmitBlock(const uint8_t *src, uint24_t size, uint8_t width) {
    while(size) {
        if(_listLineObjectCount == LISTING_OBJECTS_PER_LINE) listPrintLine();
        uint8_t n = LISTING_OBJECTS_PER_LINE - _listLineObjectCount;
        if(n > size) n = size;
        memcpy(_listObjects + _listLineObjectCount, src, n);
        _listLineObjectCount += n;
        src += n;
        size -= n;
        if(!size) break;
        listPrintLine();

        // When each continuation repeats a whole number of units, render
        // it once. BLKP normally rotates the pattern across rows.
        if(size >= LISTING_OBJECTS_PER_LINE && LISTING_OBJECTS_PER_LINE % width == 0) {
            char row[7 + 3 * LISTING_OBJECTS_PER_LINE + 1];
            memset(row, ' ', 7);
            char *p = row + 7;
            for(uint8_t i = 0; i < LISTING_OBJECTS_PER_LINE; i++) p = putHexByte(p, src[i]);
            *p = '\n';
            uint24_t rows = size / LISTING_OBJECTS_PER_LINE;
            src += rows * LISTING_OBJECTS_PER_LINE;
            size -= rows * LISTING_OBJECTS_PER_LINE;
            _listLineNumber += rows;
            while(rows--) {
                if((size_t)(buffer + sizeof(buffer) - cursor) < sizeof(row)) flushRows();
                memcpy(cursor, row, sizeof(row));
                cursor += sizeof(row);
            }
        }
    }
}

// Half-open binary offsets. A zero end means no corrections remain.
static uint24_t patchStart, patchEnd;

// Update only the fixed object columns, never hex-looking source text.
static bool patchLine(char *p, char *end, uint24_t *offset) {
    bool changed = false;
    if(p < end && *p == '\r') p++; // header ends with LF CR
    // Header and macro comments have no hex byte followed by a space here.
    if((size_t)(end - p) < 10 || p[6] != ' ' || p[7] == ' ' || p[9] != ' ') return false;
    p += 7;
    // Source rows pad unused columns with spaces. Continuations may
    // end immediately after the last byte, so check the row length first.
    uint24_t pos = *offset;
#if LISTING_OBJECTS_PER_LINE == 4
    if((size_t)(end - p) >= 12 && p[9] != ' ') *offset += 4;
    else if((size_t)(end - p) >= 9 && p[6] != ' ') *offset += 3;
    else if((size_t)(end - p) >= 6 && p[3] != ' ') *offset += 2;
    else (*offset)++;
#else
    char *column = p;
    for(unsigned int i = 0; i < LISTING_OBJECTS_PER_LINE && (size_t)(end - column) >= 3; i++, column += 3) {
        if(column[0] == ' ' || column[2] != ' ') break;
        (*offset)++;
    }
#endif
    if(*offset <= patchStart) return false;
    while(pos < *offset) {
        if(pos >= patchStart) {
            unsigned char byte = ioReadOutputByte(pos);
            if(errorcount) break;
            const char *pair = hexPair(byte);
            if(p[0] != pair[0] || p[1] != pair[1]) {
                memcpy(p, pair, 2);
                changed = true;
            }
            if(pos + 1 == patchEnd && !nextListingRange(&patchStart, &patchEnd)) {
                patchEnd = 0;
                break;
            }
        }
        pos++;
        p += 3;
    }
    return changed;
}

// MOS ftell can report zero after successful reads. Track the physical byte
// position in the binary listing independently of the object-code offset.
void listFinish(void) {
    FILE *fh = filehandle[FILE_LISTING];
    // This temporary buffer is used only after all input buffers are released.
    char block[4096 + 1];
    long position = 0;
    uint24_t offset = 0;
    flushRows();
    // With no deferred values the spool already contains the final bytes.
    if(errorcount) return;
    if(!nextListingRange(&patchStart, &patchEnd)) {
        if(!consolelist_enabled) return;
        patchEnd = 0;
    }
    if(fflush(fh)) goto fail;
    // Console output still needs the entire listing, including the tail.
    while(patchEnd || consolelist_enabled) {
        if(fseek(fh, position, SEEK_SET)) goto fail;
        size_t got = fread(block, 1, sizeof(block) - 1, fh);
        if(ferror(fh) || (got < sizeof(block) - 1 && !feof(fh))) goto fail;
        if(!got) break;

        // Leave an incomplete row for the next read. Every generated row
        // fits in a block, including the longest source and macro lines.
        size_t used = got;
        if(got == sizeof(block) - 1) {
            while(used && block[used - 1] != '\n') used--;
            if(!used) goto fail;
        }
        bool changed = false;
        char *end = block + used;
        for(char *p = block; patchEnd && p < end; ) {
            char *lf = memchr(p, '\n', end - p);
            if(patchLine(p, lf ? lf : end, &offset)) changed = true;
            if(errorcount) return;
            if(!lf) break;
            p = lf + 1;
        }
        if(consolelist_enabled) {
            *end = 0;
            printText("%s", block);
        }
        if(changed && (fseek(fh, position, SEEK_SET) || fwrite(block, 1, used, fh) != used))
            goto fail;
        position += used;
        if(got < sizeof(block) - 1) break;
    }
    return;
fail:
    error(message[ERROR_FILEIO], "%s", filename[FILE_LISTING]);
}
