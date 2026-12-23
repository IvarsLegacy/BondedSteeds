"""Small ESP read/modify/write library (Skyrim SE, uncompressed output).
Tree items: ['G', header(bytearray 24), children] or ['R', header(bytearray 24), flags, fid, [[sig, bytes], ...]]"""
import struct, zlib, re

TOP_ORDER = ('GMST KYWD LCRT AACT TXST GLOB CLAS FACT HDPT HAIR EYES RACE SOUN ASPC MGEF SCPT LTEX ENCH SPEL SCRL ACTI TACT '
             'ARMO BOOK CONT DOOR INGR LIGH MISC APPA STAT SCOL MSTT PWAT GRAS TREE CLDC FLOR FURN WEAP AMMO NPC_ LVLN KEYM ALCH '
             'IDLM COBJ PROJ HAZD SLGM LVLI WTHR CLMT SPGD RFCT REGN NAVI CELL WRLD DIAL QUST IDLE PACK CSTY LSCR LVSP ANIO WATR '
             'EFSH EXPL DEBR IMGS IMAD FLST PERK BPTD ADDN AVIF CAMS CPTH VTYP MATT IPCT IPDS ARMA ECZN LCTN MESG RGDL DOBJ LGTM '
             'MUSC FSTP FSTS SMBN SMQN SMEN DLBR MUST DLVW WOOP SHOU EQUP RELA SCEN ASTP OTFT ARTO MATO MOVT SNDR DUAL SNCT SOPM '
             'COLL CLFM REVB').split()


def subs(b):
    q = 0; o = []
    while q < len(b):
        s = bytes(b[q:q+4]); n = struct.unpack_from('<H', b, q+4)[0]; o.append([s, bytes(b[q+6:q+6+n])]); q += 6 + n
    return o


class Plugin:
    def __init__(self, path):
        d = open(path, 'rb').read()
        hs = struct.unpack_from('<I', d, 4)[0]
        self.tes4_hdr = bytearray(d[:24])
        self.tes4 = subs(d[24:24+hs])
        self.masters = [v.rstrip(b'\0').decode() for k, v in self.tes4 if k == b'MAST']
        self.own = len(self.masters)
        self.tree = []
        def walk(o, end, sink):
            while o < end:
                t = d[o:o+4]; sz = struct.unpack_from('<I', d, o+4)[0]
                if t == b'GRUP':
                    inner = []; walk(o+24, o+sz, inner); sink.append(['G', bytearray(d[o:o+24]), inner]); o += sz; continue
                fl, fid = struct.unpack_from('<II', d, o+8); b = d[o+24:o+24+sz]
                if fl & 0x40000: b = zlib.decompress(b[4:]); fl &= ~0x40000
                sink.append(['R', bytearray(d[o:o+24]), fl, fid, subs(b)]); o += 24 + sz
        walk(24 + hs, len(d), self.tree)
        self.next_id = 0x800

    # ---------- iteration ----------
    def records(self, items=None):
        for it in (self.tree if items is None else items):
            if it[0] == 'G':
                yield from self.records(it[2])
            else:
                yield it

    def rec(self, fid=None, edid=None):
        for r in self.records():
            if fid is not None and r[3] == fid: return r
            if edid is not None and get(r, b'EDID') == edid.encode() + b'\0': return r
        raise KeyError(fid if fid is not None else edid)

    def is_own(self, fid): return fid >> 24 == self.own

    # ---------- ESL compaction ----------
    def compact(self):
        mapping = {}; nxt = 0x800
        for r in self.records():
            if self.is_own(r[3]) and r[3] not in mapping:
                mapping[r[3]] = (self.own << 24) | nxt; nxt += 1
        assert nxt <= 0x1000
        lut = {struct.pack('<I', a): struct.pack('<I', b) for a, b in mapping.items()}
        rx = re.compile(b'|'.join(re.escape(k) for k in lut), re.S)
        fix = lambda b: rx.sub(lambda m: lut[m.group(0)], b)
        def go(items):
            for it in items:
                if it[0] == 'G':
                    gt = struct.unpack_from('<i', it[1], 12)[0]
                    if gt in (1, 6, 7, 8, 9, 10): it[1][8:12] = fix(bytes(it[1][8:12]))
                    go(it[2])
                else:
                    it[3] = mapping.get(it[3], it[3])
                    it[4] = [[k, fix(v)] for k, v in it[4]]
        go(self.tree)
        self.next_id = nxt
        self.mapping = mapping
        return mapping

    def new_fid(self):
        f = (self.own << 24) | self.next_id; self.next_id += 1; assert self.next_id <= 0x1000; return f

    # ---------- groups ----------
    def top_group(self, sig):
        for it in self.tree:
            if it[0] == 'G' and struct.unpack_from('<i', it[1], 12)[0] == 0 and bytes(it[1][8:12]) == sig.encode():
                return it
        h = bytearray(24); h[0:4] = b'GRUP'; h[8:12] = sig.encode()
        g = ['G', h, []]; self.tree.append(g); return g

    def add_record(self, sig, edid, fields, fid=None, flags=0):
        fid = fid or self.new_fid()
        h = bytearray(24); h[0:4] = sig.encode(); struct.pack_into('<H', h, 20, 44)
        f = [[b'EDID', edid.encode() + b'\0']] + fields if edid else fields
        r = ['R', h, flags, fid, f]
        self.top_group(sig)[2].append(r)
        return r

    def cell_children(self, cell_fid):
        """returns (persistent group, temporary group) for a cell, creating them if needed"""
        def find(items):
            for i, it in enumerate(items):
                if it[0] == 'R' and it[3] == cell_fid and bytes(it[1][0:4]) == b'CELL':
                    nxt = items[i+1] if i + 1 < len(items) else None
                    if not (nxt and nxt[0] == 'G' and struct.unpack_from('<i', nxt[1], 12)[0] == 6):
                        h = bytearray(24); h[0:4] = b'GRUP'; struct.pack_into('<Ii', h, 8, cell_fid, 6)
                        nxt = ['G', h, []]; items.insert(i+1, nxt)
                    return nxt
                if it[0] == 'G':
                    r = find(it[2])
                    if r: return r
            return None
        ch = find(self.tree); assert ch, hex(cell_fid)
        out = {}
        for t in (8, 9):
            g = next((x for x in ch[2] if x[0] == 'G' and struct.unpack_from('<i', x[1], 12)[0] == t), None)
            if not g:
                h = bytearray(24); h[0:4] = b'GRUP'; struct.pack_into('<Ii', h, 8, cell_fid, t)
                g = ['G', h, []]; ch[2].append(g)
            out[t] = g
        ch[2].sort(key=lambda x: struct.unpack_from('<i', x[1], 12)[0])
        return out[8], out[9]

    def remove(self, fid):
        def go(items):
            for i, it in enumerate(items):
                if it[0] == 'R' and it[3] == fid: del items[i]; return True
                if it[0] == 'G' and go(it[2]): return True
            return False
        assert go(self.tree), hex(fid)

    def find_parent_group(self, fid):
        def go(items):
            for it in items:
                if it[0] == 'G':
                    if any(x[0] == 'R' and x[3] == fid for x in it[2]): return it
                    r = go(it[2])
                    if r: return r
            return None
        return go(self.tree)

    # ---------- write ----------
    def save(self, path, esl=True):
        def order(it):
            lab = bytes(it[1][8:12]).decode('latin1')
            return TOP_ORDER.index(lab) if lab in TOP_ORDER else 999
        self.tree.sort(key=order)
        count = [0]
        def build(items):
            out = bytearray()
            for it in items:
                if it[0] == 'G':
                    count[0] += 1
                    inner = build(it[2]); h = bytearray(it[1]); struct.pack_into('<I', h, 4, 24 + len(inner)); out += h + inner
                else:
                    count[0] += 1
                    _, h, fl, fid, ss = it
                    data = b''.join(k + struct.pack('<H', len(v)) + v for k, v in ss)
                    h = bytearray(h); struct.pack_into('<III', h, 4, len(data), fl, fid); out += h + data
            return out
        body = build(self.tree)
        t4 = b''
        for k, v in self.tes4:
            if k == b'HEDR': v = struct.pack('<fiI', struct.unpack_from('<f', v)[0], count[0], self.next_id)
            t4 += k + struct.pack('<H', len(v)) + v
        h = bytearray(self.tes4_hdr); struct.pack_into('<I', h, 4, len(t4))
        fl = struct.unpack_from('<I', h, 8)[0]
        struct.pack_into('<I', h, 8, (fl | 0x200) if esl else (fl & ~0x200))
        open(path, 'wb').write(bytes(h) + t4 + bytes(body))


