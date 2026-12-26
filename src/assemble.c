#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "ctype_tab.h"
#include "config.h"
#include "defines.h"
#include "globals.h"
#include "instruction.h"
#include "utils.h"
#include "label.h"
#include "hash.h"
#include "listing.h"
#include "macro.h"
#include "io.h"
#include "str2num.h"
#include "assemble.h"
#include "console.h"
#include "fixup.h"

// Allocate only for the lifetime of this inclusion, without fragmenting
// the heap used by labels, macros and fixups.
#ifdef _MSC_VER
#include <malloc.h>
#define INPUT_BUFFER(n) ((char *)_alloca(n))
#else
#define INPUT_BUFFER(n) ((char *)__builtin_alloca(n))
#endif

// linebuffer for replacement arguments during macro expansion
char macro_expansionbuffer[MACROLINEMAX + 1];

// parses the given string to the operand, or throws errors along the way
// will destruct parts of the original string during the process
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline void parse_operand(char *string, uint8_t len, operand_t *operand) {
    char *ptr = string;

    operand->addressmode = NOREQ;

    // direct or indirect
    if(*ptr == '(') {
        operand->indirect = true;
        operand->addressmode |= INDIRECT;
        // find closing bracket or error out
        if(string[len-1] == ')') string[len-1] = 0; // terminate on closing bracket
        else error(message[ERROR_CLOSINGBRACKET],0);
        ptr = &string[1];
        while(ISSPACE(*ptr)) ptr++; // eat spaces
    }
    else {
        operand->indirect = false;
        // should not find a closing bracket
        if(string[len-1] == ')') error(message[ERROR_OPENINGBRACKET],0);
    }
    
    switch(*ptr++) {
        case 0: // empty operand
            break;
        case 'a':
        case 'A':
            switch(*ptr++) {
                case 0:
                    operand->reg = R_A;
                    operand->reg_index = R_INDEX_A;
                    return;
                case 'f':
                case 'F':
                    switch(*ptr++) {
                        case 0:
                        case '\'':
                            operand->reg = R_AF;
                            operand->reg_index = R_INDEX_AF;
                            return;
                        default:
                            break;
                    }
                    break;
                default:
                    break;
            }
            break;
        case 'b':
        case 'B':
            switch(*ptr++) {
                case 0:
                    operand->reg = R_B;
                    operand->reg_index = R_INDEX_B;
                    return;
                case 'c':
                case 'C':
                    if((*ptr == 0) || ISSPACE(*ptr)) {
                        operand->reg = R_BC;
                        operand->reg_index = R_INDEX_BC;
                        return;
                    }
                    break;
                default:
                    break;
            }
            break;
        case 'c':
        case 'C':
            switch(*ptr++) {
                case 0:
                    operand->reg = R_C;
                    operand->reg_index = R_INDEX_C;
                    operand->cc = true;
                    operand->cc_index = CC_INDEX_C;
                    return;
                default:
                    break;
            }
            break;
        case 'd':
        case 'D':
            switch(*ptr++) {
                case 0:
                    operand->reg = R_D;
                    operand->reg_index = R_INDEX_D;
                    return;
                case 'e':
                case 'E':
                    if((*ptr == 0) || ISSPACE(*ptr)) {
                        operand->reg = R_DE;
                        operand->reg_index = R_INDEX_DE;
                        return;
                    }
                    break;
                default:
                    break;
            }
            break;
        case 'e':
        case 'E':
            if(*ptr++ == 0) {
                operand->reg = R_E;
                operand->reg_index = R_INDEX_E;
                return;
            }
            break;
        case 'h':
        case 'H':
            switch(*ptr++) {
                case 0:
                    operand->reg = R_H;
                    operand->reg_index = R_INDEX_H;
                    return;
                case 'l':
                case 'L':
                    if((*ptr == 0) || ISSPACE(*ptr)) {
                        operand->reg = R_HL;
                        operand->reg_index = R_INDEX_HL;
                        return;
                    }
                    break;
                default:
                    break;
            }
            break;
        case 'i':
        case 'I':
            switch(*ptr++) {
                case 0:
                    operand->reg = R_I;
                    operand->reg_index = R_INDEX_I;
                    return;
                case 'x':
                case 'X':
                    while(ISSPACE(*ptr)) ptr++; // eat spaces
                    switch(*ptr++) {
                        case 0:
                            operand->reg = R_IX;
                            operand->reg_index = R_INDEX_IX;
                            return;
                        case 'h':
                        case 'H':
                            if(*ptr == 0) {
                                operand->reg = R_IXH;
                                return;
                            }
                            break;
                        case 'l':
                        case 'L':
                            if(*ptr == 0) {
                                operand->reg = R_IXL;
                                return;
                            }
                            break;
                        case '+':
                        case '-':
                            operand->reg = R_IX;
                            operand->displacement_provided = true;
                            operand->displacement = (int24_t)getExpressionValue(ptr, ALLOW_FORWARD);
                            operand->fixup = lastFixup;
                            if(*(ptr-1) == '-') {
                                operand->displacement = -operand->displacement;
                                negateFixup(operand->fixup);
                            }
                            return;
                            break;
                        default:
                            break;
                    }
                    break;
                case 'y':
                case 'Y':
                    while(ISSPACE(*ptr)) ptr++; // eat spaces
                    switch(*ptr++) {
                        case 0:
                            operand->reg = R_IY;
                            operand->reg_index = R_INDEX_IY;
                            return;
                        case 'h':
                        case 'H':
                            if(*ptr == 0) {
                                operand->reg = R_IYH;
                                return;
                            }
                            break;
                        case 'l':
                        case 'L':
                            if(*ptr == 0) {
                                operand->reg = R_IYL;
                                return;
                            }
                            break;
                        case '+':
                        case '-':
                            operand->reg = R_IY;
                            operand->displacement_provided = true;
                            operand->displacement = (int24_t)getExpressionValue(ptr, ALLOW_FORWARD);
                            operand->fixup = lastFixup;
                            if(*(ptr-1) == '-') {
                                operand->displacement = -operand->displacement;
                                negateFixup(operand->fixup);
                            }
                            return;
                            break;
                        default:
                            break;
                    }
                    break;
                default:
                    break;
            }
            break;
        case 'l':
        case 'L':
            if(*ptr == 0) {
                operand->reg = R_L;
                operand->reg_index = R_INDEX_L;
                return;
            }
            break;
        case 'm':
        case 'M':
            if((TOLOWER(*ptr) == 'b') && ptr[1] == 0) {
                operand->reg = R_MB;
                operand->reg_index = R_INDEX_MB;
                return;
            }
            if(*ptr == 0) {
                operand->cc = true;
                operand->addressmode |= CC;
                operand->cc_index = CC_INDEX_M;
                return;
            }
            break;
        case 'n':
        case 'N':
            switch(*ptr++) {
                case 'c':   // NC
                case 'C':
                    if(*ptr == 0) {
                        operand->cc = true;
                        operand->addressmode |= CC;
                        operand->cc_index = CC_INDEX_NC;
                        operand->addressmode |= CCA;
                        return;
                    }
                    break;
                case 'z':   // NZ
                case 'Z':
                    if(*ptr == 0) {
                        operand->cc = true;
                        operand->addressmode |= CC;
                        operand->cc_index = CC_INDEX_NZ;
                        operand->addressmode |= CCA;
                        return;
                    }
                    break;
                default:
                    break;
            }
            break;
        case 'p':
        case 'P':
            switch(*ptr++) {
                case 0:
                    operand->cc = true;
                    operand->addressmode |= CC;
                    operand->cc_index = CC_INDEX_P;
                    return;
                case 'e':
                case 'E':
                    if(*ptr == 0) {
                        operand->cc = true;
                        operand->addressmode |= CC;
                        operand->cc_index = CC_INDEX_PE;
                        return;
                    }
                    break;
                case 'o':
                case 'O':
                    if(*ptr == 0) {
                        operand->cc = true;
                        operand->addressmode |= CC;
                        operand->cc_index = CC_INDEX_PO;
                        return;
                    }
                    break;
                default:
                    break;
            }
            break;
        case 'r':
        case 'R':
            if(*ptr == 0) {
                operand->reg = R_R;
                operand->reg_index = R_INDEX_R;
                return;
            }
            break;
        case 's':
        case 'S':
            if((TOLOWER(*ptr) == 'p') && ptr[1] == 0) {
                operand->reg = R_SP;
                operand->reg_index = R_INDEX_SP;
                return;
            }
            break;
        case 'z':
        case 'Z':
            if(*ptr == 0) {
                operand->cc = true;
                operand->addressmode |= CC;
                operand->cc_index = CC_INDEX_Z;
                operand->addressmode |= CCA;
                return;
            }
            break;
        default:
            break;
    }
    
    if(*string) {
        if(operand->indirect) {
            len--;
            string++;
        }
        strcpy(operand->immediate_name, string);
        operand->immediate = getExpressionValue(string, ALLOW_FORWARD);
        operand->fixup = lastFixup;
        operand->immediate_provided = true;
        operand->addressmode |= IMM;
    }
}

