"""Exercise register and condition-code opcode fields; pass a host assembler."""
import pathlib,runpy
check=runpy.run_path(str(pathlib.Path(__file__).with_name('regression.py')))['check']
registers=[('b',0),('c',1),('d',2),('e',3),('h',4),('l',5),('a',7)]
s='';expected=bytearray()
for dst,d in registers:
    for src,r in registers:
        s+='ld '+dst+','+src+'\n';expected.append(0x40+d*8+r)
    s+='ld '+dst+',$23\n';expected.extend([0x06+d*8,0x23])
check(s,bytes(expected))
s='assume adl=1\n';expected=bytearray()
for i,r in enumerate(['bc','de','hl','sp']):
    s+='ld '+r+',$1234\n';expected.extend([0x01+i*16,0x34,0x12,0])
for i,r in enumerate(['bc','de','hl','af']):
    s+='push '+r+'\n';expected.append(0xc5+i*16)
check(s,bytes(expected))
s='assume adl=1\n';expected=bytearray()
for i,cc in enumerate(['nz','z','nc','c','po','pe','p','m']):
    s+='jp '+cc+',$123456\ncall '+cc+',$123456\nret '+cc+'\n'
    expected.extend([0xc2+i*8,0x56,0x34,0x12,0xc4+i*8,0x56,0x34,0x12,0xc0+i*8])
check(s,bytes(expected))
# The general register forms include A and preserve signed index displacements.
s = ''
expected = bytearray()
for reg, index in registers:
    s += f'ld {reg},(hl)\nld (hl),{reg}\nld {reg},(ix+delta)\nld (iy-delta),{reg}\n'
    expected.extend([0x46 + 8*index, 0x70 + index,
                     0xdd, 0x46 + 8*index, 3, 0xfd, 0x70 + index, 0xfd])
check(s + 'delta: equ 3\n', bytes(expected))
# Single-byte emission must define labels, flush deferred padding and leave
# following prefixed instructions and forward references at the proper offsets.
check('org 0\nld hl,dest\nds 2\ndest: ld c,a\ninc b\nret nz\nld.lil sp,dest\n',
      bytes.fromhex('21 06 00 00 ff ff 4f 04 c0 5b 31 06 00 00'))
# Overlapping LD forms must retain the short HL encoding. SBC HL,rr
# must remain distinct from SBC A,r, implicit A and indexed forms.
for cpu in ('Z80', 'Z180', 'EZ80'):
    setup = f'.cpu {cpu}\n'
    if cpu == 'EZ80':
        setup += 'assume adl=0\n'
    check(setup + 'ld hl,($1234)\nld ($1234),hl\n'
          'ld sp,hl\nld (hl),a\nld a,(hl)\nld (ix-1),c\nld c,(iy+1)\n'
          'sbc hl,bc\nsbc hl,de\nsbc hl,hl\nsbc hl,sp\nsbc a,b\nsbc c\nsbc a,(ix+2)\n',
          bytes.fromhex('2a 34 12 22 34 12 f9 77 7e dd 71 ff fd 4e 01 '
                        'ed 42 ed 52 ed 62 ed 72 98 99 dd 9e 02'))
print('8 additional opcode-field cases passed')
