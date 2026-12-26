"""Build a host stdio probe; verify the in-memory path and I/O-error cleanup.
Run from any directory: python3 tests/Fixups/test_window_io.py
"""
import os
import re
from pathlib import Path
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[2]
cc = os.environ.get('CC', 'cc')
with tempfile.TemporaryDirectory(prefix='ez80-window-') as directory:
    root = Path(directory)
    flags = ['-O1', '-DUNIX', '-DOUTPUT_BUFFERSIZE=65536UL', '-Wno-deprecated-declarations', '-I' + str(repo / 'src')]
    subprocess.run([cc, *flags, '-include',
                    str(repo / 'tests/Fixups/io_probe_redirect.h'), '-c',
                    str(repo / 'src/io.c'), '-o', str(root / 'io.o')], check=True)
    # Reproduce the MOS emulator's stale position without changing other streams.
    listing = root / 'listing_probe.c'
    listing.write_text('#include <stdio.h>\n#undef ftell\n#define ftell(stream) 0L\n#include "listing.c"\n')
    sources = [str(p) for p in (repo / 'src').glob('*.c') if p.name not in ('io.c', 'listing.c')]
    sources.append(str(listing))
    subprocess.run([cc, *flags, '-Dmain=assemblerMain', *sources,
                    str(repo / 'tests/Fixups/io_probe.c'), str(root / 'io.o'),
                    '-o', str(root / 'probe')], check=True)
    environment = dict(os.environ)
    environment.pop('EZ80_IO_FAIL', None)
    # Multiple changed rows per block, plus rows spanning read boundaries.
    source = 'ld a,(ix+offset) ; keep 00 FF intact\n' * 1100 + 'offset: equ 5\n'
    (root / 'test.s').write_text(source)
    result = subprocess.run([str(root / 'probe'), 'test.s', '-c', '-l', '-d'],
                            cwd=root, env=environment, capture_output=True, timeout=30)
    assert result.returncode == 0, (result.stdout[-500:], result.stderr)
    data = (root / 'test.lst').read_bytes()
    assert data.startswith(b'PC     Output      Line\n\r') and data in result.stdout
    assert len(data) > 65536 and data.count(b'keep 00 FF intact') == 1100
    assert data.count(b'DD 7E 05 ') == 1100
    assert (root / 'test.bin').read_bytes() == bytes.fromhex('dd 7e 05') * 1100
    print('Multi-block forward listing passed with ftell fixed at zero')

    # Exercise every hex pair, including leading zeroes, and a carry
    # across both low address bytes. Verify all object column widths.
    origin = 0xABFF80
    source = f'org {origin}\n' + ''.join(f'db {v}\n' for v in range(256))
    source += 'db 1,2\ndb 3,4,5\ndb 6,7,8,9,10\n'
    (root / 'test.s').write_text(source)
    subprocess.run([str(root / 'probe'), 'test.s', '-c', '-l'], cwd=root,
                   env=environment, capture_output=True, check=True, timeout=30)
    rows = (root / 'test.lst').read_text().splitlines()[-260:]
    for v in range(256):
        assert rows[v][:19] == f'{origin + v:06X} {v:02X}          ', rows[v]
    assert [r[7:19] for r in rows[-4:]] == [
        '01 02       ', '03 04 05    ', '06 07 08 09 ', '0A          ']
    assert rows[-1][:7] == '       '
    print('Hexadecimal addresses, bytes and column padding passed')

    # Consecutive decimal line numbers grow past four digits. An include
    # restarts numbering, then returns to the parent's five-digit sequence.
    (root / 'child.s').write_text('db 2\n')
    (root / 'test.s').write_text(';\n' * 9998 + 'db 1\ninclude "child.s"\ndb 3\n')
    subprocess.run([str(root / 'probe'), 'test.s', '-c', '-l'], cwd=root,
                   env=environment, capture_output=True, check=True, timeout=30)
    rows = (root / 'test.lst').read_text().splitlines()
    assert [r[19:].split()[0] for r in rows[-4:]] == ['9999', '10000', '0001*', '10001']
    assert (root / 'test.bin').read_bytes() == bytes([1, 2, 3])
    print('Buffered listing line numbers and include return passed')

    for size in (65535, 65536, 65537, 131075):
        (root / 'test.s').write_text(f'blkb {size}, value\nvalue: equ 42\n')
        result = subprocess.run([str(root / 'probe'), 'test.s', '-c'],
                                cwd=root, env=environment, text=True, capture_output=True)
        assert result.returncode == 0, result.stdout + result.stderr
        assert (root / 'test.bin').read_bytes() == b'*' * size
        counts = re.search(r'PROBE reads=(\d+) writes=(\d+) failed=(\d+)', result.stdout)
        assert counts, result.stdout + result.stderr
        assert counts[3] == '0', result.stdout
        if size > 65536:
            assert int(counts[1]) > 0, ('read hook was bypassed', result.stdout)
        if size <= 65536:
            assert 'PROBE reads=0 writes=1' in result.stdout, result.stdout
    # A full parent block must survive two child opens without a seek.
    # A spare byte lets short inputs reach EOF in a single read.
    (root / 'test.s').write_text('include "tiny.inc"\nincbin "blob"\n' +
                                 ';\n' * 9000 + 'db 2\n')
    (root / 'tiny.inc').write_text('db 1\n')
    (root / 'blob').write_bytes(b'x' * 512)
    result = subprocess.run([str(root / 'probe'), 'test.s', '-c'], cwd=root,
                            env=environment, text=True, capture_output=True)
    assert result.returncode == 0, result.stdout + result.stderr
    assert (root / 'test.bin').read_bytes() == b'\x01' + b'x' * 512 + b'\x02'
    reads = [int(n) for n in re.findall(r'INPUT read (\d+)', result.stdout)]
    assert reads[:3] == [16384, 257, 513] and len(reads) == 4, reads
    assert 'INPUT seek' not in result.stdout, result.stdout
    print('Adaptive input buffers and uninterrupted parent stream passed')

    (root / 'test.s').write_text('blkb 131075, value\nvalue: equ 42\n')
    for failure in ('read', 'write', 'seek', 'close'):
        environment = dict(os.environ, EZ80_IO_FAIL=failure)
        result = subprocess.run([str(root / 'probe'), 'test.s', '-c'],
                                cwd=root, env=environment, text=True, capture_output=True)
        assert 'failed=1' in result.stdout, (failure, 'failure hook was not reached', result.stdout, result.stderr)
        assert result.returncode == 1, (failure, result.returncode, result.stdout, result.stderr)
        assert not (root / 'test.bin').exists(), failure
    print('Window I/O: resident outputs need no reads and one write; all four I/O failure cases clean up')
