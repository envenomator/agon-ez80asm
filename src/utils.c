#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <stdarg.h>
#include "ctype_tab.h"
#include "defines.h"
#include "globals.h"
#include "console.h"
#include "utils.h"
#include "str2num.h"
#include "label.h"
#include "hash.h"
#include "instruction.h"
#include "io.h"
#include "assemble.h"
#include "fixup.h"

// memory allocate size bytes, raise error if not available
void *allocateMemory(size_t size, uint24_t *bytecounter) {
    void *ptr = malloc(size);
    if(ptr == NULL) {
        error(message[ERROR_MEMORY],0);
        return NULL;
    }
    *bytecounter += size;
    return ptr;
}

// memory allocate a string, copy content and return pointer, or NULL if no memory
char *allocateString(const char *name, uint24_t *bytecounter) {
    char *ptr = (char *)allocateMemory(strlen(name) + 1, bytecounter);
    if(ptr) {
        strcpy(ptr, name);
    }
    return ptr;
}

// return a base filename, stripping the given extension from it
void remove_ext (char* myStr, char extSep, char pathSep) {
    char *lastExt, *lastPath;
    // Error checks.
    if (myStr == NULL) return;
    // Find the relevant characters.
    lastExt = strrchr (myStr, extSep);
    lastPath = (pathSep == 0) ? NULL : strrchr (myStr, pathSep);
    // If it has an extension separator.
    if (lastExt != NULL) {
        // and it's to the right of the path separator.
        if (lastPath != NULL) {
            if (lastPath < lastExt) {
                // then remove it.
                *lastExt = '\0';
            }
        } else {
            // Has extension separator with no path separator.
            *lastExt = '\0';
        }
    }
}

void displayerror(const char *msg, const char *context, errorlevel_t level) {
    contentitem_t *ci = currentcontentitem;

    if(level == LEVEL_WARNING) {
        vdp_set_text_colour(YELLOW);
    }
    else {
        vdp_set_text_colour(RED);
    }

    if((errorcount == 1) || (level == LEVEL_WARNING)) {
        if(ci) {
            if(currentExpandedMacro) {
                printText("Macro [%s] in \"%s\" line %d - ",currentExpandedMacro->name, currentExpandedMacro->originfilename, currentExpandedMacro->originlinenumber+macrolinenumber);
            }
            else {
                printText("File \"%s\" line %d - ", ci->name, ci->currentlinenumber);
            }
        }
        printText("%s", msg);
        if(strlen(context)) {
            if(level == LEVEL_WARNING)
                vdp_set_text_colour(BRIGHT_WHITE);
            else
                vdp_set_text_colour(YELLOW);
            printText(" \'%s\'", context);
        }
        printText("\n");
    }
    vdp_set_text_colour(BRIGHT_WHITE);
}

void error(const char *msg, const char *contextformat, ...) {
    char context[LINEMAX+1];

    if(contextformat) {
        va_list args;
        va_start(args, contextformat);
        formatArgs(context, sizeof(context), contextformat, args);
        va_end(args);
    }
    else context[0] = 0;

    errorcount++;
    errorreportlevel = contentlevel;

    displayerror(msg, context, LEVEL_ERROR);
}

void colorPrintf(int color, const char *msg, ...) {
    vdp_set_text_colour(color);
    va_list args;
    va_start(args, msg);
    formatArgs(NULL, 0, msg, args);
    va_end(args);
    vdp_set_text_colour(BRIGHT_WHITE);
}

void warning(const char *msg, const char *contextformat, ...) {
    char context[LINEMAX+1];

    if(contextformat) {
        va_list args;
        va_start(args, contextformat);
        formatArgs(context, sizeof(context), contextformat, args);
        va_end(args);
    }
    else context[0] = 0;

    issue_warning = true;

    displayerror(msg, context, LEVEL_WARNING);
}

void trimRight(char *str) {
    while(*str) str++;
    str--;
    while(ISSPACE(*str)) str--;
    str++;
    *str = 0;
}

