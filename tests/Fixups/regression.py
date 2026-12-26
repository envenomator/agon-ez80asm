"""Single-pass regression cases, with independent byte and listing expectations.

Run with the normal binary or a build with -DOUTPUT_BUFFERSIZE=7 to force
cross-window reads/writes even for short instructions. No external packages.
"""
import pathlib
import re
import subprocess
import sys
import tempfile

assembler = pathlib.Path(sys.argv[1]).resolve()
options = sys.argv[2:]
checks = 0


def objects(text):
    result = bytearray()
    for line in text.splitlines():
        if re.match(r'^(?:[0-9A-F]{6}| {6}) ', line):
            for field in range(4):
                token = line[7 + 3 * field:10 + 3 * field]
                if re.fullmatch(r'[0-9A-F]{2} ', token):
                    result.append(int(token[:2], 16))
    return bytes(result)


def check(source, expected=None, error=None, files=None, flags=()):
    global checks
    with tempfile.TemporaryDirectory(prefix='ez80-fixups-') as directory:
        root = pathlib.Path(directory)
        (root / 'test.s').write_text(source)
        for name, content in (files or {}).items():
            (root / name).write_bytes(content)
        command = [str(assembler), 'test.s', '-c', *options, *flags]
        result = subprocess.run(command, cwd=root, capture_output=True, text=True)
        if error:
            assert result.returncode == 1, (source, result.returncode, result.stdout, result.stderr)
            assert error.lower() in result.stdout.lower(), result.stdout
            assert not (root / 'test.bin').exists()
        else:
            assert result.returncode == 0, (source, result.stdout, result.stderr)
            assert (root / 'test.bin').read_bytes() == expected, (source, (root / "test.bin").read_bytes()[:32].hex(), expected[:32].hex(), result.stdout)
            if '-l' in command:
                assert objects((root / 'test.lst').read_text()) == expected, source
            if '-d' in command:
                assert objects(result.stdout) == expected, (source, (root / "test.bin").read_bytes()[:32].hex(), expected[:32].hex(), result.stdout)
                if '-l' not in command:
                    assert not (root / 'test.lst.tmp').exists()
        assert not (root / 'test.lbl').exists()
        checks += 1


# Data widths, expressions involving several unknowns, bracket evaluation and $.
check('org 0\ndb last-first\ndw last\ndl last\ndw32 last+[$-first]\nfirst: db 0\nlast: db 42\n',
      bytes.fromhex('01 0b 00 0b 00 00 07 00 00 00 00 2a'), flags=('-l', '-d'))
# Both operands deferred, signed index displacement, and opcode-embedded values.
check('ld (ix-disp), val\nbit bitno,(iy+disp)\nrst vec\nim mode\n'
      'disp: equ 3\nval: equ 42\nbitno: equ 5\nvec: equ 56\nmode: equ 2\n',
      bytes.fromhex('dd 36 fd 2a fd cb 03 6e ff ed 5e'))
check('org 0\njr target\nnop\ntarget: djnz target\n', bytes.fromhex('18 01 00 10 fe'))
check('org 0\nrelocate $8000\njr target\ndl target\ntarget: db 9\nendrelocate\n',
      bytes.fromhex('18 03 05 80 00 09'))
# Distinct global scopes and independent macro expansion scopes.
check('org 0\none: \njr @end\n@end: nop\ntwo:\njr @end\n@end: nop\n',
      bytes.fromhex('18 00 00 18 00 00'))
check('macro foo\njr @end\ndb 3\n@end: nop\nendmacro\nfoo\nfoo\n',
      bytes.fromhex('18 01 03 00 18 01 03 00'))
check('org 0\njr @f\n@@: db 1\njr @b\njr @n\n@@: db 2\n',
      bytes.fromhex('18 00 01 18 fd 18 00 02'))
check('org 0\ndl target\ninclude "child.s"\ntarget: db 7\n',
      bytes.fromhex('04 00 00 08 07'), files={'child.s': b'db value\nvalue: equ 8\n'})
# Sparse ranges sharing a row, reversed opcode/displacement order, a
# repeated patch and a long unpatched tail still printed in console mode.
check('db 1,v,2,v,3,4,5,6,7,8,9\nbit bno,(iy+disp)\nblkb 9,v\n'
      'v: equ 42\nbno: equ 5\ndisp: equ 3\nblkb 2048,7\n',
      bytes([1,42,2,42,3,4,5,6,7,8,9]) + bytes.fromhex('fd cb 03 6e') +
      b'*' * 9 + bytes([7]) * 2048, flags=('-l', '-d'))
