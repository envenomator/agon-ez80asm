#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#if defined(AGONDEV) && defined(EZ80ASM_BENCHMARK)
#include <ez80f92.h>
#endif
#include "config.h"
#include "defines.h"
#include "console.h"
#include "getopt.h"
#include "globals.h"
#include "utils.h"
#include "assemble.h"
#include "label.h"
#include "macro.h"
#include "io.h"
#include "fixup.h"
#include "str2num.h"
#include "instruction.h"

char inputfilename[FILENAMEMAXLENGTH + 1];
char outputfilename[FILENAMEMAXLENGTH + 1];
bool noaction;

void printVersion(void) {
    printText("ez80asm version %d.%d, (C)2025 - Jeroen Venema\n",VERSION,REVISION);
}

void printHelp(void) {
    printText("Usage: ez80asm <filename> [output filename] [OPTION]\n\n");
    printText("  -v\tList version information only\n");
    printText("  -h\tList help information\n");
    printText("  -o\tOrg start address in hexadecimal format, default is %06X\n", START_ADDRESS);
    printText("  -b\tFillbyte in hexadecimal format, default is %02X\n", FILLBYTE);
    printText("  -a\tADL mode 1/0, default is %d\n", ADLMODE_START);
    printText("  -i\tIgnore value truncation warnings\n");
    printText("  -l\tListing to file with .lst extension\n");
    printText("  -s\tExport symbols\n");
    printText("  -d\tDirect listing to console\n");
    printText("  -c\tNo color codes in output\n");
    printText("  -x\tDisplay assembly statistics\n");
    printText("\n");
}

uint24_t getOutputSize(void) {
    uint24_t outputsize;

    FILE *fh = ioOpenfile(filename[FILE_OUTPUT], "rb");
    if(fh == 0) outputsize = 0;
    else {
        outputsize = ioGetfilesize(fh);
        fclose(fh);
    }
    return outputsize;

}
void displayStatistics(void) {
    uint24_t outputsize = getOutputSize();

    printText("Output window        : %6lu\nFixup memory (peak)  : %6d\n", (unsigned long)OUTPUT_BUFFERSIZE, fixupmempeak);
    printText("\nAssembly statistics\n=============================\nLabel memory         : %6d\nLabels               : %6d\n\nMacro memory         : %6d\nMacros               : %6d\n\nSource names         : %6d\n-----------------------------\nTotal dynamic memory : %6d\n\nSources parsed       : %6d\nBinfiles read        : %6d\n\nOutput size          : %6d\n\n", labelmemsize, getGlobalLabelCount(), macromemsize, macroCounter, sourcenamememsize, labelmemsize+macromemsize+sourcenamememsize, sourcefilecount, binfilecount, outputsize);
}