// Skip general operand parsing for plain global unconditional CALL targets.
static bool parseSimpleCallTarget(char *text, uint8_t length) {
    char *p = text;
    label_t *symbol;
    int32_t value;
    if(length <= 3 || length > MAXNAMELENGTH || resolvingFixups) return false;
    // All register/condition names are shorter than four characters. Requiring
    // a plain identifier also excludes indirect, indexed and AF' syntax.
    if(!(((uint8_t)((*p | 0x20) - 'a') <= 25) || *p == '_')) return false;
    uint8_t hash = 0;
    while(*p) {
        uint8_t c = (uint8_t)*p++;
        hash = pearson[hash ^ c];
        if(!((uint8_t)((c | 0x20) - 'a') <= 25 ||
             (uint8_t)(c - '0') <= 9 || c == '_')) return false;
    }
    if(p - text != length) return false;
    lastFixup = NULL;
    expressionUnknown = false;
    // The only possible number among these identifiers is suffixed hex.
    if((text[length - 1] | 0x20) == 'h') value = str2numOrLabel(text, length);
    else err_str2num = true;
    if(err_str2num) {
        symbol = lookupHashedLabel(text, hash, false, true);
        if(symbol && symbol->defined) value = symbol->address;
        else {
            if(symbol) lastFixup = captureSymbolFixup(symbol, text);
            expressionUnknown = true;
            value = 0;
        }
    }
    operand1.immediate = value;
    operand1.fixup = lastFixup;
    operand1.immediate_provided = true;
    operand1.addressmode = IMM;
    strcpy(operand1.immediate_name, text);
    return true;
}

// Keep the token local to the parser. Inlining lets the compiler omit unused
// fields and avoids setting up a call frame for each operand.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
static inline uint8_t getOperandToken(streamtoken_t *token, char *src) {
    uint8_t length = 0;

    // skip leading space
    while(ISSPACE(*src)) src++;
    if(*src == 0) {
        memset(token, 0, sizeof(streamtoken_t));
        return 0;
    }
    token->start = src;

    // Scan ordinary text without carrying quote state through every character.
    // Preserve the existing rule: a doubled closing quote is consumed too.
    for(;;) {
        char c = *src;
        if(c == 0 || c == ',' || c == ';') break;
        src++;
        length++;
        if(c != '\'') continue;
        while(*src && *src != '\'') {
            src++;
            length++;
        }
        if(*src) {
            src++;
            length++;
            if(*src == '\'') {
                src++;
                length++;
            }
        }
    }

    token->terminator = *src;
    if(*src) token->next = src+1;
    else token->next = src;

    if(length) {
        *src-- = 0;
        while(ISSPACE(*src)) {
            *src-- = 0;
            if(length-- == 0) break;
        }
    }
    return length;
}

static inline void resetOperand(operand_t *operand) {
    // Clear the metadata and only the first byte of the name.
    memset(operand, 0, offsetof(operand_t, immediate_name) + 1);
    operand->reg = R_NONE;
}