# Repeated initializers have one fixup regardless of their length. Fields at
# 65535 straddle the default window boundary; final patch revisits the tail.
for size in (65535, 65536, 65537, 131075):
    check(f'blkb {size}, value\nvalue: equ 90\n', b'Z' * size)
check('org 0\ndl target\nblkb 65532, 0\ndl target\nblkb 65534, 0\ntarget: db 4\n',
      bytes.fromhex('00 00 02') + bytes(65532) + bytes.fromhex('00 00 02') + bytes(65534) + b'\x04')
# Pending DS/ALIGN spans affect file offsets, while trailing DS stays omitted.
check('org 0\ndb 1\nds 7\ndl target\nalign 16\ndb 2\ntarget: db 3\nds 100\n',
      b'\x01' + b'\xff' * 7 + bytes.fromhex('11 00 00') + b'\xff' * 5 + b'\x02\x03')
check('org 0\ndl target\nds 3\nincbin "blob"\ntarget: db 1\n',
      bytes.fromhex('09 00 00 ff ff ff') + b'abc\x01', files={'blob': b'abc'})
check('ld a, 100/[denom-1]\ndenom: equ 5\n', bytes.fromhex('3e 19'))
check('ld a, absent\n', error='identifier')
check('jr target\nblkb 128, 0\ntarget: nop\n', error='relative')
check('ld a,(ix+disp)\ndisp: equ 128\n', error='offset exceeded')
check('bit bitno,a\nbitno: equ 8\n', error='bit')
check('im mode\nmode: equ 3\n', error='interrupt')
check('rst vec\nvec: equ 9\n', error='restart')
check('ld a, 1/value\nvalue: equ 0\n', error='division by zero')
check('ds count\ncount: equ 2\n', error='identifier')
check('value: equ later\nlater: equ 3\n', error='identifier')
# Direct-symbol records share one undefined node, which a definition fills.
check('org 0\ndl later\ndl later\ndb later+1\nlater: db 9\n',
      bytes.fromhex('07 00 00 07 00 00 08 09'))
check('db value\nvalue: equ 1\nvalue: equ 2\n', error='defined')
# Exercise both sides of the native/wide suffix conversion boundary.
check('dw32 ABCDEFh,1234567h,FFFFFFFFh,100000000h\n'
      'dw32 111111111111111111111111b,1000000000000000000000000b\n',
      bytes.fromhex('ef cd ab 00 67 45 23 01 ff ff ff ff 00 00 00 00 ff ff ff 00 00 00 00 01'))
# Forward opcode fields must validate before narrowing to one byte.
for i in range(8):
    check(f'bit index,a\nrst vector\nindex: equ {i}\nvector: equ {8*i}\n',
          bytes([0xcb, 0x47 + 8*i, 0xc7 + 8*i]))
for i, opcode in enumerate((0x46, 0x56, 0x5e)):
    check(f'im mode\nmode: equ {i}\n', bytes([0xed, opcode]))
check('bit index,a\nindex: equ 256\n', error='bit')
check('im mode\nmode: equ 256\n', error='interrupt')
check('rst vector\nvector: equ 256\n', error='restart')

# Fast literals retain suffix precedence, $, signed and full-width values.
check('org 0\ndb 0bh,101b,0x2a\ndw32 -1\ndl $\n',
      bytes.fromhex('0b 05 2a ff ff ff ff 07 00 00'))
# The simple resolver must report the use site, not the most recent file/scope.
check('include "child.s"\nnop\n', error='File "child.s" line 2',
      files={'child.s': b'nop\ndb missing\n'})
check('macro load\ndb missing\nendmacro\nload\n', error='Macro [load]')
check('one:\ndb @missing\ntwo:\n@missing: equ 7\n', error='identifier')
# Identical labels before the first global remain local to their source file.
check('include "a.s"\ninclude "b.s"\n', bytes([3, 4]),
      files={'a.s': b'db @value\n@value: equ 3\n',
             'b.s': b'db @value\n@value: equ 4\n'})
# Cursor writes must retain prefix/displacement ordering and pending padding.
check('org 0\ndb 0\nds 3\nld.lil ix,target\nbit bitno,(iy+disp)\ntarget: nop\n'
      'bitno: equ 5\ndisp: equ 2\n',
      bytes.fromhex('00 ff ff ff 5b dd 21 0e 00 00 fd cb 02 6e 00'))
