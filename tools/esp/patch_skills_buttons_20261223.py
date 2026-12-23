"""Bonded Steeds 23.12.: the released 1.0.0 ESP had no "Skills..." button in MESG 0x832 (hold-Activate menu) and
MESG 0x802 (horse menu of Call Horse), so the last button (Cancel / Leave) had index 4 and the scripts took it for
"Skills..." (opened the skills menu or showed a wrong "needs Prisma UI" message). This inserts "Skills..." before the
last button of both records, so Skills = 4 and Cancel / Leave = 5, as BS_Actions.HoldMenu and BS_CallEffect expect.
Only those two records change. Idempotent.
Usage: python -B patch_skills_buttons_20261223.py <in.esp> <out.esp>   (never into the game Data folder)
esplib.py lies next to this script."""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # esplib.py
from esplib import Plugin

LABEL = b'Skills...\x00'
WANT = {0x802: ['Open saddlebags', 'Feed', 'Status', 'Make main horse', 'Skills...', 'Leave'],
        0x832: ['Follow me', 'Wait here', 'Saddlebags', 'Feed', 'Skills...', 'Cancel']}
if len(sys.argv) != 3:
    sys.exit(__doc__)
if r'skyrim special edition\data' in sys.argv[2].lower().replace('/', chr(92)):
    sys.exit('refusing to write into the game Data folder')


def buttons(r):
    return [f[1].rstrip(b'\0').decode() for f in r[4] if f[0] == b'ITXT']


p = Plugin(sys.argv[1])
own = p.own << 24
seen = set()
for r in p.records():
    low = r[3] & 0xFFFFFF if (r[3] >> 24) == p.own else None
    if bytes(r[1][0:4]) != b'MESG' or low not in WANT:
        continue
    seen.add(low)
    b = buttons(r)
    print(f'{low:#x} before:', b)
    if b == WANT[low]:
        continue
    if b != [x for x in WANT[low] if x != 'Skills...']:
        sys.exit(f'ERROR: unexpected buttons in MESG {low:#x}')
    idx = [i for i, f in enumerate(r[4]) if f[0] == b'ITXT']
    r[4].insert(idx[-1], [b'ITXT', LABEL])
    print(f'{low:#x} after: ', buttons(r))
if seen != set(WANT):
    sys.exit('ERROR: MESG 0x802 / 0x832 not found - wrong file?')
p.save(sys.argv[2], esl=True)
# esplib rewrites HEDR next object id; keep the one of the input file
head = open(sys.argv[1], 'rb').read(42)
out = bytearray(open(sys.argv[2], 'rb').read())
assert out[24:30] == head[24:30] == b'HEDR\x0c\x00'
out[38:42] = head[38:42]
open(sys.argv[2], 'wb').write(out)
q = Plugin(sys.argv[2])
for r in q.records():
    low = r[3] & 0xFFFFFF if (r[3] >> 24) == q.own else None
    if bytes(r[1][0:4]) == b'MESG' and low in WANT and buttons(r) != WANT[low]:
        sys.exit(f'ERROR: verify failed {low:#x} {buttons(r)}')
print('written + verified', sys.argv[2])
