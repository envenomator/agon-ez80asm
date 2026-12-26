"""Source-line capacity, including LF and zero, across input refills."""
import pathlib
import runpy
ns = runpy.run_path(str(pathlib.Path(__file__).with_name('regression.py')))
check = ns['check']
count = 0
for flags in ((), ('-l',)):
    for ending in ('\n', '\r\n', ''):
        # CR is counted among the bytes preceding LF by the existing reader.
        content = 255 if ending == '\r\n' else 256
        line = 'db 7 ;' + 'x' * (content - 6) + ending
        check(line, b'\x07', flags=flags)
        check('include "child.s"\n', b'\x07', files={'child.s': line.encode()}, flags=flags)
        count += 2
    for ending in ('\n', '\r\n'):
        content = 255 if ending == '\r\n' else 256
        line = 'db 7 ;' + 'x' * (content - 6) + ending
        check('macro foo\n' + line + 'endmacro\nfoo\nfoo\n', b'\x07\x07', flags=flags)
        count += 1
    # Skipped lines still count for diagnostics. A comment crossing a
    # refill must stop at its own LF, even with no final LF on the code.
    check('\n;comment\n;\r\n\tdb missing\n', error='line 4', flags=flags)
    check('\n' * 16383 + ';comment\n\tdb 17', b'\x11', flags=flags)
    check(';header\n\n\v\fdb 3\r\n;tail\0db 9', b'\x03', flags=flags)
    count += 3
    # End on an exact block, then repeat with a partial line and embedded EOF.
    check(';\n'*8189 + 'db 42\n', b'*', flags=flags)
    check(';\n'*8191 + 'db 42\0db 9\n', b'*', flags=flags)
    check('include "defs.inc"\nfoo\n', error='in "defs.inc" line 2',
          files={'defs.inc': b'macro foo\ndb missing\nendmacro\n'}, flags=flags)
    blob = bytes(range(256))*65
    check('db 1\nds 2\nincbin "data"\nds 3\nincbin "empty"\n',
          b'\x01\xff\xff' + blob, files={'data': blob, 'empty': b''}, flags=flags)
    # Rewind consecutive inputs, then switch from source to binary and back.
    check('include "a.inc"\n'*2 + 'incbin "data"\n'*2 + 'include "a.inc"\n',
          b'AA' + blob*2 + b'A', files={'a.inc': b'db 65\n', 'data': blob}, flags=flags)
    check('include "a.inc"\ninclude "missing.inc"\n', error='Error opening',
          files={'a.inc': b'db 65\n'}, flags=flags)
    count += 6
    # Short indentation tails must stop at NUL, including after a refill.
    for spaces in range(8):
        pad = ' ' * spaces
        check(pad + '\tdb 3\n' + pad + '; comment\n' + pad + 'db 4\n' + pad,
              b'\x03\x04', flags=flags)
        count += 1
    check(';\n'*8191 + '    db 42', b'*', flags=flags)
    check(';\n'*8191 + '    db missing\n', error='line 8192', flags=flags)
    check(';\n'*8191 + ' ' * 257 + '\n', error='line too long', flags=flags)
    count += 3
    # Cross a refill boundary before reading a maximum-length line.
    check(';\n'*8188 + 'db 7 ;' + 'x'*250 + '\n', b'\x07', flags=flags)
    count += 1
    for ending in ('\n', '\r\n', ''):
        content = 256 if ending == '\r\n' else 257
        check(';' + 'x'*(content-1) + ending, error='line too long', flags=flags)
        count += 1
print(f'{count} additional line-boundary cases passed')
