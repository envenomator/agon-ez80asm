"""Measure assemble() on the Agon CLI emulator using the corpus fixtures."""
import argparse
import csv
import hashlib
import os
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PROGRAMS = {
    "bbc": ("Z_PRG_Agon-bbc-basic-v", "bbcbasicvez"),
    "rok": ("Z_PRG_Agon-Rokky", "rokky"),
    "synth": ("Z_PRG_ZAP-synth", "synth"),
}
FIELDS = ("program", "mode", "median_cycles", "min_cycles", "max_cycles",
          "samples", "listing_sha256")


def build(work):
    # Fresh objects keep the counter writes out of normal and release builds.
    shutil.copytree(ROOT / "src", work / "src")
    makefile = work / "Makefile-agon"
    shutil.copyfile(ROOT / "Makefile-agon", makefile)
    with makefile.open("a") as out:
        out.write("\nCFLAGS += -DEZ80ASM_BENCHMARK\n")
    result = subprocess.run(["make", "-f", makefile.name], cwd=work,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors="replace"))
    return work / "bin/ez80asm.bin"


def measure(emulator, binary, program, listing, timeout):
    folder, name = PROGRAMS[program]
    fixture = ROOT / "tests" / folder / "tests"
    with tempfile.TemporaryDirectory() as tmp:
        sd = Path(tmp)
        (sd / "bin").mkdir()
        (sd / "mos").mkdir()
        shutil.copyfile(binary, sd / "bin/bench.bin")
        shutdown = "emulator_exit_success"
        shutil.copyfile(emulator.parent / "sdcard/mos" / (shutdown + ".bin"),
                        sd / "mos" / (shutdown + ".bin"))
        case = sd / program
        shutil.copytree(fixture, case, ignore=shutil.ignore_patterns(
            "*.output", "*.expect", "*.lst", "*.symbols", name + ".bin"))
        command = f"bench {name}.s -c" + (" -l" if listing else "")
        commands = [f"cd /{program}", command, "cd /", shutdown, ""]
        (sd / "autoexec.txt").write_bytes("\r\n".join(commands).encode("ascii"))
        result = subprocess.run([str(emulator), "--sdcard", str(sd), "-z", "-u"],
                                cwd=emulator.parent, input=b"", stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=timeout)
        log = result.stdout.decode(errors="replace")
        counts = re.findall(r"(\d+) CPU cycles elapsed", log)
        if (result.returncode or len(counts) != 1 or int(counts[0]) <= 0
                or f"Wrote {name}.bin," not in log or "Done in " not in log):
            raise RuntimeError(f"{name}: expected one completed assembly and cycle count\n{log[-1500:]}")
        if (case / (name + ".bin")).read_bytes() != (fixture / (name + ".expect")).read_bytes():
            raise RuntimeError(f"{name}: output differs from corpus reference")
        digest = ""
        if listing:
            data = (case / (name + ".lst")).read_bytes()
            if not data:
                raise RuntimeError(f"{name}: empty listing")
            digest = hashlib.sha256(data).hexdigest()
        return int(counts[0]), digest


def read_baseline(path):
    rows = {}
    if path:
        with path.open(newline="") as src:
            for row in csv.DictReader(src):
                key = row["program"], row["mode"]
                if key in rows or int(row["median_cycles"] or 0) <= 0:
                    raise ValueError(f"duplicate or invalid baseline for {key}")
                rows[key] = row
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emulator", default=os.environ.get("AGON_EMULATOR", "agon-cli-emulator"))
    parser.add_argument("--runs", type=int, default=3, help="odd samples per case (default 3)")
    parser.add_argument("--timeout", type=int, default=90, help="seconds per emulator run")
    parser.add_argument("--program", choices=PROGRAMS, action="append",
                        help="select one program (repeatable, default all)")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("-l", "--listing", action="store_true")
    modes.add_argument("--both", action="store_true", help="with and without listings")
    parser.add_argument("--csv", type=Path, help="write results and raw samples")
    parser.add_argument("--baseline", type=Path, help="compare against a previous CSV")
    parser.add_argument("--max-regression", type=float, metavar="PERCENT",
                        help="fail if any median rises by more than this percentage")
    args = parser.parse_args()
    if args.runs < 1 or args.runs % 2 == 0 or args.timeout < 1:
        parser.error("use an odd positive run count and a positive timeout")
    if args.max_regression is not None and (not args.baseline or not 0 <= args.max_regression < float("inf")):
        parser.error("--max-regression requires --baseline and a finite nonnegative percentage")
    if args.baseline and args.csv and args.baseline.resolve() == args.csv.resolve():
        parser.error("choose a separate output CSV to preserve the baseline")
    exe = shutil.which(os.path.expanduser(args.emulator))
    if not exe:
        parser.error("set AGON_EMULATOR to the path of agon-cli-emulator")
    emulator = Path(exe).resolve()
    if not shutil.which("agondev-config"):
        parser.error("add the AgonDev bin directory to PATH")
    baseline = read_baseline(args.baseline)
    rows = []
    failed = False
    with tempfile.TemporaryDirectory() as tmp:
        binary = build(Path(tmp))
        print("Program       Mode        Median cycles       Min .. Max       Change")
        for listing in ([False, True] if args.both else [args.listing]):
            mode = "listing" if listing else "normal"
            for program in dict.fromkeys(args.program or PROGRAMS):
                name = PROGRAMS[program][1]
                previous = None
                samples = []
                for _ in range(args.runs):
                    count, digest = measure(emulator, binary, program, listing, args.timeout)
                    if previous is not None and digest != previous:
                        raise RuntimeError(f"{name}: inconsistent listing across runs")
                    previous = digest
                    samples.append(count)
                median = statistics.median(samples)
                change = ""
                if args.baseline:
                    if (name, mode) not in baseline:
                        raise ValueError(f"baseline missing {name} {mode}")
                    old = baseline[name, mode]
                    if old["listing_sha256"] != digest:
                        raise RuntimeError(f"{name}: listing differs from baseline")
                    ref = int(old["median_cycles"])
                    delta = (median - ref) * 100 / ref
                    change = f"{delta:+.3f}%"
                    if args.max_regression is not None and delta > args.max_regression:
                        change += " FAIL"
                        failed = True
                print(f"{name:<13} {mode:<9} {median:>12} {min(samples):>11} .. {max(samples):<11} {change}", flush=True)
                rows.append((name, mode, median, min(samples), max(samples),
                             " ".join(map(str, samples)), digest))
    if args.csv:
        with args.csv.open("w", newline="") as out:
            writer = csv.writer(out)
            writer.writerow(FIELDS)
            writer.writerows(rows)
    return int(failed)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.TimeoutExpired, csv.Error) as exc:
        sys.exit(f"Cycle benchmark failed: {exc}")