// Recognize a complete unsigned literal before tokenization. On a miss
// leave the source and operand intact for the expression parser.
static char *parseNumericFirstOperand(char *p) {
    bool indirect = *p == '(';
    if(indirect) {
        p++;
        // Leave (HL), (IX+d) and other register forms to parse_operand.
        if((uint8_t)*p > '9') return NULL;
    }
    char *start = p;
    uint24_t n = 0;
    if(*p == '$' || *p == '#' || (p[0] == '0' && (p[1] | 0x20) == 'x')) {
        p += *p == '0' ? 2 : 1;
        char *digits = p;
        n = scanHexDigits(&p);
        if(p == digits && *start == '$' && !relocate) n = address;
        else if(p == digits || (size_t)(p - digits) > 6) return NULL;
    }
    else if(*p == '%' || (p[0] == '0' && (p[1] | 0x20) == 'b')) {
        p += *p == '0' ? 2 : 1;
        char *digits = p;
        n = scanBinaryDigits(&p);
        if(p == digits || (size_t)(p - digits) > 24) return NULL;
    }
    else if((uint8_t)(*p - '0') <= 9) {
        if(p[1] && (p[2] | 0x20) == 'h') {
            uint8_t lo = hexDigit(p[1]);
            if(lo > 15) return NULL;
            n = hexByte(*p - '0', lo);
            p += 3;
        }
        else {
            n = *p++ - '0';
            if((uint8_t)(*p - '0') <= 9) n = n * 10 + (*p++ - '0');
        }
    }
    else return NULL;
    char *end = p;
    if(indirect) {
        if(*p != ')') return NULL;
        p++;
    }
    while(ISSPACE(*p)) p++;
    if(*p && *p != ',' && *p != ';') return NULL;
    // Diagnostics and three-operand RES/SET need the original spelling.
    size_t len = end - start;
    memcpy(operand1.immediate_name, start, len);
    operand1.immediate_name[len] = 0;
    operand1.indirect = indirect;
    operand1.addressmode = indirect ? IMM | INDIRECT : IMM;
    operand1.immediate = n;
    operand1.immediate_provided = true;
    lastFixup = NULL;
    expressionUnknown = false;
    return p;
}

// Called with operand1 reset. Recognize a register, condition or number
// before tokenization, leaving the input and operand untouched on a miss.
// Return the delimiter so the ordinary parser can resume at operand two.
static char *parseDirectFirstOperand(char *p) {
    uint8_t c = p[0] | 0x20;
    if(c < 'a' || c > 'z') return parseNumericFirstOperand(p);
    char *end = p + 1;
    // All candidate second letters are above ';'. Check the actual letter
    // below, after ruling out longer names, expressions and AF'.
    if((uint8_t)*end > ';') end++;
    char *sep = end;
    while(ISSPACE(*sep)) sep++;
    if(*sep && *sep != ',' && *sep != ';') return NULL;
    if(end == p + 1) {
        switch(c) {
            case 'a':
                operand1.reg = R_A;
                operand1.reg_index = R_INDEX_A;
                return sep;
            case 'b':
                operand1.reg = R_B;
                operand1.reg_index = R_INDEX_B;
                return sep;
            case 'c':
                // C is both a register and a carry condition.
                operand1.reg = R_C;
                operand1.reg_index = R_INDEX_C;
                operand1.cc = true;
                operand1.cc_index = CC_INDEX_C;
                return sep;
            case 'd':
                operand1.reg = R_D;
                operand1.reg_index = R_INDEX_D;
                return sep;
            case 'e':
                operand1.reg = R_E;
                operand1.reg_index = R_INDEX_E;
                return sep;
            case 'h':
                operand1.reg = R_H;
                operand1.reg_index = R_INDEX_H;
                return sep;
            case 'l':
                operand1.reg = R_L;
                operand1.reg_index = R_INDEX_L;
                return sep;
            case 'z':
                operand1.cc = true;
                operand1.cc_index = CC_INDEX_Z;
                operand1.addressmode = CC | CCA;
                return sep;
        }
    }
    else {
        switch(c) {
            case 'h':
                if((p[1] | 0x20) != 'l') return NULL;
                operand1.reg = R_HL;
                operand1.reg_index = R_INDEX_HL;
                return sep;
            case 'd':
                if((p[1] | 0x20) != 'e') return NULL;
                operand1.reg = R_DE;
                operand1.reg_index = R_INDEX_DE;
                return sep;
            case 'b':
                if((p[1] | 0x20) != 'c') return NULL;
                operand1.reg = R_BC;
                operand1.reg_index = R_INDEX_BC;
                return sep;
            case 'a':
                if((p[1] | 0x20) != 'f') return NULL;
                operand1.reg = R_AF;
                operand1.reg_index = R_INDEX_AF;
                return sep;
            case 'n':
                if((p[1] | 0x20) == 'z') operand1.cc_index = CC_INDEX_NZ;
                else if((p[1] | 0x20) == 'c') operand1.cc_index = CC_INDEX_NC;
                else return NULL;
                operand1.cc = true;
                operand1.addressmode = CC | CCA;
                return sep;
            case 'i':
                if((p[1] | 0x20) == 'x') operand1.reg = R_IX;
                else if((p[1] | 0x20) == 'y') operand1.reg = R_IY;
                else return NULL;
                operand1.reg_index = R_INDEX_IX; // IX and IY share the HL index
                return sep;
            case 's':
                if((p[1] | 0x20) != 'p') return NULL;
                operand1.reg = R_SP;
                operand1.reg_index = R_INDEX_SP;
                return sep;
        }
    }
    return NULL;
}

