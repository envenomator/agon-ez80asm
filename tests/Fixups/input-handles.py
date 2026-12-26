"""Exercise open, partially exhausted and single-input handle budgets."""
from pathlib import Path
import resource
import subprocess
import sys
import tempfile


def limit_handles():
    # Standard descriptors, binary output and listing consume five slots.
    resource.setrlimit(resource.RLIMIT_NOFILE, (5 + inputs, 5 + inputs))


assembler = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix='ez80-input-') as folder:
    root = Path(folder)
    blob = bytes(range(128))
    (root / 'blob').write_bytes(blob)
    # Force every parent to resume with a partial line across the 16 KiB
    # boundary. Multiple child opens must not overwrite the saved offset.
    for depth in range(7):
        action = f'include "f{depth + 1}.inc"\n' if depth < 6 else 'incbin "blob"\n'
        second = 'include "short.inc"\n' if depth < 6 else 'db 99\n'
        padding = (';' + 'x'*195 + '\n')*42
        source = action + second + padding + 'db 77\n' + padding
        # Exercise another child open in the second block, then resume in the third.
        source += second + padding + 'db 88\n' + padding
        (root / f'f{depth}.inc').write_text(source + f'db {depth}\n')
    (root / 'short.inc').write_text('db 99\n')
    for inputs in (1, 3, 6, 8):
        result = subprocess.run([str(assembler), 'f0.inc', 'out.bin', '-c', '-l'],
                                cwd=root, preexec_fn=limit_handles, capture_output=True)
        assert result.returncode == 0, (result.stdout, result.stderr)
        assert (root / 'out.bin').read_bytes() == blob + b''.join(
            bytes([99, 77, 99, 88, depth]) for depth in reversed(range(7)))
        listing = (root / 'f0.lst').read_text()
        assert listing.count('db 77') == listing.count('db 88') == 7
        print(f'Nested sources, INCBIN and listing passed with {inputs} input slots')