// fill the streamtoken_t object, according to the stream
// returns the number of Mnemonic characters found, or 0 if none
uint8_t getMnemonicToken(streamtoken_t *token, char *src) {
    uint8_t length = 0;

    // skip leading space
    while(ISSPACE(*src)) src++;
    if(*src == 0) {
        memset(token, 0, sizeof(streamtoken_t));
        return 0;
    }
    token->start = src;
    while(!ISMNEMONICEND(*src)) {
        length++;
        src++;
    }
    token->terminator = *src;
    if(*src) token->next = src+1;
    else token->next = src;

    *src = 0; // terminate stream
    return length;
}

// Returns a bracketed token
// Example '[token]' -> returns 'token'0
// Assumes start on the '[' character
// Ends the token string in the stream on the matching ']' character, by zeroing it
uint8_t getBracketToken(streamtoken_t *token, char *src) {
    uint8_t length = 0;
    uint8_t opencount = 1;

    token->start = src+1;
    src++;
    while(*src) {
        if(*src == '[') opencount++;
        if(*src == ']') opencount--;
        if(opencount == 0) {
            token->next = src+1;
            if(length) *src = 0;
            break;
        }
        src++;
        length++;
    }
    if(opencount) return 0;
    else return length;
}

uint8_t getDefineValueToken(streamtoken_t *token, char *src) {
    while(ISSPACE(*src)) src++;
    if(!*src) {
        memset(token, 0, sizeof(*token));
        return 0;
    }
    token->start = src;

    // Only the leading string, literal or parenthesis protects separators.
    if(*src == '"') {
        src++;
        while(*src && *src != '"') {
            if(*src == '\\' && src[1]) src++;
            src++;
        }
        if(*src) src++;
        else error(message[ERROR_STRING_NOTTERMINATED],0);
    }
    else if(*src == '\'') {
        src++;
        while(*src && *src != '\'') src++;
        if(*src) {
            src++;
            if(*src == '\'') src++;
        }
    }
    else if(*src == '(') {
        while(*src && *src != ')') src++;
    }
    while(*src && *src != ';' && *src != ',' && *src != '=') src++;
    uint8_t length = (uint8_t)(src - token->start);
    token->terminator = *src;
    if(*src) token->next = src+1;
    else token->next = src;

    if(length) {
        *src-- = 0; // terminate early and revert one character
        while(ISSPACE(*src)) { // remove trailing space(s)
            *src-- = 0; // terminate on trailing spaces
            if(length-- == 0) break;
        }
    }
    return length;
}

// These take the value by address, not by value. The range macros read the
// bytes of the word, and given a value it is holding in registers the compiler
// will happily produce those bytes with 32-bit shifts -- library calls, the
// very thing the macro exists to avoid. Given an address it has to load them.
void validateRange8bit(const int32_t *value, const char *name) {
    if(!(ignore_truncation_warnings)) {
        if(OUTOFRANGE8(value)) {
            warning(message[WARNING_TRUNCATED_8BIT],"%s",name);
        }
    }
}

void validateRange16bit(const int32_t *value, const char *name) {
    if(!(ignore_truncation_warnings)) {
        if(OUTOFRANGE16(value)) {
            warning(message[WARNING_TRUNCATED_16BIT],"%s",name);
        }
    }
}

void validateRange24bit(const int32_t *value, const char *name) {
    if(!(ignore_truncation_warnings)) {
        if(OUTOFRANGE24(value)) {
            warning(message[WARNING_TRUNCATED_24BIT],"%s",name);
        }
    }
}

// Returns the value of an escaped character \c, or 255 if illegal
uint8_t getEscapedChar(char c) {
    switch(c) {
        case 'a':
            return(0x07); // Alert, beep
        case 'b':
            return(0x08); // Backspace
        case 'e':
            return(0x1b); // Escape
        case 'f':
            return(0x0c); // Formfeed
        case 'n':
            return(0x0a); // Newline
        case 'r':
            return(0x0d); // Carriage return
        case 't':
            return(0x09); // Horizontab tab
        case 'v':
            return(0x0b); // Vertical tab
        case '\\':
            return('\\'); // Backslash
        case '\'':
            return('\''); // Single quotation mark
        case '\"':
            return('\"'); // Double quotation mark
        case '?':
            return('?');  // Question mark
        default:
            return(0xff);
    }
}

