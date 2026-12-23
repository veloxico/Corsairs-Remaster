"""Continue location seabeds down into deep water, so the sand no longer stops at a visible step.
usage: python extend_seabed.py MODELS_DIR OUT_DIR      (every *_sb.gm / *seabed*.gm below MODELS_DIR/Locations)
Existing geometry is copied unchanged; the slope is added as extra objects. Needs numpy."""
import sys,os,struct,collections,numpy as np
OBJ='<3i3ff5ii8i4ii';RINGS=((3,.3),(8,1.1),(17,3.6),(32,9.),(55,20.)) # (metres outward, metres down)
unit=lambda v:v/np.maximum(np.linalg.norm(v,axis=-1,keepdims=True),1e-9)
def extend(src,dst):
    d=open(src,'rb').read();h=list(struct.unpack_from('<11i7f',d));o=72+h[2]+4*h[3]+4*h[4]+56*h[5]+80*h[6]+108*h[7]
    pre=bytearray(d[:o]);objs=[list(struct.unpack_from(OBJ,d,o+104*i)) for i in range(h[8])];o+=104*h[8]
    tri=np.frombuffer(d,'<u2',3*h[9],o).reshape(-1,3).astype(int);o+=6*h[9]
    vb=[list(struct.unpack_from('<2i',d,o+8*i)) for i in range(h[10])];o+=8*h[10];bufs=[]
    for t,s in vb:
        if t>3:return 'skinned'
        bufs.append(np.frombuffer(d,np.uint8,s,o).reshape(-1,36+8*t));o+=s
    tail=d[o:];edges=collections.defaultdict(list);key=lambda p:tuple(np.round(p,2))
    for n,ob in enumerate(objs):
        v=bufs[ob[7]][ob[11]:ob[11]+ob[10]];p=v[:,:12].copy().view('<f4')
        for t in tri[ob[9]:ob[9]+ob[8]]:
            for i in range(3):
                a,b,c=t[i],t[(i+1)%3],t[(i+2)%3];ka,kb=key(p[a]),key(p[b])
                if ka!=kb:edges[tuple(sorted((ka,kb)))].append((n,a,b,c))
    per=collections.defaultdict(list)
    for (ka,kb),l in edges.items():
        if len(l)==1 and max(ka[1],kb[1])<-.9:per[l[0][0]].append(l[0][1:])
    if not per:return 'no open deep edge'
    # one outward direction per welded point keeps neighbouring strips joined
    out=collections.defaultdict(lambda:np.zeros(2))
    P=lambda n:bufs[objs[n][7]][objs[n][11]:objs[n][11]+objs[n][10]]
    for n,l in per.items():
        p=P(n)[:,:12].copy().view('<f4')
        for a,b,c in l:
            e=(p[b]-p[a])[[0,2]];m=np.array([e[1],-e[0]]);m=m if m@(p[c]-p[a])[[0,2]]<0 else -m
            for q in(a,b):out[key(p[q])]+=m
    added=[];tris=[];nt=len(tri);lo=np.array(h[11:14])*0+1e9;hi=-lo
    for n,l in per.items():
        ob=objs[n];src_v=P(n);F=src_v.copy();T=vb[ob[7]][0];p=src_v[:,:12].copy().view('<f4');uv=src_v[:,28:28+8*(T+1)].copy().view('<f4').astype(float)
        V=[];ix={};G={}
        for a,b,c in l: # texture gradient in the horizontal plane
            M=np.array([(p[b]-p[a])[[0,2]],(p[c]-p[a])[[0,2]]],float)
            g=np.linalg.solve(M,np.array([uv[b]-uv[a],uv[c]-uv[a]])) if abs(np.linalg.det(M))>1e-3 else np.zeros((2,uv.shape[1]))
            for q in(a,b):G.setdefault(q,[]).append(g)
        def ring(q):
            if q not in ix:
                ix[q]=len(V);dr=unit(out[key(p[q])]);g=np.mean(G[q],0)
                for r,down in((0,0),)+RINGS:
                    v=src_v[q].copy();np0=p[q].copy();np0[[0,2]]+=dr*r;np0[1]-=down;v[:12]=np0.astype('<f4').view(np.uint8);v[28:28+8*(T+1)]=(uv[q]+(dr*r)@g).astype('<f4').view(np.uint8);V.append(v)
            return ix[q]
        t=[]
        for a,b,c in l:
            i,j=ring(a),ring(b)
            for r in range(len(RINGS)):t+=[(j+r,i+r,i+r+1),(j+r,i+r+1,j+r+1)] # reversed shared edge keeps winding
        V=np.array(V);assert len(V)<65536;q=V[:,:12].copy().view('<f4');c=(q.min(0)+q.max(0))/2;w=ob.copy()
        w[3:6]=c.tolist();w[6]=float(np.linalg.norm(q-c,axis=1).max());w[8:12]=[len(t),nt,len(V),len(bufs[ob[7]])]
        bufs[ob[7]]=np.concatenate([bufs[ob[7]],V]);added.append(w);tris+=t;nt+=len(t)
        lo=np.minimum(lo,q.min(0));hi=np.maximum(hi,q.max(0))
    size,cen=np.array(h[11:14]),np.array(h[14:17]);lo=np.minimum(lo,cen-size/2);hi=np.maximum(hi,cen+size/2)
    struct.pack_into('<7f',pre,44,*(hi-lo),*((hi+lo)/2),float(np.linalg.norm(hi-lo)/2));struct.pack_into('<2i',pre,32,len(objs)+len(added),nt)
    os.makedirs(os.path.dirname(dst),exist_ok=True)
    with open(dst,'wb') as f:
        f.write(pre);[f.write(struct.pack(OBJ,*x)) for x in objs+added];f.write(np.concatenate([tri,np.array(tris)]).astype('<u2').tobytes())
        [f.write(struct.pack('<2i',t,b.size)) for (t,_),b in zip(vb,bufs)];[f.write(b.tobytes()) for b in bufs];f.write(tail)
    return f'ok +{len(tris)} triangles'
if __name__=='__main__':
    root,out=sys.argv[1:3]
    for p,_,fs in os.walk(os.path.join(root,'Locations')):
        if 'LostShipsCityInsides' in p:continue # interiors, no shoreline
        for f in sorted(fs):
            n=f.lower()
            if n.endswith('.gm') and ('_sb' in n or 'seabed' in n):
                s=os.path.join(p,f);rel=os.path.relpath(s,root)
                try:r=extend(s,os.path.join(out,rel))
                except Exception as e:r='ERR '+repr(e)[:120]
                print(rel,r)
