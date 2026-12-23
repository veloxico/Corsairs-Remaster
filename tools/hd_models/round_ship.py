"""Round off static ship models (.gm): hull lines, masts, yards, guns, barrels.
usage: python round_ship.py MODELS_DIR OUT_DIR [substring ...]
Only edges that bend like a curve are split and pushed out onto it: soft bends (hull) and
regular prisms (masts, barrels). Planks, boxes and right angles stay as they are. The
collision (BSP) block, labels, bounds and every original vertex position are kept.
Needs numpy."""
import collections, os, struct, sys
from multiprocessing import Pool
import numpy as np

OBJ = '<3i3ff5ii8i4ii'
SOFT, TUBE = 38., 66.       # degrees: hull-like bend, prism side
CAP, TUBECAP, FINE = .04, .09, .006 # metres a new vertex may leave the old surface; FINE: hull already shaded smooth
SKIP = ('path', 'patch', 'geometry', 'touch')
unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)

def load(path):
    d = open(path, 'rb').read(); h = struct.unpack_from('<11i', d)
    o = 72 + h[2] + 4*h[3] + 4*h[4] + 56*h[5] + 80*h[6] + 108*h[7]; head = d[:o]
    objs = [list(struct.unpack_from(OBJ, d, o + 104*i)) for i in range(h[8])]; o += 104*h[8]
    tri = np.frombuffer(d, '<u2', 3*h[9], o).reshape(-1, 3).astype(np.int64); o += 6*h[9]
    vb = [struct.unpack_from('<2i', d, o + 8*i) for i in range(h[10])]; o += 8*h[10]; V = []
    for t, s in vb:
        st = 36 + 8*t
        if t not in (0, 1, 2, 3) or s % st: return None
        V.append((t, np.frombuffer(d, np.dtype([('p', '<f4', 3), ('n', '<f4', 3), ('c', 'u1', 4), ('t', '<f4', 2*(t+1))]), s//st, o))); o += s
    return head, h, objs, tri, V, d[o:]

def analyse(X, W, NA):
    """X welded points, W triangles over them, NA authored corner normals -> corner normals, tube flags per edge."""
    F = len(W); Q = X[W]; fn = np.cross(Q[:, 1]-Q[:, 0], Q[:, 2]-Q[:, 0]); area = np.linalg.norm(fn, axis=1); N = unit(fn)
    side = np.where((N[:, None]*NA).sum((1, 2)) < 0, -1., 1.); N = N*side[:, None]; good = area > 1e-10
    E = collections.defaultdict(list); w = W.tolist()
    for f in range(F):
        if good[f]:
            t = w[f]
            for i in range(3):
                a, b = t[i], t[(i+1) % 3]
                if a != b: E[(a, b) if a < b else (b, a)].append((f, i, (a < b) == (side[f] > 0)))
    pairs = []
    for e, l in E.items():
        if len(l) == 2:
            if l[0][2] != l[1][2]: pairs.append((e, l[0], l[1]))
        elif 2 < len(l) <= 8: # doubled sheets: match each face with its smoothest continuation
            c = sorted(((-float(N[p[0]] @ N[q[0]]), i, j) for i, p in enumerate(l) for j, q in enumerate(l) if i < j and p[2] != q[2])); used = set()
            for _, i, j in c:
                if i not in used and j not in used: used |= {i, j}; pairs.append((e, l[i], l[j]))
    if not pairs: return N, None, None, None, None
    fa = np.array([p[1][0] for p in pairs]); fb = np.array([p[2][0] for p in pairs]); ia = np.array([p[1][1] for p in pairs]); ib = np.array([p[2][1] for p in pairs]); ee = np.array([p[0] for p in pairs])
    ang = np.degrees(np.arccos(np.clip((N[fa]*N[fb]).sum(1), -1, 1))); ed = unit(X[ee[:, 1]]-X[ee[:, 0]])
    convex = ((X[W[fb]].mean(1)-X[ee[:, 0]])*N[fa]).sum(1) < 0
    # flat patches, then prisms: a side whose two parallel borders bend alike
    par = list(range(F))
    def find(par, i):
        while par[i] != i: par[i] = par[par[i]]; i = par[i]
        return i
    for k in np.nonzero(ang < 3.)[0]: par[find(par, int(fa[k]))] = find(par, int(fb[k]))
    border = collections.defaultdict(list); steep = np.nonzero((ang >= 14) & (ang < TUBE))[0]; pa = {}
    for k in steep:
        pa[k] = (find(par, int(fa[k])), find(par, int(fb[k])))
        for p in pa[k]: border[p].append(k)
    def twin(p, k):
        for j in border[p]:
            if j != k and convex[j] == convex[k] and abs(ang[j]-ang[k]) < 13 and abs(ed[j] @ ed[k]) > .975:
                d = X[ee[j, 0]]-X[ee[k, 0]]
                if np.linalg.norm(d-(d @ ed[k])*ed[k]) > 1e-3: return True
        return False
    tube = np.zeros(len(pairs), bool)
    for k in steep: tube[k] = twin(pa[k][0], k) and twin(pa[k][1], k)
    ca = lambda f, i: NA[f, i]
    na = (NA[fa, ia]*NA[fb, (ib+1) % 3]).sum(1) > .985; nb = (NA[fa, (ia+1) % 3]*NA[fb, ib]).sum(1) > .985
    smooth = (ang < SOFT) | tube | (na & nb & (ang < 58))
    flatpatch = np.array([find(par, i) for i in range(F)]); par = list(range(3*F))
    for k in np.nonzero(smooth)[0]:
        a, b, i, j = int(fa[k]), int(fb[k]), int(ia[k]), int(ib[k])
        for u, v in ((3*a+i, 3*b+(j+1) % 3), (3*a+(i+1) % 3, 3*b+j)): par[find(par, u)] = find(par, v)
    root = np.array([find(par, i) for i in range(3*F)])
    an = np.stack([np.arccos(np.clip((unit(Q[:, (i+1) % 3]-Q[:, i])*unit(Q[:, (i+2) % 3]-Q[:, i])).sum(-1), -1, 1)) for i in range(3)], 1)
    acc = np.zeros((3*F, 3)); np.add.at(acc, root, (N[:, None]*an[..., None]).reshape(-1, 3)*np.repeat(good, 3)[:, None]); C = unit(acc)[root].reshape(F, 3, 3)
    # an artist's own smooth shading knows the intended curve better than the facets do
    c = (NA*N[:, None]).sum(-1); soft = ((c < .9994) & good[:, None]).ravel(); fine = (np.bincount(root, soft, 3*F)[root] > .5*np.bincount(root, np.repeat(good, 3), 3*F)[root]).reshape(F, 3)
    k = np.nonzero(smooth)[0]; ends = np.concatenate([root[3*fa[k]+ia[k]], root[3*fa[k]+(ia[k]+1) % 3]]); same = np.concatenate([na[k], nb[k]])
    own = (np.bincount(ends, same, 3*F)[root] >= .5*np.maximum(np.bincount(ends, minlength=3*F)[root], 1))
    own = own.reshape(F, 3) & fine & (c > .8); C = np.where(own[..., None], NA, C); fine |= (C*N[:, None]).sum(-1) > .9976 # nearly flat: long faces must not swell over thin fittings
    tp = set(root[np.concatenate([3*fa[tube]+ia[tube], 3*fa[tube]+(ia[tube]+1) % 3])].tolist()) if tube.any() else set()
    istube = np.array([r in tp for r in root]).reshape(F, 3)
    # prisms: every side counts once, so a mast and the stump it stands on bulge identically
    pr = np.unique(np.stack([root, np.repeat(flatpatch, 3)], 1)[np.repeat(good, 3)], axis=0); pn = np.zeros((F, 3)); np.add.at(pn, flatpatch, N*area[:, None])
    acc = np.zeros((3*F, 3)); np.add.at(acc, pr[:, 0], unit(pn)[pr[:, 1]]); C = np.where(istube[..., None], unit(acc)[root].reshape(F, 3, 3), C)
    return N, C, istube, good, fine & ~istube

def refine(X, W, C, A, tube, own, good, tol, fine, levels=2):
    """X points; per corner: W index, C curve normal, A attributes, tube flag; own = object of the face."""
    A = A.astype(np.float64)
    for _ in range(levels):
        F = len(W); lo = np.minimum(W, np.roll(W, -1, 1)); hi = np.maximum(W, np.roll(W, -1, 1)); key = lo*(len(X)+1)+hi
        P = X[W]; D = np.roll(P, -1, 1)-P; C2 = np.roll(C, -1, 1)
        bend = -((D*C).sum(-1, keepdims=True)*C-(D*C2).sum(-1, keepdims=True)*C2)/8
        L = np.linalg.norm(D, axis=-1); m = np.linalg.norm(bend, axis=-1)
        up = np.abs(C[..., 1]+C2[..., 1])/2 > .9 # people stand here: keep decks level
        cap = np.where(tube & np.roll(tube, -1, 1), TUBECAP, np.where(up, .008, np.where(fine & np.roll(fine, -1, 1) & (L > .7), FINE, CAP)))
        ok = (m < .19*L) & good[:, None]; bend = bend*np.minimum(1, cap/np.maximum(m, 1e-12))[..., None]; m = np.where(ok, np.minimum(m, cap), 0)
        u, inv = np.unique(key.ravel(), return_inverse=True); inv = inv.ravel(); order = np.argsort(m.ravel()); best = np.zeros(len(u), np.int64); best[inv[order]] = order # largest bulge of all sides wins, so no cracks
        bm = m.ravel()[best]; split = bm > tol
        if not split.any(): break
        idx = np.full(len(u), -1); idx[split] = len(X)+np.arange(split.sum())
        mid = (X[u // (len(X)+1)]+X[u % (len(X)+1)])/2+bend.reshape(-1, 3)[best]; X = np.concatenate([X, mid[split]])
        M = idx[inv].reshape(F, 3); d2 = np.maximum((D*D).sum(-1, keepdims=True), 1e-12); s = C+C2
        ff = (fine & np.roll(fine, -1, 1))[..., None]; MN = np.where(ff, unit(s), unit(unit(s)+unit(s-2*(D*s).sum(-1, keepdims=True)/d2*D))) # PN quadratic normal at the middle
        MN = np.where((MN*unit(s)).sum(-1, keepdims=True) > .8, MN, unit(s)); MA = (A+np.roll(A, -1, 1))/2; MT = tube & np.roll(tube, -1, 1); MF = fine & np.roll(fine, -1, 1)
        out = [[] for _ in range(7)]
        def put(sel, corners):
            if len(sel):
                pick = lambda B, BM: np.stack([(B if c < 3 else BM)[sel, c % 3] for c in corners], 1)
                for o, x in zip(out, (pick(W, M), pick(C, MN), pick(A, MA), pick(tube, MT), own[sel], good[sel], pick(fine, MF))): o.append(x)
        b = M >= 0; n = b.sum(1); put(np.nonzero(n == 0)[0], (0, 1, 2))
        for i in range(3):
            j, k = (i+1) % 3, (i+2) % 3
            one = np.nonzero((n == 1) & b[:, i])[0]; put(one, (i, 3+i, k)); put(one, (3+i, j, k))
            two = np.nonzero((n == 2) & ~b[:, i])[0]; put(two, (3+j, k, 3+k)); put(two, (i, j, 3+j)); put(two, (i, 3+j, 3+k))
        three = np.nonzero(n == 3)[0]
        for c in ((0, 3, 5), (3, 1, 4), (5, 4, 2), (3, 4, 5)): put(three, c)
        W, C, A, tube, own, good, fine = [np.concatenate(o) for o in out]
    return X, W, C, A, own

def convert(src, dst):
    r = load(src)
    if r is None or not r[1][9]: return 'skip', 0, 0
    head, h, objs, tri, V, tail = r; ps, ns, cs, own, used, base = [], [], [], [], [], 0
    for i, o in enumerate(objs): # 7 buffer, 8 triangles, 9 first triangle, 10 vertices, 11 first vertex
        if not o[8]: continue
        t, v = V[o[7]]; v = v[o[11]:o[11]+o[10]]; T = tri[o[9]:o[9]+o[8]]
        if len(v) != o[10] or T.max() >= len(v): return 'skip', 0, 0
        a = np.zeros((len(v), 12)); a[:, :4] = v['c']; a[:, 4:4+v['t'].shape[1]] = v['t']
        ps.append(v['p'][T].astype(np.float64)); ns.append(unit(v['n'][T].astype(np.float64))); cs.append(a[T]); own.append(np.full(len(T), i))
    P, NA, A, own = map(np.concatenate, (ps, ns, cs, own)); F = len(P)
    _, first, W = np.unique(np.round(P.reshape(-1, 3)*2e3).astype(np.int64), axis=0, return_index=True, return_inverse=True); W = W.ravel().reshape(F, 3); X = P.reshape(-1, 3)[first]
    N, C, tube, good, fine = analyse(X, W, NA)
    if C is None: return 'flat', F, F
    keep = (C*NA).sum(-1) < .8; keep |= ~good[:, None] # shading of authored-soft boxes is left alone
    A = np.concatenate([A, np.where(keep[..., None], NA, 0), keep[..., None], P], -1); tol = .004
    for _ in range(8):
        X2, W2, C2, A2, own2 = refine(X, W, C, A, tube, own, good, tol, fine); k = A2[..., 15:16]
        nn = np.where(k > .001, unit(A2[..., 12:15]+C2*(1-k)), C2); pos = X2[W2]
        vo, to, no, big = {}, [], [], False; starts = collections.Counter(); nt = 0; no = [list(o) for o in objs]
        for i, o in enumerate(objs):
            if not o[8]: continue
            s = own2 == i; t, v = V[o[7]]; n = s.sum()*3; R = np.zeros(n, v.dtype)
            R['p'] = pos[s].reshape(-1, 3); R['n'] = nn[s].reshape(-1, 3); R['c'] = np.clip(A2[s][..., :4]+.5, 0, 255).reshape(-1, 4); R['t'] = A2[s][..., 4:4+v['t'].shape[1]].reshape(n, -1)
            q = np.zeros((n, 10+v['t'].shape[1]), np.int64); q[:, :3] = np.round(R['p']*1e4); q[:, 3:6] = np.round(R['n']*250); q[:, 6:10] = R['c']; q[:, 10:] = np.round(R['t']*16384)
            _, f1, inv = np.unique(q, axis=0, return_index=True, return_inverse=True)
            if len(f1) > 65000: big = True; break
            u = R[f1]; T = inv.ravel().reshape(-1, 3); T = T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])]
            no[i][8:12] = [len(T), nt, len(u), starts[o[7]]]; starts[o[7]] += len(u); nt += len(T); vo.setdefault(o[7], []).append(u); to.append(T)
        if not big: break
        tol *= 1.6
    else: return 'too-big', F, F
    if nt <= F and np.abs((C*NA).sum(-1)-1).max() < 1e-3: return 'flat', F, F
    head = bytearray(head); struct.pack_into('<i', head, 36, nt); os.makedirs(os.path.dirname(dst), exist_ok=True); blobs = [(np.concatenate(vo[b]) if b in vo else V[b][1][:0]).tobytes() for b in range(len(V))]
    with open(dst+'.part', 'wb') as f:
        f.write(head); [f.write(struct.pack(OBJ, *o)) for o in no]; f.write(np.concatenate(to).astype('<u2').tobytes())
        [f.write(struct.pack('<2i', V[b][0], len(x))) for b, x in enumerate(blobs)]; [f.write(x) for x in blobs]; f.write(tail)
    os.replace(dst+'.part', dst); return 'ok', F, nt

def job(a):
    try: return a[2], *convert(*a[:2])
    except Exception as e: return a[2], 'ERR '+repr(e), 0, 0

if __name__ == '__main__':
    root, out = sys.argv[1:3]; J = []
    for p, _, fs in os.walk(root):
        for f in sorted(fs):
            rel = os.path.relpath(os.path.join(p, f), root)
            if f.lower().endswith('.gm') and not any(s in f.lower() for s in SKIP) and (len(sys.argv) < 4 or any(s.lower() in rel.lower() for s in sys.argv[3:])): J.append((os.path.join(p, f), os.path.join(out, rel), rel))
    J.sort(key=lambda j: -os.path.getsize(j[0])); c = collections.Counter(); a = b = 0
    with Pool(8) as P:
        for rel, s, x, y in P.imap_unordered(job, J):
            c[s.split()[0]] += 1; a += x; b += y
            if x > 9000 or s[0] == 'E' or s in ('skip', 'too-big'): print(f'{rel}: {s} {x} -> {y}', flush=True)
    print('done', dict(c), a, '->', b, 'triangles')
