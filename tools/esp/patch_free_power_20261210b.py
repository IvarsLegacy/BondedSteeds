"""Bonded Steeds fix 10.12.(b): make the Call Horse power completely free in an EXISTING BondedSteeds.esp.
SPEL 0x800: cost 0 + flag 'manual cost calc' (0x1), lesser power, fire and forget, self.
MGEF 0x801: base cost 0, no magic school, min skill 0.
Usage: python -B patch_free_power_20261210b.py <in.esp> [<out.esp>] [--dry-run]
       Without out.esp nothing is written (same as --dry-run). Never point out.esp into the game Data folder while
       Skyrim is running; the install script install_fix_20261210b.py copies the finished file with a backup.
(The builder bs_build.py produces the same records; this script exists to patch / verify a single file.)"""
import struct, sys
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # esplib.py
from esplib import Plugin

args = [a for a in sys.argv[1:] if not a.startswith('--')]
dry = '--dry-run' in sys.argv or len(args) < 2
if not args:
    sys.exit(__doc__)
p = Plugin(args[0])
OWN = p.own << 24
changes = []
for r in p.records():
    sig, fid = bytes(r[1][0:4]), r[3]
    if sig == b'SPEL' and fid == OWN | 0x800:
        for f in r[4]:
            if f[0] == b'SPIT':
                v = bytearray(f[1]); before = v.hex()
                cost, flags, typ = struct.unpack_from('<III', v, 0)
                struct.pack_into('<II', v, 0, 0, flags | 0x1)
                struct.pack_into('<I', v, 8, 3); struct.pack_into('<I', v, 16, 1); struct.pack_into('<I', v, 20, 0)
                f[1] = bytes(v)
                changes.append(f'SPEL {fid:08X} SPIT cost {cost}->0 flags {flags:#x}->{flags | 1:#x} type {typ}->3 (lesser power), cast F&F, self'
                               + ('' if before != v.hex() else ' (already ok)'))
    if sig == b'MGEF' and fid == OWN | 0x801:
        for f in r[4]:
            if f[0] == b'DATA':
                v = bytearray(f[1]); before = v.hex()
                base, school, minsk = struct.unpack_from('<f', v, 4)[0], struct.unpack_from('<i', v, 12)[0], struct.unpack_from('<I', v, 40)[0]
                struct.pack_into('<f', v, 4, 0.0); struct.pack_into('<i', v, 12, -1); struct.pack_into('<I', v, 40, 0)
                f[1] = bytes(v)
                changes.append(f'MGEF {fid:08X} base cost {base:g}->0 school {school}->-1 min skill {minsk}->0' + ('' if before != v.hex() else ' (already ok)'))
for c in changes: print(c)
if len(changes) != 2:
    sys.exit('ERROR: SPEL 0x800 / MGEF 0x801 not found - wrong file?')
if dry:
    print('dry run - nothing written')
else:
    if 'skyrim special edition\\data' in args[1].lower().replace('/', '\\'):
        print('note: writing into the game Data folder')
    p.save(args[1], esl=True)
    print('written', args[1])