// The caller has skipped indentation, after preserving the original listing.
static void parseLine(char *src) {
    uint8_t oplength = 0;
    bool asmcmd = false;
    uint8_t argcount = 0;
    streamtoken_t streamtoken;
    bool unknown3rdoperand = true;

    memset(&currentline, 0, sizeof(currentline));

    for(;;) {
        char *start = src;
        // All delimiters and the suffix dot are at or below ';' in ASCII.
        // Skip the usual alphabetic prefix without a table lookup per byte.
        while((uint8_t)*src > ';') src++;
        char *dot = NULL;
        // Spaces and tabs end most mnemonics. Only consult the delimiter
        // table for other characters, including dots in labels and suffixes.
        if(*src != ' ' && *src != '\t') {
            while(!ISMNEMONICEND(*src)) {
                if(*src == '.' && !dot) dot = src;
                src++;
            }
        }
        char end = *src;
        *src = 0;
        // Preserve the byte-sized length check, including a 256-byte token.
        if((uint8_t)(src - start) == 0) return;
        if(end == ':') {
            if(currentline.label) {
                error(message[ERROR_SYNTAX],0);
                return;
            }
            currentline.label = start;
            advanceAnonymousLabel();
            src++;
            while(ISSPACE(*src)) src++;
            continue;
        }
        if(end && end != ';') currentline.next = src+1;
        currentline.mnemonic = start;
        // Split a suffix only after ruling out labels and leading dots.
        if(dot == start) asmcmd = true;
        else if(dot) {
            *dot = 0;
            currentline.suffix = dot+1;
            currentline.suffixpresent = true;
        }
        break;
    }

    currentline.current_instruction = instruction_lookup(currentline.mnemonic);
    if(currentline.current_instruction == NULL) {
        if(!asmcmd) {
            error(message[ERROR_INVALIDMNEMONIC],"%s",currentline.mnemonic);
            return;
        }
        // Check for assembler command
        currentline.mnemonic++;
        currentline.current_instruction = instruction_lookup(currentline.mnemonic);
        if((currentline.current_instruction == NULL) ||
           (currentline.current_instruction->type != ASSEMBLER)) {
            error(message[ERROR_INVALIDMNEMONIC],"%s",currentline.mnemonic);
            return;
        }
        // Valid assembler command found (with a .)
    }
    switch(currentline.current_instruction->type) {
        case EZ80:
            // Matching reads both operands even on zero-operand instructions.
            // Directives set their own values and never use this matcher.
            resetOperand(&operand1);
            resetOperand(&operand2);
            if(currentline.next) {
                if(!currentExpandedMacro && inConditionalSection != CONDITIONSTATE_FALSE) {
                    char *sep = parseDirectFirstOperand(currentline.next);
                    if(sep) {
                        if(*sep != ',') {
                            currentline.next = *sep ? sep + 1 : NULL;
                            return;
                        }
                        argcount = 1;
                        streamtoken.next = sep + 1;
                        goto nextOperand;
                    }
                }
                oplength = getOperandToken(&streamtoken, currentline.next);
                if(oplength) {
                    goto operands;
                }
            }
            return; // ignore any comments
        case ASSEMBLER:
            return;
        case MACRO:
            currentline.current_macro = currentline.current_instruction->macro;
            currentline.current_instruction = NULL;
            return;
    }
    return;

operands:
    for(;;) {
        argcount++;   
        if(currentExpandedMacro) {
            macroExpandArg(macro_expansionbuffer, streamtoken.start, currentExpandedMacro);
            streamtoken.start = macro_expansionbuffer;
            oplength = strlen(streamtoken.start);
        }
        // Only actually parse operands if we are in NORMAL/TRUE conditional state
        // We need this parser to parse up to the .else/.endif statement, or require partly duplicate parser code just for the conditional parsing
        if(inConditionalSection != CONDITIONSTATE_FALSE) {
            // One call site keeps the inlined operand parser shared by both operands.
            if(!(argcount == 1 && currentline.current_instruction->list == operands_call &&
                 streamtoken.terminator != ',' &&
                 parseSimpleCallTarget(streamtoken.start, oplength))) {
                parse_operand(streamtoken.start, oplength, argcount == 1 ? &operand1 : &operand2);
            }
        }
        switch(streamtoken.terminator) {
            case ';':
                currentline.next = streamtoken.next;
                return;
            case 0:
                currentline.next = NULL;
                return;
            case ',':
                if(argcount == 2) {
                    if(unknown3rdoperand && ((strcasecmp(currentline.mnemonic, "res") == 0) || (strcasecmp(currentline.mnemonic, "set") == 0))) {
                        uint8_t bitnumber = str2num(operand1.immediate_name, strlen(operand1.immediate_name)); // this undocumented form requires a literal bit number
                        // Handle 3rd operand in undocumented Z80 instructions RES0-7/SET0-7
                        if((!operand1.immediate_provided) || (bitnumber > 7)){
                            error(message[ERROR_INVALIDBITNUMBER],"%s",operand1.immediate_name);
                            return;
                        }
                        // now map to the intended undocumented instruction - SET -> SET0-7 or RES -> RES0-7
                        char tmpmnemonicname[MAX_MNEMONIC_SIZE];
                        formatText(tmpmnemonicname, MAX_MNEMONIC_SIZE, "%s%d", currentline.mnemonic, bitnumber);
                        currentline.current_instruction = instruction_lookup(tmpmnemonicname);
                        if(!currentline.current_instruction) {
                            error(message[ERROR_INTERNAL],0);
                            return;
                        }
                        unknown3rdoperand = false; // any next operand should throw an error
                        operand1 = operand2; // switch operands
                        resetOperand(&operand2);
                        argcount--;
                    }
                    else {
                        error(message[ERROR_TOOMANYARGUMENTS],0);
                        return;
                    }
                }
nextOperand:
                oplength = getOperandToken(&streamtoken, streamtoken.next);
                if(oplength == 0) {
                    error(message[ERROR_MISSINGOPERAND],0);
                    return;
                }
                break;
        }
    }
}

// Parse an immediate value from currentline.next
// services several assembler directives
bool parse_asm_single_immediate(void) {
    streamtoken_t token;

    if(!currentline.next) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return false;
    }
    if(currentExpandedMacro) {
        macroExpandArg(macro_expansionbuffer, currentline.next, currentExpandedMacro);
        currentline.next = macro_expansionbuffer;
    }
    if(getOperandToken(&token, currentline.next) == 0) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return false;
    }
    operand1.immediate = getExpressionValue(token.start, REQUIRED_NOW);
    operand1.immediate_provided = true;
    strcpy(operand1.immediate_name, token.start);
    if((token.terminator != 0) && (token.terminator != ';')) {
        error(message[ERROR_TOOMANYARGUMENTS],0);
        return false;
    }
    return true;
}

// Accept only complete constants. The general parser handles expressions,
// macros, numeric-looking labels, diagnostics and forward references.
static bool dataConstant(streamtoken_t *token, char *p, uint8_t wordtype, int32_t *value) {
    unsigned int n;
    while(ISSPACE(*p)) p++;
    char *start = p;
    if(*p == '$' || *p == '#' || (p[0] && p[1] && TOLOWER(p[2]) == 'h')) {
        bool prefix = *p == '$' || *p == '#';
        if(prefix) p++;
        uint8_t hi = hexDigit(*p);
        if(hi > 15) return false;
        uint8_t lo = hexDigit(p[1]);
        if(lo > 15) return false;
        n = hexByte(hi, lo);
        p += prefix ? 2 : 3;
    }
    else if((uint8_t)(*p - '0') <= 9) {
        n = *p++ - '0';
        while((uint8_t)(*p - '0') <= 9) {
            if(p - start == 4) return false;
            n = n * 10 + (*p++ - '0');
        }
    }
    else return false;
    while(ISSPACE(*p)) p++;
    if(*p && *p != ',' && *p != ';') return false;
    // Keep the original token intact for truncation warnings and expressions.
    if(wordtype == ASM_DB && n > 255) return false;
    token->terminator = *p;
    token->next = *p ? p + 1 : p;
    *value = n;
    lastFixup = NULL;
    expressionUnknown = false;
    return true;
}

