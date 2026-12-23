"""Bonded Steeds 23.12. horse AI: adds to an EXISTING BondedSteeds.esp
  0x833 PACK BS_HorseFollowPlayer - vanilla DefaultFollowPlayer with 300-500 units instead of 128-256 (a following horse
        kept walking into the player and swayed back and forth)
  0x834 QUST BS_StayQuest - 32 aliases with the vanilla DoNothing package: horses of the stable that do not follow
        wait where you left them (before, "Wait here" let them walk back to their old spot)
and points the follow quest 0x830 at 0x833 (priority 60, above the stay quest). Nothing else changes. Idempotent.
Usage: python -B patch_horse_ai_20261223.py <in.esp> <out.esp>
       Never writes into the game Data folder. Needs Skyrim.esm (SKYRIM_DATA or the Steam default path)."""
import os, struct, sys, zlib
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # esplib.py
from esplib import Plugin, zs

args = [a for a in sys.argv[1:] if not a.startswith('--')]
if len(args) != 2:
    sys.exit(__doc__)
if r'skyrim special edition\data' in args[1].lower().replace('/', chr(92)):
    sys.exit('refusing to write into the game Data folder')
DATA = os.environ.get('SKYRIM_DATA', r'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data')


def vanilla_pack(fid):
    d = open(os.path.join(DATA, 'Skyrim.esm'), 'rb').read()
    i = 24 + struct.unpack_from('<I', d, 4)[0]
    while i < len(d):
        sig = d[i:i+4]; sz = struct.unpack_from('<I', d, i+4)[0]
        if sig == b'GRUP':
            if d[i+8:i+12] == b'PACK':
                j, end = i + 24, i + sz
                while j < end:
                    rs = struct.unpack_from('<I', d, j+4)[0]; fl, rf = struct.unpack_from('<II', d, j+8)
                    if rf == fid:
                        b = d[j+24:j+24+rs]
                        if fl & 0x40000: b = zlib.decompress(b[4:])
                        out, q = [], 0
                        while q < len(b):
                            n = struct.unpack_from('<H', b, q+4)[0]; out.append([b[q:q+4], b[q+6:q+6+n]]); q += 6 + n
                        return out
                    j += 24 + rs
            i += sz; continue
        i += 24 + sz
    sys.exit(f'PACK {fid:#x} not found in Skyrim.esm')


p = Plugin(args[0])
F = lambda low: (p.own << 24) | low
have = {r[3] & 0xFFFFFF for r in p.records()}

if 0x833 not in have:
    fp = [x for x in vanilla_pack(0x4B037) if x[0] != b'EDID']
    fl = [i for i, x in enumerate(fp) if x[0] == b'CNAM' and fp[i-1][0] == b'ANAM' and fp[i-1][1] == b'Float\0']
    assert len(fl) == 2 and struct.unpack('<f', fp[fl[0]][1])[0] == 128.0 and struct.unpack('<f', fp[fl[1]][1])[0] == 256.0
    fp[fl[0]][1] = struct.pack('<f', 300.0); fp[fl[1]][1] = struct.pack('<f', 500.0)
    p.add_record('PACK', 'BS_HorseFollowPlayer', fp, fid=F(0x833)); print('+ PACK 0x833 BS_HorseFollowPlayer (300-500)')

if 0x834 not in have:
    stay = [[b'FULL', zs('Bonded Steeds - Waiting Horses')], [b'DNAM', struct.pack('<HBBII', 0x0001, 50, 0, 0, 0)], [b'ANAM', struct.pack('<I', 32)]]
    for i in range(32):
        stay += [[b'ALST', struct.pack('<I', i)], [b'ALID', zs('Stay%02d' % i)], [b'FNAM', struct.pack('<I', 0x0002 | 0x0080 | 0x0200)],
                 [b'ALPC', struct.pack('<I', 0x000654E2)], [b'ALED', b'']]
    p.add_record('QUST', 'BS_StayQuest', stay, fid=F(0x834)); print('+ QUST 0x834 BS_StayQuest (32 aliases, DoNothing)')

fq = [r for r in p.records() if bytes(r[1][0:4]) == b'QUST' and r[3] == F(0x830)]
assert len(fq) == 1, 'follow quest 0x830 not found - wrong file?'
for f in fq[0][4]:
    if f[0] == b'ALPC': f[1] = struct.pack('<I', F(0x833))
    if f[0] == b'DNAM': f[1] = struct.pack('<HBBII', 0x0001, 60, 0, 0, 0)
print('~ QUST 0x830 follow quest -> package 0x833, priority 60')
p.next_id = max(getattr(p, 'next_id', 0) or 0, 0x835)
p.save(args[1], esl=True)
print('ok', args[1])
