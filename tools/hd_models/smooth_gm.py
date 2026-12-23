"""Round off a skinned character model (.gm) with curved PN triangles.
usage: python smooth_gm.py IN.gm OUT.gm [LEVEL=3]
Every original vertex keeps its position, UV and bones, so skeleton, texture and worn
items still fit; each triangle becomes LEVEL^2 curved ones. Needs numpy."""
import sys,struct,collections,numpy as np
AV=np.dtype([('p','<f4',3),('w','<f4'),('b','u1',4),('n','<f4',3),('c','<u4'),('t','<f4',2)])
OBJ='<3i3ff5ii8i4ii'
unit=lambda v:v/np.maximum(np.linalg.norm(v,axis=-1,keepdims=True),1e-12)
def load(p):
    d=open(p,'rb').read();h=struct.unpack_from('<11i',d);o=72+h[2]+4*h[3]+4*h[4]+56*h[5]+80*h[6]+108*h[7]
    objs=[list(struct.unpack_from(OBJ,d,o+104*i)) for i in range(h[8])];head=d[:o];o+=104*h[8]
    tri=np.frombuffer(d,'<u2',3*h[9],o).reshape(-1,3).astype(np.int64);o+=6*h[9]
    vb=[struct.unpack_from('<2i',d,o+8*i) for i in range(h[10])];o+=8*h[10];V=[]
    for t,s in vb:
        assert t==4 and s%44==0,'only skinned type-4 buffers';V.append(np.frombuffer(d,AV,s//44,o));o+=s
    assert o==len(d) and h[1]==0,'unexpected tail or BSP block';return head,h,objs,tri,V
def smooth(V,T,L,crease=78.,split=50.):
    P=V['p'].astype(np.float64);_,W=np.unique(np.round(P*2e4).astype(np.int64),axis=0,return_inverse=True);W=W.ravel()
    X=np.zeros((W.max()+1,3));X[W]=P;w=W[T];Q=X[w]
    fn=np.cross(Q[:,1]-Q[:,0],Q[:,2]-Q[:,0]);N=unit(fn)
    ang=np.stack([np.arccos(np.clip((unit(Q[:,(i+1)%3]-Q[:,i])*unit(Q[:,(i+2)%3]-Q[:,i])).sum(-1),-1,1)) for i in range(3)],1)
    E=collections.defaultdict(list)
    for f,t in enumerate(w.tolist()):
        for i in range(3):E[tuple(sorted((t[i],t[(i+1)%3])))].append((f,i))
    an=unit(V['n'].astype(np.float64)) # authored shading normals reveal intended hard edges
    if (N[:,None]*an[T]).sum()<0:N=-N # game models wind clockwise
    cor=lambda f,v:T[f][list(w[f]).index(v)]
    hard=set();cr,sp=np.cos(np.radians(crease)),np.cos(np.radians(split))
    for e,l in E.items():
        if len(l)!=2:hard.add(e);continue
        a,b=l[0][0],l[1][0]
        if N[a]@N[b]<cr or (N[a]@N[b]<.94 and all(an[cor(a,v)]@an[cor(b,v)]<sp for v in e)):hard.add(e)
    # corner normals: average only across the smooth fan the corner belongs to
    par=list(range(3*len(T)))
    def find(i):
        while par[i]!=i:par[i]=par[par[i]];i=par[i]
        return i
    for e,l in E.items():
        if e in hard:continue
        (a,_),(b,_)=l
        for v in e:par[find(3*a+list(w[a]).index(v))]=find(3*b+list(w[b]).index(v))
    root=np.array([find(i) for i in range(3*len(T))]);acc=np.zeros((3*len(T),3));np.add.at(acc,root,(N[:,None]*ang[...,None]).reshape(-1,3))
    C=unit(acc)[root].reshape(-1,3,3)
    # hard edges bend along their own chain, so both sides stay watertight
    nb=collections.defaultdict(list)
    for a,b in hard:nb[a].append(b);nb[b].append(a)
    def tangent(a,b):
        n=[x for x in nb[a] if x!=b];d=X[b]-X[a]
        if len(nb[a])==2 and unit(X[a]-X[n[0]])@unit(d)>.1:
            t=unit(X[b]-X[n[0]]);return t*(d@t)
        return d
    F=len(T);ctl=np.zeros((F,3,2,3)) # ctl[f,i,0/1]: control points next to corner i / i+1 on edge i
    for i in range(3):
        j=(i+1)%3
        for s,(a,b) in enumerate(((i,j),(j,i))):
            d=Q[:,b]-Q[:,a];o=(d*C[:,a]).sum(-1,keepdims=True)*C[:,a]
            lim=.35*np.linalg.norm(d,axis=-1,keepdims=True);o*=np.minimum(1,lim/np.maximum(np.linalg.norm(o,axis=-1,keepdims=True),1e-12))
            ctl[:,i,s]=Q[:,a]+(d-o)/3
    for e in hard:
        ta,tb=X[e[0]]+tangent(*e)/3,X[e[1]]+tangent(e[1],e[0])/3
        for f,i in E[e]:ctl[f,i]=(ta,tb) if w[f][i]==e[0] else (tb,ta)
    ctr=ctl.mean((1,2));ctr=ctr+(ctr-Q.mean(1))/2
    out=[];tris=[];look={};B=V['b'];wt=V['w'].astype(np.float64)
    grid=[(a,b,L-a-b) for a in range(L+1) for b in range(L+1-a)];ix={g:k for k,g in enumerate(grid)}
    sub=[]
    for a in range(L):
        for b in range(L-a):
            c=L-a-b;sub.append((ix[a+1,b,c-1],ix[a,b+1,c-1],ix[a,b,c]))
            if c>=2:sub.append((ix[a+1,b,c-1],ix[a+1,b+1,c-2],ix[a,b+1,c-1]))
    G=np.array(grid)/L;u,v,s=G.T
    pos=(np.einsum('k,fd->fkd',u**3,Q[:,0])+np.einsum('k,fd->fkd',v**3,Q[:,1])+np.einsum('k,fd->fkd',s**3,Q[:,2])
        +3*(np.einsum('k,fd->fkd',u*u*v,ctl[:,0,0])+np.einsum('k,fd->fkd',u*v*v,ctl[:,0,1])+np.einsum('k,fd->fkd',v*v*s,ctl[:,1,0])
        +np.einsum('k,fd->fkd',v*s*s,ctl[:,1,1])+np.einsum('k,fd->fkd',s*s*u,ctl[:,2,0])+np.einsum('k,fd->fkd',s*u*u,ctl[:,2,1]))
        +6*np.einsum('k,fd->fkd',u*v*s,ctr))
    nor=[]
    for i in range(3):
        j=(i+1)%3;d=Q[:,j]-Q[:,i];q=2*(d*(C[:,i]+C[:,j])).sum(-1)/np.maximum((d*d).sum(-1),1e-12)
        nor.append(unit(C[:,i]+C[:,j]-q[:,None]*d))
    nn=(np.einsum('k,fd->fkd',u*u,C[:,0])+np.einsum('k,fd->fkd',v*v,C[:,1])+np.einsum('k,fd->fkd',s*s,C[:,2])
       +np.einsum('k,fd->fkd',u*v,nor[0])+np.einsum('k,fd->fkd',v*s,nor[1])+np.einsum('k,fd->fkd',s*u,nor[2]))
    nn=unit(nn);uv=np.einsum('kc,fcd->fkd',G,V['t'][T].astype(np.float64))
    for f in range(F):
        t=T[f];ids=[]
        for k,g in enumerate(grid):
            m=collections.defaultdict(float)
            for c in range(3):
                if g[c]:m[int(B[t[c],0])]+=G[k,c]*wt[t[c]];m[int(B[t[c],1])]+=G[k,c]*(1-wt[t[c]])
            top=sorted(m.items(),key=lambda x:(-round(x[1],6),x[0]))[:2];tot=sum(x[1] for x in top)
            b0,w0=top[0][0],top[0][1]/tot;b1=top[1][0] if len(top)>1 and w0<.9999 else 0
            if b1==0 and w0>=.9999:w0=1.
            key=(tuple(np.round(pos[f,k]*2e4).astype(int)),tuple(np.round(nn[f,k]*200).astype(int)),tuple(np.round(uv[f,k]*16384).astype(int)))
            if key not in look:look[key]=len(out);out.append((pos[f,k],w0,(b0,b1,0,0),nn[f,k],V['c'][t[0]],uv[f,k]))
            ids.append(look[key])
        for a,b,c in sub:
            q=(ids[a],ids[b],ids[c])
            if len(set(q))==3:tris.append(q)
    R=np.zeros(len(out),AV)
    for n,c in zip(('p','w','b','n','c','t'),zip(*out)):R[n]=np.array(c)
    return R,np.array(tris),len(hard)
def main(src,dst,L=3):
    head,h,objs,tri,V=load(src);assert len(V)==1,'one vertex buffer expected'
    vo=[];to=[];base=nt=0
    for o in objs: # 8 triangles, 9 first triangle, 10 vertices, 11 first vertex
        v,t,hard=smooth(V[0][o[11]:o[11]+o[10]],tri[o[9]:o[9]+o[8]],L)
        assert len(v)<=65535;print(f'object: {o[8]} -> {len(t)} triangles, {o[10]} -> {len(v)} vertices, {hard} hard edges')
        o[8:12]=[len(t),nt,len(v),base];vo.append(v);to.append(t);base+=len(v);nt+=len(t)
    v=np.concatenate(vo);t=np.concatenate(to);head=bytearray(head);struct.pack_into('<i',head,36,nt)
    with open(dst,'wb') as f:
        f.write(head);[f.write(struct.pack(OBJ,*o)) for o in objs];f.write(t.astype('<u2').tobytes());f.write(struct.pack('<2i',4,v.nbytes));f.write(v.tobytes())
if __name__=='__main__':main(sys.argv[1],sys.argv[2],int(sys.argv[3]) if len(sys.argv)>3 else 3)