# Direct first operands must agree with the general path (extra whitespace).
# C is both a register and a condition. Register prefixes in labels and
# expressions must continue through the ordinary expression parser.
for gap in (' ', '  '):
    check(f'ld{gap}A,b\nld{gap}b ,c\nld{gap}C,d\nld{gap}d,e\nld{gap}E,h\n'
          f'ld{gap}h,l\nld{gap}L,a\npush{gap}Bc\npush{gap}DE\npush{gap}hL\n'
          f'push{gap}Af\npush{gap}iX\npush{gap}Iy\nld{gap}Sp,hl\n',
          bytes.fromhex('78 41 4a 53 5c 65 6f c5 d5 e5 f5 dd e5 fd e5 f9'))
    check(f'jr{gap}C ,done\njr{gap}nC,done\njr{gap}Z,done\njr{gap}Nz,done\n'
          f'done: ret{gap}c\t; carry\nret{gap}Z; zero\n',
          bytes.fromhex('38 06 30 04 28 02 20 00 d8 c8'))
check('org 0\njr hl_next\njr bc_next+1\nhl_next: nop\nbc_next: nop\n',
      bytes.fromhex('18 02 18 02 00 00'))
check('ld hl,\n', error='missing operand')
check('ld c,a,b\n', error='too many')

# The first operand may bypass tokenization. Extra whitespace forces the
# general path. Both paths must agree on values, delimiters and fixups.
for gap in (' ', '  '):
    check(f'cp{gap}0XfE; comment\nsub{gap}#0A\nand{gap}%1010\nor{gap}0B11\n'
          f'xor{gap}7fH\ncp{gap}42\ncp{gap}0bh\ncp{gap}0b1h\n',
          bytes.fromhex('fe fe d6 0a e6 0a f6 03 ee 7f fe 2a fe 0b fe b1'))
    check(f'ld{gap}(0x123456),a\nld{gap}($abcd) ,hl\nout{gap}(0Xfe), a\n'
          f'bit{gap}3 ,(iy+4)\nres{gap}7,b\nset{gap}0,(hl)\nim{gap}2\nrst{gap}0x18\n',
          bytes.fromhex('32 56 34 12 22 cd ab 00 d3 fe fd cb 04 5e cb b8 cb c6 ed 5e df'))
    check(f'org 0\njr{gap}$\nrelocate $8000\njp{gap}$\nendrelocate\n'
          f'jp{gap}0xFFFFff\njp{gap}%111111111111111111111111\n',
          bytes.fromhex('18 fe c3 00 80 00 c3 ff ff ff c3 ff ff ff'))
    check(f'cp{gap}0xZ\ncp{gap}0b2\ncp{gap}1+later\nld{gap}(0x20+later),a\n'
          '0xZ: equ 1\n0b2: equ 2\nlater: equ 3\n',
          bytes.fromhex('fe 01 fe 02 fe 04 32 23 00 00'))
check('bit 0x08,a\n', error='0x08')
check('im %11\n', error='%11')
check('rst #09\n', error='#09')
check('ld (0x1234,a\n', error='bracket')
check('ld (0x1234),\n', error='missing operand')

# No operand state (fixup, suffix, index or displacement) may survive
# directives, a label-only line, comments and instructions of different arity.
check('org 0\nld.lil ix,target\n; comment\n\nvalue: equ 7\n'
      'db value\ntarget:\nnop\nld a,(iy+2)\ninc a\nret\n',
      bytes.fromhex('5b dd 21 07 00 00 07 00 fd 7e 02 3c c9'))
# Mnemonic scanning must preserve dots in labels, split suffixes only on
# instructions and leave separators inside directive strings and literals.
check('  ; ignored\n\torg 0\n\tentry.name: ld.lil hl,entry.name ; comment\n'
      '  .db "a,;=",\';\'\n', bytes.fromhex('5b 21 00 00 00') + b'a,;=;')
# Two-term arithmetic, including 24-bit carries and deferred operands.
check('dw32 0xFFFFFF + 1,0x0-1,0x8000 + 16,0xffffffff-1\n',
      bytes.fromhex('00000001 ffffffff 10800000 feffffff'))
check("db 'A'+80H,'+'-1,0b11 + 12,15-9\n", bytes.fromhex('c1 2a 0f 06'))
check('org 0\ndb finish-start,finish - 1,0x10 + start\n'
      'start: db finish-start\nfinish: db start+2\n', bytes([1, 3, 19, 1, 5]))
