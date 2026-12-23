"""Bonded Steeds - BondedSteeds.esp builder (ESL, master Skyrim.esm only; only new records).
0x800 SPEL Call Horse (lesser power)   0x801 MGEF script effect BS_CallEffect
0x802 MESG horse menu (... Make main horse / Skills... / Leave)   0x803 MESG take into stable
0x804 CONT saddlebag base              0x805 CELL storage (interior)    0x806 REFR storage marker (persistent)
0x810 ALCH Horse Feed                  0x811/0x812 COBJ Horse Feed at the cooking pot
0x830 QUST follow quest (alias FollowHorse)    0x831 QUST protection quest (32 essential aliases)
0x820 SNDR whistle                     0x821 SOUN whistle (played when a horse is called)
0x832 MESG hold-Activate menu at the horse (Follow me / Wait here / Saddlebags / Feed / Skills... / Cancel)
0x833 PACK horse follow package (DefaultFollowPlayer with horse-sized distances)   0x834 QUST stay quest (32 aliases, DoNothing)
0x803 (take into stable) is no longer shown - kept so that no FormID moves
The fixed IDs are used by BondedSteeds.dll (0x800 power, 0x810 Horse Feed)."""
import os, struct, sys, zlib
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # esplib.py lies next to this file
from esplib import Plugin, get, setf, zs, vmad

DATA = os.environ.get('SKYRIM_DATA', r'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data')
SKYRIM = os.path.join(DATA, 'Skyrim.esm')

def vanilla(fids):
    d = open(SKYRIM, 'rb').read(); hs = struct.unpack_from('<I', d, 4)[0]; out = {}
    want_groups = (b'MGEF', b'SPEL', b'ALCH', b'PACK')
    def walk(a, b):
        i = a
        while i < b:
            sig = d[i:i+4]; sz = struct.unpack_from('<I', d, i+4)[0]
            if sig == b'GRUP':
                if struct.unpack_from('<i', d, i+12)[0] != 0 or d[i+8:i+12] in want_groups: walk(i+24, i+sz)
                i += sz; continue
            fl, fid = struct.unpack_from('<II', d, i+8)
            if fid in fids:
                b2 = d[i+24:i+24+sz]
                if fl & 0x40000: b2 = zlib.decompress(b2[4:])
                q = 0; ss = []
                while q < len(b2):
                    s = b2[q:q+4]; n = struct.unpack_from('<H', b2, q+4)[0]; ss.append([s, b2[q+6:q+6+n]]); q += 6 + n
                out[fid] = ss
            i += 24 + sz
    walk(24 + hs, len(d)); return out

# ---- empty plugin with Skyrim.esm as master
def empty(path):
    sub = lambda s, v: s + struct.pack('<H', len(v)) + v
    body = sub(b'HEDR', struct.pack('<fiI', 1.70, 0, 0x800)) + sub(b'CNAM', b'LencevioX\0') + sub(b'MAST', b'Skyrim.esm\0') + sub(b'DATA', b'\0' * 8)  # header 1.70: plain SE 1.5.97 does not load 1.71
    open(path, 'wb').write(b'TES4' + struct.pack('<IIIIHH', len(body), 0x200, 0, 0, 44, 0) + body)
tmp = os.path.join(HERE, '_empty.esp'); empty(tmp)
p = Plugin(tmp)
OWN = p.own << 24
F = lambda low: OWN | low
V = vanilla({0x109110, 0xAA01D, 0x64B40, 0x4B037})

horse_menu = p.add_record('MESG', 'BS_HorseMenu', [
    [b'DESC', zs('Your horse\n\nLevel %.0f - %.0f free point(s).')], [b'INAM', b'\0\0\0\0'], [b'DNAM', struct.pack('<I', 1)],
    [b'ITXT', zs('Open saddlebags')], [b'ITXT', zs('Feed')], [b'ITXT', zs('Status')], [b'ITXT', zs('Make main horse')], [b'ITXT', zs('Skills...')], [b'ITXT', zs('Leave')]],
    fid=F(0x802))[3]
import_menu = p.add_record('MESG', 'BS_ImportMenu', [
    [b'DESC', zs('This horse is not in your stable yet.\n\nIn your stable it keeps its own level, saddlebags and training, '
                 'and you can call it with Call Horse.')], [b'INAM', b'\0\0\0\0'], [b'DNAM', struct.pack('<I', 1)],
    [b'ITXT', zs('Take into your stable')], [b'ITXT', zs('Leave')]], fid=F(0x803))[3]
bag = p.add_record('CONT', 'BS_Saddlebag', [
    [b'OBND', struct.pack('<6h', -20, -20, 0, 20, 20, 40)], [b'FULL', zs('Saddlebags')], [b'MODL', zs('Clutter\\Containers\\Barrel01.nif')],
    [b'DATA', struct.pack('<Bf', 0, 0.0)]], fid=F(0x804))[3]

