"""Compare the assembler's supported conversions with the host C library."""
from pathlib import Path
import subprocess
import tempfile

src = Path(__file__).resolve().parents[2] / "src"
probe = r'''
#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "console.h"

bool coloroutput;

#define CHECK(...) do { \
    int length = snprintf(expected, sizeof(expected), __VA_ARGS__); \
    assert(length >= 0 && (size_t)length < sizeof(expected)); \
    for(size_t n = 0; n <= (size_t)length + 2; ++n) { \
        memset(actual, '#', sizeof(actual)); \
        size_t used = formatText(actual, n, __VA_ARGS__); \
        assert(used == (n == 0 ? 0 : n <= (size_t)length ? n - 1 : (size_t)length)); \
        assert(!memcmp(actual, expected, used)); \
        if(n) assert(actual[used] == 0); \
        assert(actual[n] == '#'); \
    } \
} while(0)

int main(void) {
    char actual[256], expected[256];
    CHECK("%s%c %% %s", "Args: ", 'A', "");
    CHECK("%d %6d %06d %d", INT_MIN, -12, -9, INT_MAX);
    CHECK("%04u %04u %u %6lu", 0u, 42u, UINT_MAX, ULONG_MAX);
    CHECK("%06X %02X %x %X", 0xabcU, 0u, UINT_MAX, UINT_MAX);
    CHECK("%s $%x\r\n", "label", 0xabcdefU);
    CHECK("%lu.%02u seconds", 123UL, 5u);
    printText("%s: %d %c %06X\n", "test", -12, 'A', 0xabcU);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "formatting"
    subprocess.run(["cc", "-std=c99", "-DUNIX", "-I", src, src / "console.c",
                    "-x", "c", "-", "-o", exe], input=probe, text=True, check=True)
    assert subprocess.check_output([exe], text=True) == "test: -12 A 000ABC\n"