# Preserve left-to-right evaluation, grouping and unary signs.
check('db 2+3*4,2+[3*4],9+-2,0x10 - -2\n', bytes([20, 14, 7, 18]))
check('db 0x10 + missing\n', error='identifier')
check('ds missing-1\nmissing: equ 3\n', error='identifier')
# A fixed prefix can straddle the seven-byte test window. Check deferred
# padding and a forward reference immediately after the two-byte opcodes.
check('org 0\ndb 1,2,3,4,5,6\nrlc d\nldir\nneg\nmlt de\n'
      'jp target\ntarget: srl c\n',
      bytes.fromhex('01 02 03 04 05 06 cb 02 ed b0 ed 44 ed 5c c3 12 00 00 cb 39'))
check('org 0\nfillbyte 0x55\nds 3\nrl (hl)\nrrc a\nout (0xfe),a\nor (hl)\n',
      bytes.fromhex('55 55 55 cb 16 cb 0f d3 fe b6'))
check('bit n,b\nres n,(hl)\nset n,(iy+1)\nn: equ 3\n',
      bytes.fromhex('cb 58 cb 9e fd cb 01 de'))
# NOP, RRD and both macro names share a mnemonic hash bucket. Verify
# full case-insensitive comparisons through the entire collision chain.
check('macro agk\ndb 1\nendmacro\nmacro AyN\ndb 2\nendmacro\n'
      'aYn\nnOp\nAGK\nRrD\n', bytes.fromhex('02 00 01 ed 67'))
check('macro aGk\nnop\nendmacro\naZc\n', error='Invalid mnemonic')
# Short names, a shared prefix, a suffix and a directive with digits.
check('macro q\ndb 1\nendmacro\nmacro ldmore\ndb 2\nendmacro\n'
      'Q\nLdMore\nLd.SiS hl,0x1234\nLdIr\n.Dw32 3\n',
      bytes.fromhex('01 02 40 21 34 12 ed b0 03 00 00 00'))
# IX/IY offsets, signed boundaries, spacing and non-indirect LEA.
check('ld (iX+8),a\nld (IY-12), b\nld c,(Ix + 0)\n'
      'ld a,(iy-128)\nld a,(ix+127)\nlea ix,iy + 32\n',
      bytes.fromhex('dd 77 08 fd 70 f4 dd 4e 00 fd 7e 80 dd 7e 7f ed 54 20'))
# A digit prefix alone does not determine the displacement. Resolve
# full expressions, numeric suffixes and forward references normally.
check('ld (ix+2+3),a\nld a,(iy-10h)\nld (iy- delta),42\n'
      'bit 3,(ix+delta+1)\ndelta: equ 4\n',
      bytes.fromhex('dd 77 05 fd 7e f0 fd 36 fc 2a dd cb 05 5e'))
check('ld a,(iy-129)\n', error='offset exceeded')
check('ld a,(ix+128)\n', error='offset exceeded')
# Repeated initializers must retain byte order across split units, partial
# listing rows, deferred padding, and the final address after each block.
check('org 0\nfillbyte 0x55\nds 3\nblkb 5\nblkw 5,0x1234\n'
      'blkp 5,0xabcdef\nblkl 5,0x89abcdef\ndl $\n',
      b'U' * 8 + bytes.fromhex('3412') * 5 + bytes.fromhex('efcdab') * 5 +
      bytes.fromhex('efcdab89') * 5 + bytes([53, 0, 0]))
check('org 0\ndb 1\nblkw 5,v\nblkp 9,v+1\nblkl 4,v\nv: equ 0x1234\n',
      b'\x01' + bytes.fromhex('3412') * 5 + bytes.fromhex('351200') * 9 +
      bytes.fromhex('34120000') * 4, flags=('-l',))
check('org 0\ndb 1\nblkb 0,256\nblkw 0,0\nblkp 0,0\nblkl 0,0\n'
      'db 2\nds 5\nblkb 0,42\n', bytes([1, 2]))
# The first three-byte value straddles the 64 KiB boundary.
check('blkb 65535,0x55\nblkp 21847,0x123456\nblkl 2,-2\nret\n',
      b'U' * 65535 + bytes.fromhex('563412') * 21847 +
      bytes.fromhex('feffffff') * 2 + b'\xc9')
print(f'{checks} fixup cases passed')