// Emits list data for the DB/DW/DW24/DW32 etc directives
void handle_asm_data(uint8_t wordtype) {
    int32_t value;
    streamtoken_t token;
    if(inConditionalSection == CONDITIONSTATE_FALSE) return;
    DEFINELABEL(address);

    while(currentline.next) {
        if(currentExpandedMacro || !dataConstant(&token, currentline.next, wordtype, &value)) {
            if(!getDefineValueToken(&token, currentline.next)) break;
            if(currentExpandedMacro) {
                macroExpandArg(macro_expansionbuffer, token.start, currentExpandedMacro);
                token.start = macro_expansionbuffer;
            }
            if(*token.start == '"') {
                if(wordtype != ASM_DB) {
                    error(message[ERROR_STRING_NOTALLOWED],0);
                    return;
                }
                emit_quotedstring(token.start);
                goto consumed;
            }
            value = getExpressionValue(token.start, ALLOW_FORWARD);
            switch(wordtype) {
                case ASM_DB:   validateRange8bit(&value, token.start); break;
                case ASM_DW:   validateRange16bit(&value, token.start); break;
                case ASM_DW24: validateRange24bit(&value, token.start); break;
            }
        }
        switch(wordtype) {
            case ASM_DB:
                if(lastFixup) attachFixup(lastFixup, 1, 1, 0);
                emit_8bit(value);
                break;
            case ASM_DW:
                if(lastFixup) attachFixup(lastFixup, 2, 1, 0);
                emit_16bit(value);
                break;
            case ASM_DW24:
                if(lastFixup) attachFixup(lastFixup, 3, 1, 0);
                emit_24bit(value);
                break;
            case ASM_DW32:
                if(lastFixup) attachFixup(lastFixup, 4, 1, 0);
                emit_32bit(value);
                break;
            default:
                error(message[ERROR_INTERNAL],0);
                return;
        }
consumed:
        if(token.terminator != ',') {
            if(token.terminator && token.terminator != ';') error(message[ERROR_LISTFORMAT],0);
            currentline.next = NULL;
            return;
        }
        currentline.next = token.next;
    }
    error(message[ERROR_MISSINGARGUMENT],0);
}

void handle_asm_equ(void) {
    streamtoken_t token;
    int32_t value;

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    if(!currentline.label) {
        error(message[ERROR_MISSINGLABEL],0);
        return;
    }
    if(!currentline.next) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    if(!getDefineValueToken(&token, currentline.next)) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    if((token.terminator != 0) && (token.terminator != ';')) {
        error(message[ERROR_TOOMANYARGUMENTS],0);
        return;
    }

    value = getExpressionValue(token.start, REQUIRED_NOW); // might return the value for $, a potentially relocated address
    bool tmprelocate = relocate;
    relocate = false;
    DEFINELABEL(value); // define the value, not the relocated address
    relocate = tmprelocate;
}

void handle_asm_adl(void) {
    streamtoken_t token;

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    if(!currentline.next) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    if(getDefineValueToken(&token, currentline.next) == 0) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    if(currentExpandedMacro) {
        macroExpandArg(macro_expansionbuffer, token.start, currentExpandedMacro);
        token.start = macro_expansionbuffer;
    }
    if(strcasecmp(token.start, "adl")) {
        error(message[ERROR_INVALIDOPERAND],0);
        return;
    }
    if(!(cputype & BIT_EZ80)) {
       errorCPUtype(ERROR_INVALID_CPU_MODE);
       return;
    }
    if(token.terminator != '=') {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    if(!getDefineValueToken(&token, token.next)) {
            error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    operand2.immediate = getExpressionValue(token.start, REQUIRED_NOW); // required for instruction sizes
    operand2.immediate_provided = true;
    strcpy(operand2.immediate_name, token.start);

    if((operand2.immediate != 0) && (operand2.immediate != 1)) {
        error(message[ERROR_INVALID_ADLMODE],"%s", operand2.immediate_name);
        return;
    }

    adlmode = operand2.immediate;
}

void handle_asm_org(void) {
    uint24_t newaddress;
    
    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    if(!parse_asm_single_immediate()) return; // get address from next token
    // address must be known before emission
    newaddress = operand1.immediate;
    if((adlmode == 0) && (newaddress > 0xffff)) {
        error(message[ERROR_ADDRESSRANGE],"%s", operand1.immediate_name); 
        return;
    }
    if((newaddress < address) && (address != start_address)) {
        error(message[ERROR_ADDRESSLOWER], 0);
        return;
    }
    DEFINELABEL(address);

    // Skip filling if this is the first .org statement
    if(address == start_address) {
        address = newaddress;
        return;
    }
    // Fill bytes on any subsequent .org statement. A listing has to see each
    // byte go by, but without one the gap is just a run of fillbyte and the
    // output buffer can take it in blocks.
    if(listing) {
        while(address != newaddress) emit_8bit(fillbyte);
    }
    else if(address != newaddress) {
        ioFlushDSSpaces();
        io_outputfill(fillbyte, newaddress - address);
        address = newaddress;
    }
}

void handle_asm_include(void) {
    streamtoken_t token;

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;
    
    if(!currentline.next) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }

    if(getDefineValueToken(&token, currentline.next) == 0) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    if((token.terminator != 0) && (token.terminator != ';')) {
        error(message[ERROR_TOOMANYARGUMENTS],0);
        return;
    }
    if(token.start[0] != '\"') {
        error(message[ERROR_STRINGFORMAT],0);
        return;
    }
    token.start[strlen(token.start)-1] = 0;
    if(strcmp(token.start+1, currentcontentitem->name) == 0) {
        error(message[ERROR_RECURSIVEINCLUDE],0);
        return;
    }
    DEFINELABEL(address);
    if(listing) listEndLine();
    processContent(token.start+1);
    sourcefilecount++;
}

void handle_asm_incbin(void) {
    streamtoken_t token;
    inputhandle_t input;
    char *buffer;
    size_t count, n, capacity;

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    if(!currentline.next) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }

    if(getDefineValueToken(&token, currentline.next) == 0) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }

    if(currentExpandedMacro) {
        macroExpandArg(macro_expansionbuffer, token.start, currentExpandedMacro);
        token.start = macro_expansionbuffer;
    }
    if(token.start[0] != '\"') {
        error(message[ERROR_STRINGFORMAT],0);
        return;
    }
    token.start[strlen(token.start)-1] = 0;

    DEFINELABEL(address);

    input = ioOpenInput(token.start+1);
    if(!input) return;
    capacity = ioInputCapacity(input);
    buffer = INPUT_BUFFER(capacity);
    while((count = ioReadInput(input, buffer, capacity)) != 0) {
        if(listing) {
            for(n = 0; n < count; n++) emit_8bit(buffer[n]);
        }
        else {
            // Empty binaries must leave deferred DS/ALIGN padding pending.
            if(remaining_dsspaces) ioFlushDSSpaces();
            ioWrite(FILE_OUTPUT, buffer, count);
            address += count;
        }
        if(errorcount || count < capacity) break;
    }
    ioFinishInput(input, token.start+1);
    binfilecount++;
    if((token.terminator != 0) && (token.terminator != ';')) error(message[ERROR_TOOMANYARGUMENTS],0);
}