// Get the ascii value from a single 'x' token.
uint8_t getLiteralValue(const char *string) {

    uint8_t len = strlen(string);
    if((len == 3) && (string[2] == '\'')) {
        return string[1];
    }

    if((len == 4) && (string[1] == '\\') && (string[3] == '\'')) {
        uint8_t c = getEscapedChar(string[2]);
        if(c == 0xff) {
            error(message[ERROR_ILLEGAL_ESCAPELITERAL],0);
            return 0;
        }
        return c;
    }

    error(message[ERROR_ASCIIFORMAT],0);
    return 0;
}

// Valid numbers cannot be label definitions. Only search on a conversion miss.
int32_t resolveNumber(char *str, uint8_t length, requiredResult_t requirement) {
    if(*str != '\'') {
        int32_t number = str2numOrLabel(str, length ? length : strlen(str));
        if(!err_str2num) return number;
    }
    label_t *lbl = findLabel(str, false);
    if(lbl && lbl->defined) return lbl->address;
    if(*str == '\'') return getLiteralValue(str);
    if(requirement == ALLOW_FORWARD && !resolvingFixups) expressionUnknown = true;
    else error(message[ERROR_IDENTIFIER], "%s", str);
    return 0;
}

// copy a literal token from a string to a destination string
// with up to 4 characters, according to the literal specification
// 'x'  - value of character x
// '\'  - value of '\' character, this is a special
// '\x' - value of escaped x character
// '\'' - value of ' character, this is a special
//
// no spaces are allowed in the literal
//
// partial literal characters in the correct position are copied, with a shorter
// destination string length
uint8_t copyLiteralToken(const char *from, char *to) {
    uint8_t len, n;

    if(from == 0) len = 0;
    else {
        if(from[1] == 0) len = 1;
        else {
            if(from[1] == '\\') { // escaped
                if(from[2] == 0) len = 2; // error - just two characters
                else {
                    if(from[2] == '\'') {
                        if(from[3] == '\'') len = 4; // special 4 '\''
                        else len = 3;
                        // combining two cases
                        // if(from[3] == 0) len = 3; // error
                        // else len = 3; // '\'
                    } 
                    else {
                        if(from[3] == 0) len = 3;
                        else len = 4; // '\x'
                    }
                }
            }
            else {
                if(from[2] == 0) len = 2; // error - just two characters
                else len = 3; // regular 'x'
            }
        }
    }
    n = len;
    while(n--) *to++ = *from++;
    *to = 0;
    return len;
}

// Gets the value from an expression, possible consisting of values, labels and operators
static int32_t evaluateExpression(char *str, requiredResult_t requirement);

