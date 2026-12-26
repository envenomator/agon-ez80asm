"""Run the existing regressions plus colliding forward-symbol/definition cases.
Usage: python3 tests/Fixups/symbols.py /path/to/assembler
"""
import pathlib, re, runpy
ns = runpy.run_path(str(pathlib.Path(__file__).with_name('regression.py')))
check = ns['check']
# Generate a chain using the actual Pearson table, not assumed collisions.
source = (pathlib.Path(__file__).resolve().parents[2] / 'src/hash.c').read_text()
table = list(map(int, re.findall(r'\d+', source.split('pearson[256] = {', 1)[1].split('}', 1)[0])))
def bucket(name):
    h = 0
    for c in name.encode(): h = table[h ^ c]
    return h
names = []
for i in range(100000):
    name = 'symbol_' + str(i)
    if bucket(name) == 0: names.append(name)
    if len(names) == 16: break
assert len(names) == 16
# Each forward record is looked up again, then defined in reverse order.
text = ' assume adl=1\n org 0\n'
for name in names: text += ' dl '+name+','+name+'\n'
for i, name in reversed(list(enumerate(names))): text += name+': equ '+str(i+1)+'\n'
expected = b''.join((i+1).to_bytes(3,'little')*2 for i in range(16))
check(text, expected)
# Definitions with no forward record exercise append-at-tail directly.
text = ''.join(name+': equ '+str(i+1)+'\n' for i,name in enumerate(names))
check(text+' dl '+','.join(names)+'\n', b''.join((i+1).to_bytes(3,'little') for i in range(16)))
check(text+names[0]+': equ 42\n', error='already defined')
# A forward record must keep its exact case and scope across repeated uses.
check('db Target,target,Target\nTarget: equ 1\ntarget: equ 2\ndb target,Target\n',
      bytes([1, 2, 1, 2, 1]))
check('one:\ndb @item,@item\n@item: equ 3\ntwo:\ndb @item\n@item: equ 4\ndb @item\n',
      bytes([3, 3, 4, 4]))
# Numeric suffixes and numeric-looking names use the same expression path.
check('dw FACEh,Finish,2b\nFinish: equ 5\n2b: equ 6\ndw Finish,2b,FACEh\n',
      bytes.fromhex('ce fa 05 00 06 00 05 00 06 00 ce fa'))
# A letter-led CALL target may be a numeric literal or a case-sensitive
# forward name. The hash excludes trailing spaces and expression operators.
check('assume adl=1\ncall FACEh\ncall FISH\ncall Fish\nFISH: equ 42\nFish: equ 11\n',
      bytes.fromhex('cd ce fa 00 cd 2a 00 00 cd 0b 00 00'))
check('db Forward   ,Forward+1,Forward  ;tail\nForward: equ 7\n', bytes([7,8,7]))
check('scope:\ndb @missing\n', error='@missing')
check('call MissingTarget\n', error='MissingTarget')
print('10 additional symbol cases passed')
