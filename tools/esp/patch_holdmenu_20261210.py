"""Bonded Steeds holdmenu 10.12.: add the button "Stable & skill points..." to the hold-Activate menu MESG 0x832
of an EXISTING BondedSteeds.esp (inserted before "Cancel" -> button index 4; BS_Actions.HoldMenu opens the Prisma
stable menu with that horse selected). Idempotent (already present -> unchanged).
Usage: python -B patch_holdmenu_20261210.py <in.esp> [<out.esp>] [--dry-run]
       Without out.esp nothing is written. Never write into the game Data folder - install_holdmenu_20261210.py copies
       the finished file with a backup. (bs_build.py builds the same record.)"""
import sys
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # esplib.py
from esplib import Plugin

LABEL = b'Stable & skill points...\x00'
args = [a for a in sys.argv[1:] if not a.startswith('--')]
dry = '--dry-run' in sys.argv or len(args) < 2
if not args:
    sys.exit(__doc__)
if len(args) > 1 and r'skyrim special edition\data' in args[1].lower().replace('/', chr(92)):
    sys.exit('refusing to write into the game Data folder - use the install script')
p = Plugin(args[0])
OWN = p.own << 24
found = False
for r in p.records():
    if bytes(r[1][0:4]) == b'MESG' and r[3] == OWN | 0x832:
        found = True
        texts = [f[1] for f in r[4] if f[0] == b'ITXT']
        print('before:', [t.rstrip(b'\0').decode() for t in texts])
        if LABEL in texts:
            print('already present - unchanged')
        else:
            idx = [i for i, f in enumerate(r[4]) if f[0] == b'ITXT']
            if len(idx) != 5 or r[4][idx[-1]][1] != b'Cancel\x00':
                sys.exit('ERROR: unexpected buttons in MESG 0x832 - wrong file?')
            r[4].insert(idx[-1], [b'ITXT', LABEL])
        print('after: ', [f[1].rstrip(b'\0').decode() for f in r[4] if f[0] == b'ITXT'])
if not found:
    sys.exit('ERROR: MESG 0x832 not found - wrong file?')
if dry:
    print('dry run - nothing written')
else:
    p.save(args[1], esl=True)
    q = Plugin(args[1])
    t = [f[1].rstrip(b'\0').decode() for r in q.records() if bytes(r[1][0:4]) == b'MESG' and r[3] == (q.own << 24 | 0x832) for f in r[4] if f[0] == b'ITXT']
    if t != ['Follow me', 'Wait here', 'Saddlebags', 'Feed', 'Stable & skill points...', 'Cancel']:
        sys.exit(f'ERROR: verify failed {t}')
    print('written + verified', args[1], f'({len(list(q.records()))} records)')