// Recognize exactly two terms. Validate the entire expression before
// resolving either symbol so a miss can still use the full evaluator.
static bool simpleArithmetic(char *start, char *end, uint24_t number, bool known, requiredResult_t requirement, int32_t *value) {
    if(!end) return false;
    bool literal = *start == '\'';
    if(literal) {
        if(!start[1] || start[2] != '\'') return false;
        end = start + 3;
    }
    else if(start == end || *start == '[' || ISOPERATOR(*start) ||
            (size_t)(end - start) > MAXNAMELENGTH) return false;

    char *p = end;
    while(ISSPACE(*p)) p++;
    char op = *p;
    if(op != '+' && op != '-') return false;
    p++;
    while(ISSPACE(*p)) p++;
    if(!*p || ISOPERATOR(*p) || *p == '[' || *p == '\'') return false;
    char *rhs = p;
    while(!ISEXPRESSIONEND(*p)) p++;
    if(*p || p == rhs || (size_t)(p - rhs) > MAXNAMELENGTH) return false;

    int32_t left;
    if(literal) left = (uint8_t)start[1];
    else if(known) left = number;
    else {
        char saved = *end;
        *end = 0;
        left = resolveNumber(start, end - start, requirement);
        *end = saved;
    }
    int32_t right;
    uint8_t digit = (uint8_t)(*rhs - '0');
    if(digit <= 9 && !rhs[1]) right = digit;
    else if(digit <= 9 && (uint8_t)(rhs[1] - '0') <= 9 && !rhs[2])
        right = digit * 10 + (rhs[1] - '0');
    else right = resolveNumber(rhs, p - rhs, requirement);
    if(expressionUnknown) *value = 0;
    else *value = op == '+' ? (uint32_t)left + right : (uint32_t)left - right;
    return true;
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int32_t deferredExpression(char *str, requiredResult_t requirement, char *end, bool known, int32_t value) {
    lastFixup = NULL;
    expressionUnknown = false;
    if(!simpleArithmetic(str, end, value, known, requirement, &value))
        value = evaluateExpression(str, requirement);
    if(expressionUnknown && !errorcount) {
        lastFixup = captureFixup(str);
        return 0;
    }
    return value;
}

/* Single tokens bypass the operator loop and can bind directly to a symbol.
 * Reuse the token boundary for simple sums and differences. */
int32_t getExpressionValue(char *str, requiredResult_t requirement) {
    char *start = str, *end, *tail;
    char terminator;
    label_t *symbol;
    int32_t value;
    lastFixup = NULL;
    expressionUnknown = false;
    while(ISSPACE(*start)) start++;
    // A complete one- or two-digit decimal needs no token scan.
    uint8_t digit = (uint8_t)(start[0] - '0');
    if(digit <= 9) {
        if(!start[1]) return digit;
        uint8_t second = (uint8_t)(start[1] - '0');
        if(second <= 9 && !start[2]) return digit * 10 + second;
        if(digit == 0) {
            // Reuse a scanned hex term only when it fits in 24 bits.
            // Longer values require the full 32-bit conversion.
            char *digits = start + 2;
            char *p = digits;
            uint24_t n = 0;
            if((start[1] | 0x20) == 'x') {
                n = scanHexDigits(&p);
                if(p != digits && (size_t)(p - digits) <= 6) {
                    if(!*p) return n;
                    if(*p == '+' || *p == '-' || ISSPACE(*p))
                        return deferredExpression(start, requirement, p, true, n);
                }
            }
            else if((start[1] | 0x20) == 'b') {
                n = scanBinaryDigits(&p);
                if(!*p && p != digits && (size_t)(p - digits) <= 24) return n;
            }
        }
    }
    if(*start == '\'' && start[1] && start[2] == '\'' && !start[3])
        return resolveNumber(start, 3, requirement);
    // Hash the original spelling while finding the token boundary.
    // Local names still need qualification and anonymous-label handling.
    uint8_t hash = 0;
    end = start;
    while(!ISEXPRESSIONEND(*end)) hash = pearson[hash ^ (uint8_t)*end++];
    if(*end) {
        tail = end;
        while(ISSPACE(*tail)) tail++;
        if(*tail) return deferredExpression(start, requirement, end, false, 0);
    }
    if(end == start || (size_t)(end - start) > MAXNAMELENGTH || *start == '\'' || *start == '[')
        return deferredExpression(str, requirement, NULL, false, 0);
    terminator = *end;
    *end = 0;
    // Decimal digits and the $, # and % prefixes are all at or below
    // '9'. Only a hexadecimal suffix can make a letter-led token numeric.
    if((uint8_t)*start <= '9' || (end[-1] | 0x20) == 'h') {
        value = str2numOrLabel(start, end - start);
        if(!err_str2num) { *end = terminator; return value; }
    }
    else err_str2num = true;
    bool forward = requirement == ALLOW_FORWARD && !resolvingFixups;
    symbol = *start == '@' ? findLabel(start, forward) : lookupHashedLabel(start, hash, false, forward);
    if(symbol && symbol->defined) {
        *end = terminator;
        return symbol->address;
    }
    if(forward && symbol) {
        lastFixup = captureSymbolFixup(symbol, start);
        expressionUnknown = true;
        *end = terminator;
        return 0;
    }
    *end = terminator;
    return deferredExpression(str, requirement, NULL, false, 0);
}

static int32_t evaluateExpression(char *str, requiredResult_t requirement) {
    uint8_t tmplength;
    streamtoken_t token;
    char buffer[5]; // at most four bytes plus the literal terminator
    char *errptr;
    char operator, unaryoperator;
    int32_t tmp = 0;
    int32_t total = 0;
    getValueState_t state;

    while(ISSPACE(*str)) str++; // eat all spaces
    errptr = str;

    operator = 0; // first implicit operator
    unaryoperator = 0;
    state = START;

/*  State machine
 *
 *  [START] -num-> [NUMBER] - string ends -> [return total]
 *   ^    |          ^   |
 *   |  op\          |   |
 *   |     ---> [UNARY]  |
 *   \                   /
 *    --------<- [OP] <--
 */
    while(true) {
        switch(state) {
            case UNARY:
                unaryoperator = *str++;
                while(ISSPACE(*str)) str++; // eat all spaces
                if(*str == 0) {
                    error(message[ERROR_MISSINGLABELORNUMBER],"%s",errptr);
                    return 0;
                }
                if(ISOPERATOR(*str)) {
                    error(message[ERROR_UNARYOPERATOR],0);
                    return 0;
                }
                state = NUMBER;
                break;
            case OP:
                if((*str == '<') || (*str == '>')) {                
                    if(*(str+1) != *str) {
                        error(message[ERROR_OPERATOR], 0);
                        return 0;
                    }
                    str++; // advance the double operator
                }
                unaryoperator = 0;
                operator = *str++;
                if(!ISBINARYOPERATOR(operator)) { // illegal operator
                    error(message[ERROR_OPERATOR], "%c", operator);
                    return 0;
                }
                while(ISSPACE(*str)) str++; // eat all spaces
                if(*str == 0) {
                    error(message[ERROR_MISSINGLABELORNUMBER],"%s",errptr);
                    return 0;
                }
                if(ISNEVERUNARY(*str)) { // illegal unary
                    error(message[ERROR_UNARYOPERATOR], 0);
                    return 0;
                }
                state = START;
                // implicit fall-through for performance
            case START:
                if(ISOPERATOR(*str)) {
                    if((*str == '-') || (*str == '~') || (*str == '+')) {
                        state = UNARY;
                        break;
                    }
                    else {
                        error(message[ERROR_UNARYOPERATOR],0);
                        return 0;
                    }
                }
                else state = NUMBER;
                // implicit fall-through for performance
            case NUMBER:
                switch(*str) {
                    case '\'':
                        tmplength = copyLiteralToken(str, buffer);
                        str += tmplength;
                        tmp = resolveNumber(buffer, tmplength, requirement);
                        break;
                    case '[':
                        if(getBracketToken(&token, str) == 0) {
                            error(message[ERROR_BRACKETFORMAT],0);
                            return 0;
                        }
                        tmp = evaluateExpression(token.start, requirement);
                        token.next[-1] = ']'; // keep the expression intact for forward fixups
                        str = token.next;
                        break;
                    default: {
                        char *start = str;
                        while(!ISEXPRESSIONEND(*str)) str++;
                        char delimiter = *str;
                        *str = 0;
                        tmp = resolveNumber(start, str - start, requirement);
                        *str = delimiter;
                        break;
                    }
                }
                
                if(unaryoperator) {
                    if(unaryoperator == '-') tmp = -tmp;
                    if(unaryoperator == '~') tmp = ~tmp;
                }

                // Still validate syntax, but never calculate with unresolved values.
                if(!expressionUnknown) switch(operator) {
                    case 0:
                    case '+': total += tmp; break;
                    case '-': total -= tmp; break;
                    case '*': total *= tmp; break;
                    case '<': total = total << tmp; break;
                    case '>': total = total >> tmp; break;
                    case '&': total = total & tmp;  break;
                    case '|': total = total | tmp;  break;
                    case '^': total = total ^ tmp;  break;
                    case '~': total = total + ~tmp; break;
                    case '/':
                        if(!tmp) { error("Division by zero", 0); return 0; }
                        total = total / tmp; break;
                    default:
                        error(message[ERROR_OPERATOR],"%c",operator);
                        return 0;
                }
                // operation complete, reset operators 
                operator = 0;
                unaryoperator = 0;

                while(ISSPACE(*str)) str++; // eat all spaces
                if(*str) state = OP;
                else return total;
                break;
        }
    }
    return total;
}

// efficient strcpy/strcat compound function
uint8_t strcompound(char *dest, const char *src1, const char *src2) {
    uint8_t len = 0;

    while(*src1) {
        *dest++ = *src1++;
        len++;
    }
    while(*src2) {
        *dest++ = *src2++;
        len++;
    }
    *dest = 0;
    return len;
}

// Get the next line from a buffer, pointed to by *ptr
// The stringpointer *ptr will update after each line
uint24_t getnextMacroLine(char **ptr, char *dst) {
    char *_nextline_ptr = *ptr;
    uint24_t len = 0;

    while(*_nextline_ptr) {
        *dst++ = *_nextline_ptr;
        len++;
        if(*_nextline_ptr++ == '\n') {
            break;
        }
    }
    *dst = 0;
    *ptr = _nextline_ptr;
    return len;
}

// Only sources referenced after parsing need a persistent filename.
char *saveSourceName(void) {
    contentitem_t *ci = currentcontentitem;
    if(!ci->savedname) ci->savedname = allocateString(ci->name, &sourcenamememsize);
    return ci->savedname;
}

// Carry only an incomplete line across reads. A full buffer without a
// newline necessarily exceeds LINEMAX and is rejected by the caller.
static bool refill(contentitem_t *ci) {
    size_t carry = ci->end - ci->readptr;
    size_t available = ci->capacity - carry;
    size_t got;
    char *zero;

    if(ci->eof) return false;
    if(!ci->fh && !ioResumeInput(ci)) return false;
    if(carry) memmove(ci->buffer, ci->readptr, carry);
    ci->lastline = ci->readptr = ci->buffer;
    got = ioReadInput(ci->fh, ci->buffer + carry, available);
    if(errorcount) return false;
    // Count physical bytes, excluding the carried prefix. MOS ftell can
    // disagree with the block read position on emulated filesystems.
    ci->resumeOffset += got;
    if(got < available) ci->eof = true;
    ci->end = ci->buffer + carry + got;
    // Preserve the original source terminator, checking once per block.
    zero = memchr(ci->buffer + carry, 0, got);
    if(zero) {
        ci->end = zero;
        ci->eof = true;
    }
    return ci->readptr != ci->end;
}

// No LF in the current block, or the first LF was beyond the line limit.
char *extendContentLine(contentitem_t *ci) {
    for(;;) {
        size_t carry = ci->end - ci->readptr;
        if(carry > LINEMAX) break;
        if(ci->eof) return carry ? ci->end : NULL;
        if(!refill(ci)) return NULL;
        char *fresh = ci->readptr + carry;
        char *lf = memchr(fresh, '\n', ci->end - fresh);
        if(lf) {
            if((size_t)(lf - ci->readptr) > LINEMAX) break;
            return lf + 1;
        }
    }
    error(message[ERROR_LINETOOLONG],0);
    return NULL;
}

// Parsing modifies the copy. Diagnostics can reuse the original bytes.
uint24_t getlastContentLine(char *dst, contentitem_t *ci) {
    size_t len = ci->readptr - ci->lastline;
    memcpy(dst, ci->lastline, len);
    dst[len] = 0;
    return len;
}

uint8_t indexFromCPUtype(void) {
    switch(cputype) {
        case CPU_Z80: return 0;
        case CPU_Z180: return 1;
        case CPU_Z280: return 2;
        case CPU_EZ80: return 3;
        default: return 4;
    }
}

void errorCPUtype(errormessage_t index) {
    error(message[index], "%s", cpuname[indexFromCPUtype()]);
}
