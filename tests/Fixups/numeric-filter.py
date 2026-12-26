"""Numeric-looking labels and valid literal spellings; pass a host assembler."""
import pathlib,runpy
check=runpy.run_path(str(pathlib.Path(__file__).with_name('regression.py')))['check']
check('db ordinary,2b,123abc,Finish\nordinary: equ 1\n2b: equ 2\n123abc: equ 3\nFinish: equ 4\n',bytes([1,2,3,4]))
check('dw FACEh\ndb 101b,0bh,0x2a,$2a,#2a,%101,42\n',bytes.fromhex('ce fa 05 0b 2a 2a 2a 05 2a'))
check('scope:\ndb @name\n@name: equ 7\n',bytes([7]))
check('db ordinary_missing\n',error='identifier')
check('FACEh: equ 1\n',error='label')
# A deferred expression must retain every delimiter through nested evaluation.
check('dw [later+[2*3]]+1,later-2\nlater: equ 10\n',bytes.fromhex('11 00 08 00'))
check("db 0,09,99,10+2,'+',']',80H,$Af,#bC,0bh\n",bytes([0,9,99,12,43,93,128,175,188,11]))
check('db G0h,FFB,Abh,2b\nG0h: equ 1\nFFB: equ 2\n2b: equ 3\n',bytes([1,2,171,3]))
# Alternate deferred and immediate data without carrying a fixup to the next item.
check('db later,0, $Af ,#10,ABh,255,later+1, 9 ;tail\nlater: equ 6\n',
      bytes([6,0,175,16,171,255,7,9]))
check('dw 9999,10000,0bh,01h+1\ndl 42,0001\ndw32 0,65536\n',
      bytes.fromhex('0f 27 10 27 0b 00 02 00 2a 00 00 01 00 00 00 00 00 00 00 00 01 00'))
check('db 1,"a,b", 2, 3 + 4, [1+1], $10+1, 10b\n',bytes([1,97,44,98,2,7,2,17,2]))
check('db 42, ; missing\n',error='missing')
check('db 42=7\n',error='list')
print('13 additional numeric-filter cases passed')
