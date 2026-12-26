#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include "config.h"
#include "defines.h"
#include "listing.h"
#include "globals.h"
#include "utils.h"
#include "io.h"
#include "assemble.h"

// Local variables
char     _listLine[LINEBUFFERSIZE];
uint24_t _listAddress;
uint8_t  _listObjects[LISTING_OBJECTS_PER_LINE];
uint8_t  _listLineObjectCount;
uint24_t  _listLineNumber;
uint24_t _listSourceLineNumber;

static const char digits[] = "0123456789ABCDEF";
static char buffer[(LINEMAX * 2) + 1];

void listInit(void) {
    static const char header[] = "PC     Output      Line\n\r";
    ioWrite(FILE_LISTING, header, sizeof(header) - 1);
    _listLine[0] = 0;
}

void listStartLine(const char *line, unsigned int linenumber) {    
    strcpy(_listLine, line);
    trimRight(_listLine);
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
        memset(buffer, ' ', 7);
        char *p = buffer + 7;
        for(unsigned int i = 0; i < LISTING_OBJECTS_PER_LINE && number; i++, number--)
            p = putHexByte(p, value);
        *p++ = '\n';
        ioWrite(FILE_LISTING, buffer, p - buffer);
    }
}

// Build the complete row before writing it. Each write crosses into MOS.
void listPrintLine(void) {
    if(_listLineNumber == 0) sprintf(buffer, "%06X ", (unsigned int)_listAddress);
    else memset(buffer, ' ', 7);
    char *p = buffer + 7;
    for(unsigned int i = 0; i < _listLineObjectCount; i++)
        p = putHexByte(p, _listObjects[i]);
    size_t padding = 3 * (LISTING_OBJECTS_PER_LINE - _listLineObjectCount);
    memset(p, ' ', padding);
    p += padding;
    if(_listLineNumber == 0) {
        p += sprintf(p, "%04u", currentExpandedMacro ? macrolinenumber : _listSourceLineNumber);
        unsigned int i = 1;
        for(; i < contentlevel; i++) *p++ = '*';
        if(currentExpandedMacro) p += sprintf(p, "M%d ", macrolevel);
        else {
            memset(p, ' ', 3);
            p += 3;
        }
        for(; i < MAXPROCESSDEPTH; i++) *p++ = ' ';
        size_t length = strlen(_listLine);
        memcpy(p, _listLine, length);
        p += length;
    }
    *p++ = '\n';
    ioWrite(FILE_LISTING, buffer, p - buffer);
    _listLineObjectCount = 0;
    _listLineNumber++;
}

void listPrintComment(const char *src) {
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

// Update only the fixed object columns, never hex-looking source text.
static bool patchLine(char *p, char *end, uint24_t *offset) {
    bool changed = false;
    if(p < end && *p == '\r') p++; // header ends with LF CR
    if(end - p < 7 || p[6] != ' ') return false;
    for(unsigned int i = 0; i < 6; i++)
        if(p[i] != ' ' && !isxdigit((unsigned char)p[i])) return false;

    p += 7;
    for(unsigned int i = 0; i < LISTING_OBJECTS_PER_LINE && end - p >= 3; i++, p += 3) {
        if(!isxdigit((unsigned char)p[0]) || !isxdigit((unsigned char)p[1]) || p[2] != ' ') break;
        unsigned char byte = ioReadOutputByte((*offset)++);
        if(errorcount) break;
        if(p[0] != digits[byte >> 4] || p[1] != digits[byte & 15]) {
            p[0] = digits[byte >> 4];
            p[1] = digits[byte & 15];
            changed = true;
        }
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
    if(fflush(fh)) goto fail;
    for(;;) {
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
        for(char *p = block; p < end; ) {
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