void parseOptions(int argc, char *argv[]) {
    int opt;
    int filenamecount = 0;

    while ((opt = getopt(argc, argv, "-:lidvhsxcb:a:o:")) != -1) {
        switch(opt) {
            case 'a':
                if((strlen(optarg) != 1) || 
                   ((*optarg != '0') && (*optarg != '1'))) {
                    error("Incorrect ADL mode option -a",0);
                    return;
                }
                adlmode = (*optarg == '1')?true:false;
                printText("Setting ADL mode to %d\n",adlmode);
                break;
            case 's':
                printText("Exporting symbols\n");
                exportsymbols = true;
                break;
            case 'x':
                displaystatistics = true;
                break;
            case 'c':
                coloroutput = false;
                break;
            case 'd':
                consolelist_enabled = true;
                break;
            case 'l':
                list_enabled = true;
                break;
            case 'i':
                ignore_truncation_warnings = true;
                break;
            case 'v':
                printVersion();
                noaction = true;
                return;
            case 'h':
                printHelp();
                noaction = true;
                return;
            case 'b':
                if(strlen(optarg) > 2) {
                    error("option -b: Byte range error",0);
                    return;
                }
                fillbyte = str2hex(optarg);
                if(err_str2num) {
                    error("option -b: Invalid hexadecimal format",0);
                    return;
                }
                printText("Setting fillbyte to hex %02X\n", fillbyte);
                break;
            case 'o':
                if(strlen(optarg) > 6) {
                    error("option -o: Address longer than 24bit",0);
                    return;
                }
                start_address = str2hex(optarg);
                if(err_str2num) {
                    error("option -o: Invalid hexadecimal format",0);
                    return;
                }
                printText("Setting org address to hex %06X\n", start_address);
                break;
            case '?':
                switch(optopt) {
                    case 'b':
                        error("option -b: Missing fillbyte value",0);
                        break;
                    case 'a':
                        error("option -a: Missing ADL mode value",0);
                        break;
                    case 'o':
                        error("option -o: Missing start address value",0);
                        break;
                    default:
                        error("Unknown option", "%c", optopt);
                        break;
                }
                return;
            case 1:
                if(strlen(optarg) > FILENAMEMAXLENGTH) {
                    error("Filename too long",0);
                    return;
                }
                filenamecount++;
                switch(filenamecount) {
                    case 1:
                        strcpy(inputfilename, optarg);
                        break;
                    case 2:
                        strcpy(outputfilename, optarg);
                        break;
                    default:
                        error("Too many filenames provided",0);
                        return;
                        break;
                }
                break;
        }
    }

    if((argc == 1) || (filenamecount == 0)) {
        error("No input filename",0);
        printHelp();
        return;
    }
}

int main(int argc, char *argv[]) {
    clock_t begin, end;

    // set option defaults
    noaction = false;
    fillbyte = FILLBYTE;
    list_enabled = false;
    consolelist_enabled = false;
    adlmode = ADLMODE_START;
    start_address = START_ADDRESS;
    exportsymbols = false;
    displaystatistics = false;
    coloroutput = true;
    ignore_truncation_warnings = false;

    parseOptions(argc, argv);

    if(noaction) return 0;
    if(errorcount) return EXIT_ERROR;

    if(!ioInit(inputfilename, outputfilename)) return EXIT_ERROR;
    
    printText("Assembling %s\n", inputfilename);
    if(list_enabled) printText("Listing to %s\n", filename[FILE_LISTING]);

    // Initializations
    initInstructionTable();
    initGlobalLabelTable();
    initMacros();
    sourcefilecount = 0;
    binfilecount = 0;
    errorcount = 0;
    errorreportlevel = 0;
    maxstackdepth = 0;
    macroexpansions = 0;
    cputype = CPU_EZ80;
    listing = list_enabled || consolelist_enabled;
    
    // Assemble input to output
    begin = clock();
#if defined(AGONDEV) && defined(EZ80ASM_BENCHMARK)
    IO(0x40) = 0; // Emulator cycle counter, never enabled in release builds.
#endif
    assemble(inputfilename);
#if defined(AGONDEV) && defined(EZ80ASM_BENCHMARK)
    IO(0x41) = 0;
#endif
    end = clock();

    ioClose();

    if(errorcount) return EXIT_ERROR;
#ifdef AGONDEV
    // MOS already measures hundredths of a second.
    clock_t ticks = end - begin;
    printText("Wrote %s, %d bytes\nDone in %lu.%02u seconds\n", outputfilename,
              getOutputSize(), (unsigned long)(ticks / CLOCKS_PER_SEC),
              (unsigned)((ticks % CLOCKS_PER_SEC) * 100 / CLOCKS_PER_SEC));
#else
    printf("Wrote %s, %d bytes\nDone in %.2f seconds\n",outputfilename, getOutputSize(), (double)(end - begin) / CLOCKS_PER_SEC);
#endif

    if(exportsymbols) saveGlobalLabelTable();
    if(displaystatistics) displayStatistics();

    return EXIT_SUCCESS;
}