# ---------- field helpers ----------
def get(r, sig):
    return next((v for k, v in r[4] if k == sig), None)

def setf(r, sig, val, after=None):
    for f in r[4]:
        if f[0] == sig: f[1] = val; return
    if after:
        for i, f in enumerate(r[4]):
            if f[0] == after: r[4].insert(i+1, [sig, val]); return
    r[4].append([sig, val])

def delf(r, sig):
    r[4] = [f for f in r[4] if f[0] != sig]

def zs(s): return s.encode('cp1252') + b'\0'

# ---------- VMAD ----------
def _ws(s): b = s.encode(); return struct.pack('<H', len(b)) + b

def vmad(scripts):
    """scripts: [(name, [(propname, kind, value)])]; kind: 'obj' (formid), 'int', 'float', 'bool', 'str', 'objarr' (list)"""
    out = struct.pack('<hhH', 5, 2, len(scripts))
    for name, props in scripts:
        out += _ws(name) + b'\0' + struct.pack('<H', len(props))
        for pn, kind, val in props:
            out += _ws(pn)
            if kind == 'obj': out += bytes([1, 1]) + struct.pack('<HhI', 0, -1, val or 0)
            elif kind == 'str': out += bytes([2, 1]) + _ws(val)
            elif kind == 'int': out += bytes([3, 1]) + struct.pack('<i', val)
            elif kind == 'float': out += bytes([4, 1]) + struct.pack('<f', val)
            elif kind == 'bool': out += bytes([5, 1, 1 if val else 0])
            elif kind == 'objarr':
                out += bytes([11, 1]) + struct.pack('<I', len(val)) + b''.join(struct.pack('<HhI', 0, -1, v or 0) for v in val)
            elif kind == 'intarr':
                out += bytes([13, 1]) + struct.pack('<I', len(val)) + b''.join(struct.pack('<i', v) for v in val)
            else: raise ValueError(kind)
    return out

# ---------- REFR ----------
import math
def refr_fields(base, x, y, z, rz_deg=0.0, scale=None, parent=None, parent_opposite=False, extra=None):
    f = [[b'NAME', struct.pack('<I', base)]]
    if scale and abs(scale - 1.0) > 1e-4: f.append([b'XSCL', struct.pack('<f', scale)])
    if parent: f.append([b'XESP', struct.pack('<II', parent, 1 if parent_opposite else 0)])
    if extra: f += extra
    f.append([b'DATA', struct.pack('<6f', x, y, z, 0.0, 0.0, math.radians(rz_deg % 360))])
    return f
