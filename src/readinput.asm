.assume adl=1
.include "agon/mos.inc"
.section .text
.global _readFatInput

; Return the byte count on success, or -1 on a FatFS error.
; The C wrapper discards A and older MOS versions lack reliable ffs_feof.
_readFatInput:
    push ix
    ld ix, 0
    add ix, sp
    ld hl, (ix+6)
    ld de, (ix+9)
    ld bc, (ix+12)
    ld a, ffs_fread
    rst.lil 08h
    push bc
    pop hl
    pop ix
    or a
    ret z
    ld hl, -1
    ret
