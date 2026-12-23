"""Rebuild game textures at 2x (4x for tiny ones) with Apple's on-device super-resolution model.
usage: python build_hd.py OUTDIR [substring filter ...]
Level 0 is new; every original level is kept bit-exact below it, so distant views never change."""
import sys,os,struct,subprocess,tempfile,shutil,time,re,json
from multiprocessing import Pool
H=os.path.dirname(os.path.abspath(__file__));sys.path.insert(0,H)
from txlib import *
T=R+'Textures/'
OUT=sys.argv[1] if len(sys.argv)>1 else None
SKIPDIR={'weather','lighting','fonts','texturesequence','tornado','locefx','balls','phonkvfx','shipsflares','crosshair','dialog'}
SKIPNAME=re.compile(r'particles|_?listnm|mask|shadow|caust|corona|coronn|sparcle|smoke|splash|foam|^water|seatile|explos|cursor|refl|^occl|light\d|volumelight|dust|^sky_|normal|_nm\.|flare|progress|bluecor|blot|trail|_spyglass',re.I)
# Surf strips sit right under the camera on piers and beaches: exempt from the skips, always 4x.
CLOSE=re.compile(r'^(weather/coastfoam/|weather/sea/pena/|seafoam_2\.)',re.I)
# Painted ground of whole streets, beaches and jungles is called "shadow": exempt too, and
# cleaned of block-compression colour squares before the upscale.
GROUND=re.compile(r'^(lighting/.*/)?shadow[^/]*\.tga\.tx$',re.I)
def jobs():
    for p,_,fs in os.walk(T):
        rel=os.path.relpath(p,T)
        rels=[f if rel=='.' else rel+'/'+f for f in sorted(fs) if f.lower().endswith('.tx')]
        yield from (x for x in rels if CLOSE.match(x) or GROUND.match(x))
        if rel.split('/')[0].lower() in SKIPDIR: continue
        for f in sorted(fs):
            if f.lower().endswith('.tx') and not SKIPNAME.search(f) and not CLOSE.match(f) and not GROUND.match(f): yield f if rel=='.' else rel+'/'+f
