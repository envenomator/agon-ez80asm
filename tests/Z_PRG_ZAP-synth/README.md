# ZAP synthetic instruction benchmark

`tests/synth.s` is the unmodified output of ZAP's
[gen_synth.sh](https://github.com/avalonbits/zap/blob/3330e582ea7772ca19754d62613734d3f6df869a/test/bench/gen_synth.sh)
at commit `3330e582ea7772ca19754d62613734d3f6df869a`. Run
`bash test/bench/gen_synth.sh > synth.s` from that checkout to reproduce it.
The default workload cycles through 40 instruction forms 750 times and
ends with RET. It contains comments and blank lines but no labels,
forward references, macros or includes. Preserve LF endings and spacing
so cycle measurements remain comparable.

The source is 471,286 bytes. The 66,751-byte `tests/synth.expect` was
assembled with ez80asm and verified against ZAP 1.2.0 in eZ80 mode.
It crosses the default 64 KiB output window.

| File | SHA-256 |
| --- | --- |
| synth.s | `b33377209d392fdcbd9abfff72481ee273f90c4d4f0e6ad9c09e432eb1e0163f` |
| synth.expect | `bff7fa0c52fd4cebe437a0d36f764326d0b67277dcea03bdcbce201526bac0c5` |