# ---- storage cell (interior) with a persistent marker; bags are moved there
cell = ['R', bytearray(b'CELL' + b'\0' * 16 + struct.pack('<HH', 44, 0)), 0, F(0x805),
        [[b'EDID', zs('BS_StorageCell')], [b'FULL', zs('Bonded Steeds Storage')], [b'DATA', struct.pack('<H', 1)]]]
marker = ['R', bytearray(b'REFR' + b'\0' * 16 + struct.pack('<HH', 44, 0)), 0x400, F(0x806),
          [[b'EDID', zs('BS_StorageMarker')], [b'NAME', struct.pack('<I', 0x3B)], [b'DATA', struct.pack('<6f', 0, 0, 0, 0, 0, 0)]]]
def grp(label, gtype, items):
    h = bytearray(24); h[0:4] = b'GRUP'
    h[8:12] = label if isinstance(label, bytes) else struct.pack('<i', label); struct.pack_into('<i', h, 12, gtype)
    return ['G', h, items]
obj = 0x805
persistent = grp(struct.pack('<I', F(0x805)), 8, [marker])
children = grp(struct.pack('<I', F(0x805)), 6, [persistent])
p.tree.append(grp(b'CELL', 0, [grp(obj % 10, 2, [grp((obj // 10) % 10, 3, [cell, children])])]))

# ---- power + effect (copies of vanilla records)
mg = [[k, v] for k, v in V[0x109110] if k not in (b'EDID', b'VMAD', b'FULL', b'DNAM', b'CTDA', b'CIS1', b'CIS2', b'MDOB')]
data = bytearray(next(v for k, v in mg if k == b'DATA')); struct.pack_into('<I', data, 8, 0)
struct.pack_into('<i', data, 12, -1); struct.pack_into('<I', data, 40, 0)  # no magic school, min skill 0 -> no skill-based cost scaling / skill XP
struct.pack_into('<f', data, 4, 0.0)  # base cost 0 (vanilla 150) - Call Horse never costs magicka (fix 10.12.)
mg = [[k, bytes(data) if k == b'DATA' else v] for k, v in mg]
mgef = p.add_record('MGEF', 'BS_CallHorseEffect', [
    [b'VMAD', vmad([('BS_CallEffect', [('HorseMenu', 'obj', horse_menu), ('ImportMenu', 'obj', import_menu),
                                       ('SaddlebagBase', 'obj', bag), ('StorageMarker', 'obj', F(0x806))])])],
    [b'FULL', zs('Call Horse')]] + mg + [[b'DNAM', zs('Opens your stable: call a horse, follow / wait, saddlebags, feeding, training.')]], fid=F(0x801))[3]
sp = []
for k, v in V[0xAA01D]:
    if k in (b'EDID', b'FULL', b'CTDA', b'CIS1', b'CIS2', b'DESC'): continue
    if k == b'EFID': v = struct.pack('<I', mgef)
    if k == b'EFIT': v = struct.pack('<fII', 0.0, 0, 0)
    if k == b'SPIT':  # manual cost 0 (flag 'manual cost calc'), lesser power, fire and forget, self (fix 10.12.)
        v = bytearray(v); struct.pack_into('<II', v, 0, 0, struct.unpack_from('<I', v, 4)[0] | 0x1)
        struct.pack_into('<I', v, 8, 3); struct.pack_into('<I', v, 16, 1); struct.pack_into('<I', v, 20, 0); v = bytes(v)
    sp.append([k, v])
p.add_record('SPEL', 'BS_CallHorsePower', [[b'FULL', zs('Call Horse')]] + sp
             + [[b'DESC', zs('Opens your stable: call a horse, follow / wait, saddlebags, feeding, training. Hold Activate at your horse for a quick menu.')]], fid=F(0x800))

# ---- Horse Feed (based on the vanilla carrot) and recipes at the cooking pot
feed = [[k, v] for k, v in V[0x64B40] if k not in (b'EDID', b'FULL')]
p.add_record('ALCH', 'BS_HorseFeed', [[b'FULL', zs('Horse Feed')]] + feed, fid=F(0x810))
COOKPOT = 0xA5CB3
def recipe(fid, edid, items, out_count):
    f = [[b'COCT', struct.pack('<I', len(items))]] + [[b'CNTO', struct.pack('<Ii', i, c)] for i, c in items]
    f += [[b'CNAM', struct.pack('<I', F(0x810))], [b'BNAM', struct.pack('<I', COOKPOT)], [b'NAM1', struct.pack('<H', out_count)]]
    p.add_record('COBJ', edid, f, fid=F(fid))
recipe(0x811, 'BS_RecipeHorseFeedCarrot', [(0x4B0BA, 1), (0x64B40, 1)], 2)
recipe(0x812, 'BS_RecipeHorseFeedApple', [(0x4B0BA, 1), (0x64B2E, 1)], 2)

# ---- own call whistle (synthesised by make_whistle.py): sound descriptor + sound marker for Sound.Play
whistle_sd = p.add_record('SNDR', 'BS_WhistleSD', [
    [b'CNAM', struct.pack('<I', 0x1EEF540A)], [b'GNAM', struct.pack('<I', 0x000172A1)],
    [b'ANAM', zs(r'Data\Sound\FX\BondedSteeds\BS_Whistle.wav')], [b'ONAM', struct.pack('<I', 0x0005A28A)],
    [b'LNAM', struct.pack('<I', 0)], [b'BNAM', bytes([0, 4, 0x80, 0]) + struct.pack('<H', 0)]], fid=F(0x820))[3]
p.add_record('SOUN', 'BS_Whistle', [[b'SDSC', struct.pack('<I', whistle_sd)]], fid=F(0x821))

# ---- follow package for horses (23.12.): DefaultFollowPlayer (0x4B037) keeps 128-256 units - made for people; a horse
# is about as long as that, so it kept walking into the player and swayed back and forth. Same package with 300-500
# units (Convenient Horses keeps its player horse 300-400 near, 400-800 far).
fp = [list(x) for x in V[0x4B037] if x[0] != b'EDID']
floats = [i for i, x in enumerate(fp) if x[0] == b'CNAM' and fp[i - 1] == [b'ANAM', b'Float\0']]
assert len(floats) == 2 and struct.unpack('<f', fp[floats[0]][1])[0] == 128.0 and struct.unpack('<f', fp[floats[1]][1])[0] == 256.0
fp[floats[0]][1] = struct.pack('<f', 300.0); fp[floats[1]][1] = struct.pack('<f', 500.0)
p.add_record('PACK', 'BS_HorseFollowPlayer', fp, fid=F(0x833))

# ---- follow quest: alias 0 'FollowHorse' runs BS_HorseFollowPlayer (0x833); priority above the stay quest
p.add_record('QUST', 'BS_FollowQuest', [
    [b'FULL', zs('Bonded Steeds - Following Horse')],
    [b'DNAM', struct.pack('<HBBII', 0x0001, 60, 0, 0, 0)],
    [b'ANAM', struct.pack('<I', 1)],
    [b'ALST', struct.pack('<I', 0)], [b'ALID', zs('FollowHorse')], [b'FNAM', struct.pack('<I', 0x0002 | 0x0080 | 0x0200)],
    [b'ALPC', struct.pack('<I', F(0x833))], [b'ALED', b'']], fid=F(0x830))

# ---- protection quest: 32 essential aliases; horses of the stable are put in them (knocked out instead of killed)
prot = [[b'FULL', zs('Bonded Steeds - Protected Horses')], [b'DNAM', struct.pack('<HBBII', 0x0001, 50, 0, 0, 0)], [b'ANAM', struct.pack('<I', 32)]]
for i in range(32):
    prot += [[b'ALST', struct.pack('<I', i)], [b'ALID', zs('Horse%02d' % i)], [b'FNAM', struct.pack('<I', 0x0002 | 0x0040 | 0x0080 | 0x0200)], [b'ALED', b'']]
p.add_record('QUST', 'BS_ProtectQuest', prot, fid=F(0x831))

# ---- stay quest (23.12.): horses of the stable that do not follow wait where you left them (vanilla DoNothing 0x654E2,
# like the wait package of Convenient Horses) - before, a horse on "Wait here" walked back to its old spot
stay = [[b'FULL', zs('Bonded Steeds - Waiting Horses')], [b'DNAM', struct.pack('<HBBII', 0x0001, 50, 0, 0, 0)], [b'ANAM', struct.pack('<I', 32)]]
for i in range(32):
    stay += [[b'ALST', struct.pack('<I', i)], [b'ALID', zs('Stay%02d' % i)], [b'FNAM', struct.pack('<I', 0x0002 | 0x0080 | 0x0200)],
             [b'ALPC', struct.pack('<I', 0x000654E2)], [b'ALED', b'']]
p.add_record('QUST', 'BS_StayQuest', stay, fid=F(0x834))

# ---- small menu when Activate is held at your horse (BS_Actions.HoldMenu, opened by BondedSteeds.dll)
p.add_record('MESG', 'BS_HoldMenu', [
    [b'DESC', zs('Your horse - level %.0f, %.0f free point(s).')], [b'INAM', struct.pack('<I', 0)], [b'DNAM', struct.pack('<I', 1)],
    [b'ITXT', zs('Follow me')], [b'ITXT', zs('Wait here')], [b'ITXT', zs('Saddlebags')], [b'ITXT', zs('Feed')], [b'ITXT', zs('Skills...')], [b'ITXT', zs('Cancel')]],
    fid=F(0x832))

p.next_id = 0x835
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'BondedSteeds.esp')
p.save(out, esl=True)
os.remove(tmp)
q = Plugin(out)
print('ok', out, sorted(set(bytes(r[1][0:4]).decode() for r in q.records())), 'fremd:', [hex(r[3]) for r in q.records() if not q.is_own(r[3])])