def lvl(fmt,w,h):
    return max(1,(w+3)//4)*max(1,(h+3)//4)*(8 if fmt=='DXT1' else 16) if isinstance(fmt,str) else w*h*(4 if fmt in(21,22) else 2)
def wraps(a,ax):
    b=a[...,:3].astype(np.float32);b=np.moveaxis(b,ax,0)
    return np.abs(b[0]-b[-1]).mean()<=2.2*np.abs(b[1:]-b[:-1]).mean()+1.5
def idx(n,lo,hi,wrap):
    i=np.arange(lo,hi);return i%n if wrap else np.clip(i,0,n-1)
def smooth(a): # flatten block-compression noise, keep edges
    f=a.astype(np.float32);p=np.pad(f,((1,1),(1,1),(0,0)),'edge');s=f*1.0;w=np.ones(f.shape[:2]+(1,),np.float32)
    for dy in(-1,0,1):
        for dx in(-1,0,1):
            if dx or dy:
                q=p[1+dy:p.shape[0]-1+dy,1+dx:p.shape[1]-1+dx];k=np.exp(-((q-f)**2).sum(-1,keepdims=True)/(2*9.0**2))*(.5 if dx and dy else .75)
                s+=q*k;w+=k
    return s/w
def box(x,r,ax):
    n=x.shape[ax];c=np.cumsum(np.concatenate([np.zeros_like(np.take(x,[0],ax)),np.repeat(np.take(x,[0],ax),r,ax),x,np.repeat(np.take(x,[-1],ax),r,ax)],ax),ax,dtype=np.float64)
    return ((np.take(c,np.arange(2*r+1,2*r+1+n),ax)-np.take(c,np.arange(n),ax))/(2*r+1)).astype(np.float32)
def blur(x,r):
    for _ in range(2): x=box(box(x,r,0),r,1)
    return x
def clean_chroma(a): # guided by brightness: colour squares go, colour still changes at real edges
    f=a[...,:3].astype(np.float32);y=(f@np.array([.299,.587,.114],np.float32))[...,None];c=f-y
    m=blur(y,3);k=(blur(y*c,3)-m*blur(c,3))/(np.maximum(blur(y*y,3)-m*m,0)+30.);b=blur(c,3)-k*m
    o=a.copy();o[...,:3]=np.clip(y+blur(k,2)*y+blur(b,2)+.5,0,255).astype(np.uint8);return o
def down(o): h,w=o.shape[:2];return o.reshape(h//2,2,w//2,2,-1).mean((1,3))
def up(d): # bilinear, half-pixel centred
    for ax in(0,1):
        n=d.shape[ax];a=np.take(d,np.clip(np.arange(-1,n-1),0,n-1),ax);c=np.take(d,np.clip(np.arange(1,n+1),0,n-1),ax)
        d=np.stack([.75*d+.25*a,.75*d+.25*c],ax+1).reshape(d.shape[:ax]+(2*n,)+d.shape[ax+1:])
    return d
def net(imgs,tmp):
    """imgs: list of (h,w,3) float; returns 2x"""
    lines=[];meta=[]
    for n,(im,wx,wy) in enumerate(imgs):
        h,w=im.shape[:2];u=np.clip(im+.5,0,255).astype(np.uint8)
        for y in range(0,h,512):
            for x in range(0,w,512):
                th,tw=min(512,h-y),min(512,w-x);py=max(16,(128-th+1)//2);px=max(16,(128-tw+1)//2)
                t=u[idx(h,y-py,y+th+py,wy)][:,idx(w,x-px,x+tw+px,wx)];t=np.dstack([t,np.full(t.shape[:2],255,np.uint8)])
                b=f'{tmp}/{n}_{y}_{x}';t.tofile(b+'.i');lines.append(f'{b}.i\t{t.shape[1]}\t{t.shape[0]}\t{b}.o');meta.append((n,y,x,th,tw,py,px,b,t.shape))
    open(tmp+'/l','w').write('\n'.join(lines));r=subprocess.run([H+'/upscale2x',tmp+'/l'],capture_output=True,text=True)
    out=[np.zeros((im.shape[0]*2,im.shape[1]*2,3),np.float32) for im,_,_ in imgs]
    for n,y,x,th,tw,py,px,b,s in meta:
        if not os.path.exists(b+'.o'): raise RuntimeError((r.stdout+r.stderr)[-300:])
        o=np.fromfile(b+'.o',np.uint8).reshape(s[0]*2,s[1]*2,4);out[n][2*y:2*(y+th),2*x:2*(x+tw)]=o[2*py:2*(py+th),2*px:2*(px+tw),:3]
        os.remove(b+'.i');os.remove(b+'.o')
    return out
def x2(a,tmp):
    wx,wy=wraps(a,1),wraps(a,0);rgb=a[...,:3].astype(np.float32);al=a[...,3].astype(np.float32);flat=al.min()==al.max()
    L=[(smooth(rgb),wx,wy)]
    if not flat: L.append((np.repeat(al[...,None],3,2),wx,wy))
    r=net(L,tmp);o=r[0];o+=.6*up(rgb-down(o))
    A=np.full(o.shape[:2],al.max(),np.float32)
    if not flat: A=r[1].mean(-1);A+=.6*up((al-down(A[...,None])[...,0])[...,None])[...,0];A[A<3]=0;A[A>252]=255
    return np.clip(np.dstack([o,A])+.5,0,255).astype(np.uint8)
def encode(a,fmt,tmp):
    h,w=a.shape[:2]
    if fmt in(21,22):return a[:,:,[2,1,0,3]].tobytes()
    a.tofile(tmp+'/e.i');open(tmp+'/e','w').write(f'{tmp}/e.i\t{w}\t{h}\t{fmt[3]}\t{tmp}/e.o\n');subprocess.run([H+'/bc_encode',tmp+'/e'],check=True);return open(tmp+'/e.o','rb').read()
def one(rel):
    try:
        dst=OUT+'/'+rel
        if os.path.exists(dst): return rel,'have',0
        d=open(T+rel,'rb').read();fl,w,h,m,f,ms=struct.unpack_from('<6i',d)
        if fl: return rel,'skip-cube',0
        if max(w,h)>2048 or min(w,h)<16 or w%4 or h%4: return rel,'skip-size',0
        a,info=read(T+rel);fmt=info['fmt'];mean=a[...,:3].reshape(-1,3).mean(0)
        if mean[2]>185 and abs(mean[0]-128)<30 and abs(mean[1]-128)<30: return rel,'skip-normalmap',0
        if a[...,:3].std()<1.5 and a[...,3].std()<1.5: return rel,'skip-flat',0
        tmp=tempfile.mkdtemp(prefix='hd_');
        try:
            top=rel.split('/')[0].lower();ui=top in('interfaces','battle_interface','loading')
            of=fmt if fmt not in(23,25,26) else (22 if fmt==23 else 21)
            low=d[24:];ground=GROUND.match(rel)
            if ground: a=clean_chroma(a)
            if not ui and of in(21,22) and max(w,h)>=1024: # 32-bit at 4096 would cost ~90 MB each
                of='DXT5' if a[...,3].min()<255 else 'DXT1'
            if ground or of!=fmt: low=encode(a,of,tmp);lm=1   # converted source: keep level 0, rebuild the rest
            else: lm=m
            sizes=[lvl(of,max(1,w>>i),max(1,h>>i)) for i in range(lm)]
            if len(low)<sum(sizes): return rel,'skip-truncated',0
            low=low[:sum(sizes)]
            if not ui: # complete a missing chain so distant surfaces stop shimmering
                c=a.astype(np.float32);k=0
                while min(c.shape[:2])>=8:
                    c=down(c);k+=1
                    if k>=lm: low+=encode(np.clip(c+.5,0,255).astype(np.uint8),of,tmp);lm+=1
            b=x2(a,tmp);levels=[encode(b,of,tmp)]
            if max(w,h)<=256 or CLOSE.match(rel):
                b=x2(b,tmp);levels.insert(0,encode(b,of,tmp))
            H2,W2=b.shape[:2];os.makedirs(os.path.dirname(dst),exist_ok=True)
            code=struct.unpack('<i',of.encode())[0] if isinstance(of,str) else of
            with open(dst+'.part','wb') as g:
                g.write(struct.pack('<6i',0,W2,H2,lm+len(levels),code,len(levels[0])));[g.write(x) for x in levels];g.write(low)
            os.rename(dst+'.part',dst);return rel,'ok',os.path.getsize(dst)
        finally: shutil.rmtree(tmp,ignore_errors=True)
    except Exception as e: return rel,'ERR '+repr(e)[:300],0
if __name__=='__main__':
    J=[j for j in jobs() if len(sys.argv)<3 or any(s.lower() in j.lower() for s in sys.argv[2:])]
    import collections;c=collections.Counter();t=time.time();tot=0;err=[]
    with Pool(8) as P:
        for i,(r,s,n) in enumerate(P.imap_unordered(one,J,chunksize=2),1):
            k=s.split()[0];c[k]+=1;tot+=n
            if k=='ERR': err.append((r,s))
            if i%200==0: print(i,'/',len(J),dict(c),'%.1f GB %.0fs'%(tot/1e9,time.time()-t),flush=True)
    print('done',len(J),dict(c),'%.2f GB %.0fs'%(tot/1e9,time.time()-t));[print(*e) for e in err[:20]]
