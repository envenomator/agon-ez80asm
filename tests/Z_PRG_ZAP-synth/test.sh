#!/bin/bash
set -e
cd tests
trap 'rm -f synth.bin' EXIT
rm -f synth.bin
"../$ASMBIN" synth.s "$@" -c
cmp synth.bin synth.expect