void handle_asm_blk(uint8_t width) {
    uint24_t num;
    int32_t val = 0;
    streamtoken_t token;

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    DEFINELABEL(address);

    if(!currentline.next) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }

    if(getDefineValueToken(&token, currentline.next) == 0) {
        error(message[ERROR_MISSINGARGUMENT],0); // we need at least one value
        return;
    }

    if(currentExpandedMacro) {
        macroExpandArg(macro_expansionbuffer, token.start, currentExpandedMacro);
        token.start = macro_expansionbuffer;
    }

    num = getExpressionValue(token.start, REQUIRED_NOW); // count determines subsequent addresses

    if(token.terminator == ',') {
        if(getDefineValueToken(&token, token.next) == 0) {
            error(message[ERROR_MISSINGARGUMENT],0);
            return;
        }

        if(currentExpandedMacro) {
            macroExpandArg(macro_expansionbuffer, token.start, currentExpandedMacro);
            token.start = macro_expansionbuffer;
        }
        val = getExpressionValue(token.start, ALLOW_FORWARD); // initializer may reference a forward label
    }
    else { // no value given
        if((token.terminator != 0)  && (token.terminator != ';'))
            error(message[ERROR_LISTFORMAT],0);
        val = fillbyte;
    }
    if(lastFixup) attachFixup(lastFixup, width, num, fillbyte);
    while(num) {
        switch(width) {
            case 0:
                address += num;
                remaining_dsspaces += num;
                num = 0;
                if(!lastFixup && val != fillbyte) warning(message[WARNING_UNSUPPORTED_INITIALIZER],"%s",token.start);
                break;
            case 1:
                validateRange8bit(&val, token.start);
                emit_8bit(val);
                num -= 1;
                break;
            case 2:
                validateRange16bit(&val, token.start);
                emit_16bit(val);
                num -= 1;
                break;
            case 3:
                validateRange24bit(&val, token.start);
                emit_24bit(val);
                num -= 1;
                break;
            case 4:
                emit_32bit(val);
                num -= 1;
                break;
        }
    }
}

void handle_asm_align(void) {
uint24_t alignment;
uint24_t base;
uint24_t delta;

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    if(!parse_asm_single_immediate()) return;
    if(operand1.immediate <= 0) {
        error(message[ERROR_ZEROORNEGATIVE],"%s",operand1.immediate_name);
        return;
    }

    if((operand1.immediate & (operand1.immediate - 1)) != 0) {
        error(message[ERROR_POWER2],"%s",operand1.immediate_name); 
        return;
    }
    
    alignment = operand1.immediate;
    base = (~(operand1.immediate - 1) & address);

    if(address & (operand1.immediate -1)) base += alignment;
    delta = base - address;
    remaining_dsspaces += delta;
    address = base;

    DEFINELABEL(address); // set address to current line
}

void handle_asm_definemacro(void) {
    uint8_t argcount;
    char *macrobuffer = NULL;
    char arglist[MACROMAXARGS][MACROARGLENGTH + 1];
    char *macroname;
    uint24_t originlinenumber = currentcontentitem->currentlinenumber;

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    DEFINELABEL(address);

    macrobuffer = readMacroBody(currentcontentitem); // collected without rewinding input

    if(!macrobuffer) return;
    if(!parseMacroDefinition(currentline.next, &macroname, &argcount, (char *)arglist)) return;
    if(!storeMacro(macroname, macrobuffer, argcount, (char *)arglist, originlinenumber)) {
        error(message[ERROR_MACROMEMORYALLOCATION],0);
        return;
    }
}

void handle_asm_cpu(void) {
    streamtoken_t token;

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    DEFINELABEL(address);

    if(!currentline.next || (getOperandToken(&token, currentline.next) == 0)) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    if(strcasecmp(token.start, "Z80") == 0) {
        cputype = CPU_Z80;
        adlmode = 0;
        return;
    }
    if(strcasecmp(token.start, "Z180") == 0) {
        cputype = CPU_Z180;
        adlmode = 0;
        return;
    }
    if(strcasecmp(token.start, "EZ80") == 0) {
        cputype = CPU_EZ80;
        adlmode = 1;
        return;
    }

    error(message[ERROR_UNSUPPORTED_CPU], "%s", token.start);
}

void handle_asm_if(void) {
    streamtoken_t token;
    int24_t value;
    
    // No nested conditionals.
    if(inConditionalSection != CONDITIONSTATE_NORMAL) {
        error(message[ERROR_NESTEDCONDITIONALS],0);
        return;
    }
    if(!currentline.next) {
        error(message[ERROR_MISSINGARGUMENT],0);
        return;
    }
    if(getDefineValueToken(&token, currentline.next) == 0) {
        error(message[ERROR_CONDITIONALEXPRESSION],0);
        return;
    }

    value = getExpressionValue(token.start, REQUIRED_NOW);
    inConditionalSection = value ? CONDITIONSTATE_TRUE : CONDITIONSTATE_FALSE;
}

void handle_asm_else(void) {
    // No nested conditionals.
    if(inConditionalSection == CONDITIONSTATE_NORMAL) {
        error(message[ERROR_MISSINGIFCONDITION],0);
        return;
    }
    inConditionalSection = inConditionalSection == CONDITIONSTATE_FALSE ? CONDITIONSTATE_TRUE : CONDITIONSTATE_FALSE;
}

