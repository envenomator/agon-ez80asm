#ifndef UTILS_H
#define UTILS_H

#include <string.h>
#include "config.h"
#include "defines.h"

/* Token parsers
 ***************
 *   Name                  - Ends on    - Literal transparent - String transparent
 *   -----------------------------------------------------------------------------
 *   getLabelToken()       - :/;/0      - No                  - No
 *   getMnemonicToken()    - ;/spaces/0 - No                  - No
 *   getDefineValueToken() - ;/,/=/0    - Yes                 - Yes
 * 
 */
uint8_t  getMnemonicToken(streamtoken_t *token, char *src);
uint8_t  getDefineValueToken(streamtoken_t *token, char *src);

// Source-line destinations need LINEBUFFERSIZE bytes (content, LF, zero).
char *saveSourceName(void);
char *extendContentLine(contentitem_t *ci);

// Advance over a complete, length-checked line. The bytes at lastline
// include the LF when present and need not be zero-terminated.
static inline uint24_t nextContentSpan(contentitem_t *ci) {
    char *start = ci->readptr;
    char *lf = memchr(start, '\n', ci->end - start);
    // Reuse the checked distance for both the copy and the next cursor.
    size_t len;
    if(lf && (len = lf - start) <= LINEMAX) len++; // include LF
    else {
        char *next = extendContentLine(ci);
        if(!next) return 0;
        start = ci->readptr; // refill may have moved the partial line
        len = next - start;
    }
    ci->lastline = start;
    ci->readptr = start + len;
    return len;
}

// Macro definitions always need a writable, terminated copy.
static inline uint24_t getnextContentLine(char *dst, contentitem_t *ci) {
    size_t len = nextContentSpan(ci);
    if(!len) return 0;
    memcpy(dst, ci->lastline, len);
    dst[len] = 0;
    return len;
}

uint24_t getlastContentLine(char *dst1, contentitem_t *ci);
uint24_t getnextMacroLine(char **ptr, char *dst);
char *   allocateString(const char *name, uint24_t *bytecounter);
void *   allocateMemory(size_t size, uint24_t *bytecounter);
uint8_t  strcompound(char *dest, const char *src1, const char *src2);
void     validateRange8bit(const int32_t *value, const char *name);
void     validateRange16bit(const int32_t *value, const char *name);
void     validateRange24bit(const int32_t *value, const char *name);
void     remove_ext (char* myStr, char extSep, char pathSep);
void     trimRight(char *str);
void     error(const char *msg, const char *contextformat, ...);
void     warning(const char *msg, const char *contextformat, ...);
void     colorPrintf(int color, const char *msg, ...);
int32_t  getExpressionValue(char *str, requiredResult_t requirement);
uint8_t  getEscapedChar(char c);
uint8_t  getLiteralValue(const char *string);
void     errorCPUtype(errormessage_t index);

#endif // UTILS_H

