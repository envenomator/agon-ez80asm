# Running the corpus

Build `bin/ez80asm`, then run from the repository root:

```sh
./test.sh
./test.sh -l
```

Each category keeps its own readable `test.sh` and assembly fixtures in `tests/`.
Only `.s` files are selected; include files should retain another extension.

## Agon emulator cycle benchmarks

The host suite works without the emulator. To measure BBC BASIC, Rokky and
[ZAP’s synthetic instruction workload](Z_PRG_ZAP-synth/README.md),
put AgonDev (including `agondev-config`) on PATH and use a Fab Agon Emulator
distribution with the CLI cycle counter, firmware and
`sdcard/mos/emulator_exit_success.bin`. Set the executable path if
`agon-cli-emulator` is not on PATH.

```sh
export AGON_EMULATOR=/path/to/agon-cli-emulator
./test.sh --cycles                         # standalone, no host build needed
./test.sh --cycles -l                      # listing generation
./test.sh --cycles --both --csv before.csv # both modes, before a change
./test.sh --cycles --both --baseline before.csv --csv after.csv
```

Use `./test.sh --cycles --program synth` to isolate the synthetic benchmark.
For a CSV saved before synth was added, select the two original programs
with `--program bbc --program rok` or record a new three-program baseline.

Use `./test.sh --cycles --program p2` for the optional 256 KiB output test
from [ZAP’s hardware kit](https://github.com/avalonbits/zap/blob/3330e582ea7772ca19754d62613734d3f6df869a/test/hwkit.sh#L140-L157).
The runner recreates `p2-256k.s` with CRLF endings and checks all 262,145
bytes independently. Each of 64 BLKB directives writes 4,096 copies of
0x5A. The final RET (0xC9) starts the fifth 64 KiB output window.
The 1 MiB variant repeats the same block four times as often.
Use the default no-listing mode to match the published workload.
The emulator does not model physical SD-card write times.

To run the benchmark after the host suite passes, build the host assembler
and use `AGON_CYCLES=1 ./test.sh` or `AGON_CYCLES=1 ./test.sh -l`.
Use the standalone form for additional benchmark options.

The runner builds a temporary Agon executable with markers around
`assemble()` and boots a fresh temporary SD card per sample. It uses
unthrottled emulation and guest CPU cycles, not wall time. Startup, final
reporting and file closure after assembly are outside the measured interval.
Normal builds have no markers. Do not deploy the instrumented build to hardware.

Each run must finish within 90 seconds, report one cycle count and match the
checked-in `.expect` binary or the generated p2 reference. Listing hashes must agree across runs and with
the supplied baseline. The CSV records each sample and the median, minimum
and maximum per program and mode. Positive change means more cycles (slower).
Keep the emulator, MOS, compiler and fixtures fixed for comparisons.

By default the runner reports timing changes without failing on them.
For a performance gate, choose a tolerance above observed run-to-run noise.

```sh
./test.sh --cycles --both --baseline before.csv --runs 5 --max-regression 0.5
```

This fails if any median increases by more than 0.5%. Use an odd number of
runs (default 3). See `./test.sh --cycles --help` for all options.

## Positive cases

Add `name.s` and `name.expect`. The latter contains the expected raw output bytes.
The runner requires exit status zero and compares the binary when `.expect` exists.
A missing binary or comparison-tool failure is a failure, not a match.
Some historical smoke tests intentionally have no expected binary.

## Negative cases

Place the source in the appropriate `Errors_*` category. The runner requires
exit status 1 (an assembler error), and no remaining output binary. A crash or
missing executable must fail the test suite.

An optional `name.error` contains a single diagnostic substring, matched literally
and case-insensitively against the assembler output. Use this when a test should
verify a particular error rather than accepting any assembler error.

## Specialized fixup tests

`Fixups/test.sh` explicitly lists the existing integration and host-probe scripts.
The integration tests receive the selected assembler and command-line flags.
The host probes build their own binaries for allocator/I/O failure injection,
tiny output windows and numeric/tokenizer comparisons. They require Python 3 and
`cc` with AddressSanitizer and UndefinedBehaviorSanitizer support. Their internal
compiler/test options are intentionally independent of `./test.sh` arguments.

## Boundary fixtures

- `Opcodes/displacement_forward_boundaries`: IX/IY forward `.equ` values at
  -128, -1, 0 and 127, an expression, and stores with both operands deferred.
- `Errors_opcodes/forward_*`: deferred displacement outside either limit.
- `Labels/*_positive_limit` and `*_negative_limit`: JR, JR NZ and DJNZ at
  their exact signed-byte limits; corresponding overflow cases are negative tests.
- `Opcodes/forward_adl_switch` and `forward_suffix_adl_switch`: instruction
  widths remain those selected at emission despite later ADL changes.

Fixture paths above are relative to each category's `tests/` directory.