void handle_asm_endif(void) {
    if(inConditionalSection == CONDITIONSTATE_NORMAL) {
        error(message[ERROR_MISSINGIFCONDITION],0);
        return;
    }
    inConditionalSection = CONDITIONSTATE_NORMAL;
}

void handle_asm_fillbyte(void) {

    if(inConditionalSection == CONDITIONSTATE_FALSE) return;

    if(!parse_asm_single_immediate()) return; // get fillbyte from next token
    if((!ignore_truncation_warnings) && ((operand1.immediate < -128) || (operand1.immediate > 255))) {
        warning(message[WARNING_TRUNCATED_8BIT],"%s",operand1.immediate_name);
    }
    fillbyte = operand1.immediate;
}

void handle_asm_relocate(void) {

    if(relocate) {
        error(message[ERROR_NESTEDRELOCATE],0);
        return;
    }
    if(!parse_asm_single_immediate()) return;

    if((operand1.immediate < 0) || (operand1.immediate > 0xFFFFFF)) {
        error(message[ERROR_ADDRESSRANGE24BIT], 0);
        return;
    }
    relocate = true;
    relocateOutputBaseAddress = address;
    relocateBaseAddress = operand1.immediate;
}

void handle_asm_endrelocate(void) {

    if(!relocate) {
        error(message[ERROR_MISSINGRELOCATE], 0);
        return;
    }
    relocate = false;
    relocateOutputBaseAddress = 0;
    relocateBaseAddress = 0;
}

void handle_assembler_command(void) {
    switch(currentline.current_instruction->asmtype) {
        case(ASM_ADL):
            handle_asm_adl();
            break;
        case(ASM_ORG):
            handle_asm_org();
            break;
        case(ASM_DB):
            handle_asm_data(ASM_DB);
            break;
        case(ASM_DS):
            handle_asm_blk(0);
            break;
        case(ASM_DW):
            handle_asm_data(ASM_DW);
            break;
        case(ASM_DW24):
            handle_asm_data(ASM_DW24);
            break;
        case(ASM_DW32):
            handle_asm_data(ASM_DW32);
            break;
        case(ASM_ASCIZ):
            handle_asm_data(ASM_DB);
            if(inConditionalSection != CONDITIONSTATE_FALSE) emit_8bit(0);
            break;
        case(ASM_EQU):
            handle_asm_equ();
            break;
        case(ASM_INCLUDE):
            handle_asm_include();
            break;
        case(ASM_BLKB):
            handle_asm_blk(1);
            break;
        case(ASM_BLKW):
            handle_asm_blk(2);
            break;
        case(ASM_BLKP):
            handle_asm_blk(3);
            break;
        case(ASM_BLKL):
            handle_asm_blk(4);
            break;
        case(ASM_ALIGN):
            handle_asm_align();
            break;
        case(ASM_MACRO_START):
            handle_asm_definemacro();
            break;
        case(ASM_INCBIN):
            handle_asm_incbin();
            break;
        case(ASM_FILLBYTE):
            handle_asm_fillbyte();
            break;
        case(ASM_CPU):
            handle_asm_cpu();
            break;
        case(ASM_RELOCATE):
            handle_asm_relocate();
            break;
        case(ASM_ENDRELOCATE):
            handle_asm_endrelocate();
            break;
        case(ASM_IF):
            handle_asm_if();
            break;
        case(ASM_ELSE):
            handle_asm_else();
            break;
        case(ASM_ENDIF):
            handle_asm_endif();
            break;
        case(ASM_MACRO_END):
            if(inConditionalSection == CONDITIONSTATE_NORMAL) {
                error(message[ERROR_MACRONOTSTARTED],0);
            }
            break;
    }
    return;
}

// Process the instructions found at each line, after parsing them
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline void processInstructions(void){
    operandlist_t *list;
    uint8_t listitem;
    bool match;

    if((currentline.mnemonic == NULL) && (inConditionalSection != CONDITIONSTATE_FALSE)) DEFINELABEL(address);

    if(currentline.current_instruction) {
        if(currentline.current_instruction->type == EZ80) {
            if(inConditionalSection != CONDITIONSTATE_FALSE) {
                // process this mnemonic by applying the instruction list as a filter to the operand-set
                list = currentline.current_instruction->list;
                match = false;
                for(listitem = currentline.current_instruction->listnumber; listitem > 0; listitem--, list++) {
                    // Reject incompatible modes before checking register masks.
                    if(list->flags & F_CCOK) {
                        // A condition code (including C) overrides the mode
                        // test for these entries. Operand B still has to match.
                        if(!operand1.cc && ((list->conditionsA & MODECHECK) != operand1.addressmode ||
                                            (list->conditionsB & MODECHECK) != operand2.addressmode)) continue;
                    }
                    else {
                        // LD forms often differ only in the source mode.
                        if((list->conditionsB & MODECHECK) != operand2.addressmode) continue;
                        if((list->conditionsA & MODECHECK) != operand1.addressmode) continue;
                        if(!REGSETOVERLAP(&list->regsetA, &operand1.reg)) continue;
                    }
                    if(!REGSETOVERLAP(&list->regsetB, &operand2.reg)) continue;

                    match = true;
                    if(!(cputype & list->cpu)) {
                        errorCPUtype(ERROR_INVALID_CPU_INSTRUCTION);
                        break;
                    }
                    emit_instruction(list);
                    break;
                }
                if(!match) error(message[ERROR_OPERANDSNOTMATCHING],0);
                return;
            }
        }
        else handle_assembler_command();
    }
    return;
}

