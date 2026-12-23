"""Bonded Steeds 11.12. skills menu: rename the button "Stable & skill points..." to "Skills..." in MESG 0x832 (hold
Activate menu) and MESG 0x802 ("Your horse") of an EXISTING BondedSteeds.esp. Button index stays 4 (the scripts open the
skills-only Prisma menu of that horse). Only those ITXT values change. Idempotent.
Usage: python -B patch_skills_label_20261211.py <in.esp> [<out.esp>] [--dry-run]
       Without out.esp nothing is written. Never writes into the game Data folder (the install script copies with backup)."""
import sys
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # esplib.py
from esplib import Plugin

OLD, NEW = b'Stable & skill points...\x00', b'Skills...\x00'
WANT = {0x802: ['Open saddlebags', 'Feed', 'Status', 'Make main horse', 'Skills...', 'Leave'],
        0x832: ['Follow me', 'Wait here', 'Saddlebags', 'Feed', 'Skills...', 'Cancel']}
args = [a for a in sys.argv[1:] if not a.startswith('--')]
dry = '--dry-run' in sys.argv or len(args) < 2
if not args:
    sys.exit(__doc__)
if len(args) > 1 and r'skyrim special edition\data' in args[1].lower().replace('/', chr(92)):
    sys.exit('refusing to write into the game Data folder - use the install script')

def buttons(pl, low):
    return [f[1].rstrip(b'\0').decode() for r in pl.records() if bytes(r[1][0:4]) == b'MESG' and r[3] == (pl.own << 24 | low)
            for f in r[4] if f[0] == b'ITXT']

p = Plugin(args[0])
for low in WANT:
    recs = [r for r in p.records() if bytes(r[1][0:4]) == b'MESG' and r[3] == (p.own << 24 | low)]
    if len(recs) != 1:
        sys.exit(f'ERROR: MESG {low:#x} not found - wrong file?')
    texts = [f[1] for f in recs[0][4] if f[0] == b'ITXT']
    print(f'{low:#x} before:', [t.rstrip(b'\0').decode() for t in texts])
    if len(texts) != 6 or texts[4] not in (OLD, NEW):
        sys.exit(f'ERROR: unexpected buttons in MESG {low:#x}')
    for f in recs[0][4]:
        if f[0] == b'ITXT' and f[1] == OLD:
            f[1] = NEW
    print(f'{low:#x} after: ', buttons(p, low))
if dry:
    print('dry run - nothing written')
    sys.exit()
p.save(args[1], esl=True)
q = Plugin(args[1])
for low, want in WANT.items():
    if buttons(q, low) != want:
        sys.exit(f'ERROR: verify failed {low:#x} {buttons(q, low)}')
a = {r[3]: r[4] for r in Plugin(args[0]).records()}
b = {r[3]: r[4] for r in q.records()}
diff = sorted(hex(k) for k in set(a) | set(b) if a.get(k) != b.get(k))
allowed = sorted(hex(q.own << 24 | low) for low in WANT)
if not set(diff) <= set(allowed):
    sys.exit(f'ERROR: unexpected record changes {diff}')
print('written + verified', args[1], f'({len(b)} records, changed: {diff})')
