#include <stdio.h>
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

static const char digits[] = "0123456789ABCDEF";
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

void listStartLine(const char *line, unsigned int linenumber) {    
    sourceLength = strlen(line);
    while(sourceLength && ISSPACE(line[sourceLength - 1])) sourceLength--;
    memcpy(_listLine, line, sourceLength);
    _listAddress = address;
    _listSourceLineNumber = currentExpandedMacro?_listSourceLineNumber:linenumber; // remember upstream linenumber during macro expansion
    _listLineObjectCount = 0;
    _listLineNumber = 0;
}

static char *putHexByte(char *p, uint8_t value) {
    *p++ = digits[value >> 4];
    *p++ = digits[value & 15];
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
        else width = sprintf(decimal, "%04u", number);
    }
    else width = sprintf(decimal, "%04u", number);
    previous = number;
    memcpy(p, decimal, width);
    return p + width;
}

// Reserve the full row before appending, including address, object columns,
// line number (up to 10 digits), nesting markers and LF.
void listPrintLine(void) {
    size_t columns = 7 + 3 * LISTING_OBJECTS_PER_LINE + 1;
    char *row = reserveRow(_listLineNumber ? columns :
                           columns + sizeof(unsigned int) * 3 + MAXPROCESSDEPTH + 3 + sourceLength);
    if(_listLineNumber == 0) {
        row[0] = digits[(_listAddress >> 20) & 15];
        row[1] = digits[(_listAddress >> 16) & 15];
        row[2] = digits[(_listAddress >> 12) & 15];
        row[3] = digits[(_listAddress >> 8) & 15];
        row[4] = digits[(_listAddress >> 4) & 15];
        row[5] = digits[_listAddress & 15];
        row[6] = ' ';
    }
    else memset(row, ' ', 7);
    char *p = row + 7;
    for(unsigned int i = 0; i < _listLineObjectCount; i++)
        p = putHexByte(p, _listObjects[i]);
    size_t padding = 3 * (LISTING_OBJECTS_PER_LINE - _listLineObjectCount);
    memset(p, ' ', padding);
    p += padding;
    if(_listLineNumber == 0) {
        p = putLineNumber(p, currentExpandedMacro ? macrolinenumber : _listSourceLineNumber);
        unsigned int i = 1;
        for(; i < contentlevel; i++) *p++ = '*';
        if(currentExpandedMacro) p += sprintf(p, "M%d ", macrolevel);
        else {
            memset(p, ' ', 3);
            p += 3;
        }
        for(; i < MAXPROCESSDEPTH; i++) *p++ = ' ';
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
    int length = sprintf(buffer, "                       M%d %s\n", macrolevel, src);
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

// Half-open binary offsets. A zero end means no corrections remain.
static uint24_t patchStart, patchEnd;

// Update only the fixed object columns, never hex-looking source text.
static bool patchLine(char *p, char *end, uint24_t *offset) {
    bool changed = false;
    if(p < end && *p == '\r') p++; // header ends with LF CR
    // Header and macro comments have no hex byte followed by a space here.
    if(end - p < 10 || p[6] != ' ' || p[7] == ' ' || p[9] != ' ') return false;
    p += 7;
    // Source rows pad unused columns with spaces. Continuations may
    // end immediately after the last byte, so check the row length first.
    uint24_t pos = *offset;
#if LISTING_OBJECTS_PER_LINE == 4
    if(end - p >= 12 && p[9] != ' ') *offset += 4;
    else if(end - p >= 9 && p[6] != ' ') *offset += 3;
    else if(end - p >= 6 && p[3] != ' ') *offset += 2;
    else (*offset)++;
#else
    char *column = p;
    for(unsigned int i = 0; i < LISTING_OBJECTS_PER_LINE && end - column >= 3; i++, column += 3) {
        if(column[0] == ' ' || column[2] != ' ') break;
        (*offset)++;
    }
#endif
    if(*offset <= patchStart) return false;
    while(pos < *offset) {
        if(pos >= patchStart) {
            unsigned char byte = ioReadOutputByte(pos);
            if(errorcount) break;
            if(p[0] != digits[byte >> 4] || p[1] != digits[byte & 15]) {
                p[0] = digits[byte >> 4];
                p[1] = digits[byte & 15];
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
            printf("%s", block);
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