void processMacro(void) {
    macro_t *localexpandedmacro = currentline.current_macro;
    char macroline[LINEBUFFERSIZE];
    char substitutionlist[MACROMAXARGS][MACROARGSUBSTITUTIONLENGTH + 1]; // temporary storage for substitutions during expansion <- needs to remain here for recursive macro processing
    char *macrolineptr, *lastmacrolineptr;
    unsigned int localmacrolinenumber;
    bool macro_invocation_warning = false;
    uint24_t localmacroExpandID;
    bool processednestedmacro = false;

    if(listing) listEndLine();

    // Set counters and local expansion scope
    macrolevel++;
    macroexpansions++;
    localmacroExpandID = macroExpandID++;
    localexpandedmacro->currentExpandID = localmacroExpandID;

    // Check for defined label
    DEFINELABEL(address);

    // potentially transform arguments first, when calling from within a macro
    if(currentExpandedMacro) {
        macroExpandArg(macro_expansionbuffer, currentline.next, currentExpandedMacro);
        currentline.next = macro_expansionbuffer;
    }
    currentExpandedMacro = localexpandedmacro;

    if(!(parseMacroArguments(localexpandedmacro, currentline.next, substitutionlist))) return;

    // open macro storage
    macrolineptr = localexpandedmacro->body;

    // process body
    macrolinenumber = 1;
    lastmacrolineptr = macrolineptr;
    uint24_t length;
    while((length = getnextMacroLine(&macrolineptr, macroline))) {
        if(listing) listStartLine(macroline, length, macrolinenumber);
        char *src = macroline;
        while(ISSPACE(*src)) src++;
        parseLine(src);

        if(!currentline.current_macro) processInstructions();
        else {
            // CALL nested macro instruction
            if(macrolevel >= MACRO_MAXLEVEL) {
                error(message[ERROR_MACROMAXLEVEL],"%d",MACRO_MAXLEVEL);
                return;
            }
            localmacrolinenumber = macrolinenumber;
            processMacro();
            processednestedmacro = true;
            // return to 'current' macro level content
            currentExpandedMacro = localexpandedmacro;
            macrolinenumber = localmacrolinenumber;
            localexpandedmacro->currentExpandID = localmacroExpandID;
        }
        if(errorcount || issue_warning) {
            if(processednestedmacro) {
                colorPrintf(errorcount?RED:YELLOW, "Invoked from Macro [%s] in \"%s\" line %d as\n", localexpandedmacro->name, localexpandedmacro->originfilename, localexpandedmacro->originlinenumber+localmacrolinenumber);
                processednestedmacro = false;
            }
            getnextMacroLine(&lastmacrolineptr, macroline);
            trimRight(macroline);
            macroExpandArg(macro_expansionbuffer, macroline, localexpandedmacro);
            colorPrintf(YELLOW, "%s\n",macro_expansionbuffer);
            if(issue_warning) {
                macro_invocation_warning = true; // flag to upstream caller that there was at least a single warning
                issue_warning = false; // disable further LOCAL warnings until they occur
            }
            if(errorcount) return;
        }

        if(listing) listEndLine();
        macrolinenumber++;
        lastmacrolineptr = macrolineptr;
    }
    // end processing
    currentExpandedMacro = NULL;
    if(macro_invocation_warning) issue_warning = true; // display invocation warning at upstream caller

    macrolevel--;
}

bool increasecontentlevel(void) {
    if(contentlevel + 1 == MAXPROCESSDEPTH) {
        error(message[ERROR_MAXINCLUDEFILES], "%d", MAXPROCESSDEPTH);
        return false;
    }
    contentlevel++;
    if(contentlevel > maxstackdepth) maxstackdepth = contentlevel;
    return true;
}

void decreasecontentlevel(void) {
    contentlevel--;
}

// Keep the line buffer and parser temporaries out of the input allocation frame.
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void processLines(contentitem_t *ci) {
    char line[LINEBUFFERSIZE];
    bool processedmacro = false;
    size_t len;
    while((len = nextContentSpan(ci))) {
        ci->currentlinenumber++;
        // The reader has checked the line length, even for comments.
        // Keep the original text for listings and diagnostics.
        const char *start = ci->lastline;
        if(listing) listStartLine(start, len, ci->currentlinenumber);
        else if(*start == ';' || *start == '\n') continue;
        memcpy(line, start, len);
        line[len] = 0;
        char *src = line;
        // Short-circuit at the terminator, then consume any remaining whitespace.
        while(src[0] == ' ' && src[1] == ' ' && src[2] == ' ' && src[3] == ' ') src += 4;
        while((uint8_t)*src <= ' ' && ISSPACE(*src)) src++;
        if(*src && *src != ';') {
            parseLine(src);
            if(!currentline.current_macro) processInstructions();
            else {
                processMacro();
                processedmacro = true;
            }
        }
        if(errorcount || issue_warning) {
            getlastContentLine(line, ci);
            if(processedmacro) {
                colorPrintf(errorcount?RED:YELLOW, "Invoked from \"%s\" line %d as\n", ci->name, ci->currentlinenumber);
                processedmacro = false;
            }
            if(issue_warning || (contentlevel == errorreportlevel)) colorPrintf(YELLOW, "%s", line);
            issue_warning = false;
            if(errorcount) break;
        }
        if(listing) listEndLine();
    }
}

void processContent(const char *filename) {
    contentitem_t input;
    contentitem_t *ci = &input;
    contentitem_t *callerci = currentcontentitem;
    uint8_t condition = inConditionalSection;

    if(!increasecontentlevel()) return;
    ci->fh = ioOpenInput(filename);
    if(!ci->fh) {
        decreasecontentlevel();
        return;
    }
    ci->name = filename;
    ci->resumeOffset = 0;
    ci->savedname = NULL;
    ci->currentlinenumber = 0;
    ci->labelscope[0] = 0;
    ci->parent = callerci;
    ci->capacity = ioInputCapacity(ci->fh);
    ci->buffer = INPUT_BUFFER(ci->capacity);
    ci->readptr = ci->end = ci->lastline = ci->buffer;
    ci->eof = false;
    currentcontentitem = ci;
    inConditionalSection = CONDITIONSTATE_NORMAL;

    processLines(ci);
    if(!errorcount && inConditionalSection != CONDITIONSTATE_NORMAL)
        error(message[ERROR_MISSINGENDIF],0);
    ioFinishInput(ci->fh, callerci ? filename : NULL);
    currentcontentitem = callerci;
    inConditionalSection = condition;
    decreasecontentlevel();
}

// Initialize the single source traversal
void assemblyInitialize(void) {
    address = start_address;
    currentExpandedMacro = NULL;
    inConditionalSection = CONDITIONSTATE_NORMAL;
    contentlevel = 0;
    sourcefilecount = 1;
    binfilecount = 0;
    issue_warning = false;
    remaining_dsspaces = 0;
    macrolevel = 0;
    macroExpandID = 0;
    relocate = false;
    relocateOutputBaseAddress = 0;
    relocateBaseAddress = 0;
    currentcontentitem = NULL;

    initAnonymousLabelTable();
    if(listing) listInit();
}

void assemble(const char *filename) {

    assemblyInitialize();
    processContent(filename);
    if(!errorcount) resolveFixups();
    if(listing) listFinish(); // flush buffered rows even on assembly errors
    freeFixups();
}
