"""Redraw the 512 px particle atlas (8x8 cells of 64 px) at 4096 px from fluid simulations.

python build_atlas.py SIM_FIRE SIM_SMOKE OUTDIR    (Blender's bundled Python: numpy + openvdb)
Colour goes to Particles_list.tga.tx; Particles_listnm.tx holds, per texel, how much more light
arrives from the right (R), from the top (G) and from all sides (B). See README.md.
"""
import sys,os,struct,tempfile,shutil,math
import numpy as np,openvdb as vdb
from multiprocessing import get_context
H=os.path.dirname(os.path.abspath(__file__));sys.path.insert(0,H+'/../hd_textures')
import txlib;from build_hd import x2,encode,down,lvl
N=512
ss=lambda a,b,x:(lambda t:t*t*(3-2*t))(np.clip((x-a)/(b-a),0,1))
Y,X=np.mgrid[0:N,0:N].astype(np.float32);U=(X+.5)/N*2-1;V=1-(Y+.5)/N*2;Rr=np.hypot(U,V)
def dense(p,n):
    g=vdb.read(p,n);_,hi=g.evalActiveVoxelBoundingBox();a=np.zeros(tuple(h+2 for h in hi),np.float32);g.copyToArray(a,ijk=(0,0,0));return a
def tri(a,x,y,z):
    s=a.shape;ok=(x>=0)&(y>=0)&(z>=0)&(x<s[0]-1)&(y<s[1]-1)&(z<s[2]-1)
    x,y,z=[np.where(ok,q,0) for q in(x,y,z)];i,j,k=x.astype(np.int32),y.astype(np.int32),z.astype(np.int32);fx,fy,fz=x-i,y-j,z-k
    f=a.ravel();b=(i*s[1]+j)*s[2]+k;dx,dy=s[1]*s[2],s[2]
    c=lambda o:f[b+o]*(1-fz)+f[b+o+1]*fz
    r=(c(0)*(1-fy)+c(dy)*fy)*(1-fx)+(c(dx)*(1-fy)+c(dx+dy)*fy)*fx
    return np.where(ok,r,0).astype(np.float32)
def noise2(seed,lo,hi,n=N,tall=1.):
    r=np.random.default_rng(seed);f=np.fft.rfft2(r.standard_normal((n,n)));k=np.hypot(np.fft.fftfreq(n)[:,None]*tall,np.fft.rfftfreq(n)[None])*n
    f*=np.where((k>=lo)&(k<=hi),1/np.maximum(k,1)**1.3,0);o=np.fft.irfft2(f,(n,n));return (o/o.std()).astype(np.float32)
def blur(a,s):
    k=np.exp(-.5*(np.arange(-int(3*s)-1,int(3*s)+2)/s)**2);k/=k.sum();p=len(k)//2
    for ax in(0,1):
        b=np.pad(a,[(p,p) if i==ax else (0,0) for i in range(a.ndim)]);o=0
        for i,w in enumerate(k):o=o+w*np.take(b,range(i,i+a.shape[ax]),ax)
        a=o
    return a.astype(np.float32)
def noise3(seed,shape,lo,hi):
    r=np.random.default_rng(seed);f=np.fft.rfftn(r.standard_normal(shape).astype(np.float32),axes=(0,1,2))
    k=np.sqrt((np.fft.fftfreq(shape[0])[:,None,None])**2+(np.fft.fftfreq(shape[1])[None,:,None])**2+(np.fft.rfftfreq(shape[2])[None,None])**2)
    f*=np.where((k>=lo)&(k<=hi),1/np.maximum(k,1e-3)**1.4,0);o=np.fft.irfftn(f,shape,axes=(0,1,2)).astype(np.float32);return o/o.std()
def smoke(job):
    """One lit puff: returns alpha, light(3)."""
    path,yaw,tilt,seed,mean,crisp=job
    a=dense(path,'density');I=np.indices(a.shape).reshape(3,-1);w=a.ravel();c=(I*w).sum(1)/w.sum();rad=math.sqrt((((I-c[:,None])**2).sum(0)*w).sum()/w.sum())*1.62
    D=72;q=(np.arange(D)+.5)/D*2-1
    half=N//2;yy,xx=np.mgrid[0:half,0:half].astype(np.float32);u=(xx+.5)/half*2-1;v=1-(yy+.5)/half*2
    n1=noise3(seed,(half,half,D),.02,.12);n2=noise3(seed+1,(half,half,D),.05,.35)
    cy,sy,ct,st=math.cos(yaw),math.sin(yaw),math.cos(tilt),math.sin(tilt)
    px=u[...,None]+.02*n1;py=v[...,None]+.02*np.roll(n1,57,0);pz=q[None,None]*1.0+.02*np.roll(n1,91,1)
    y1=py*ct-pz*st;z1=py*st+pz*ct;x2_=px*cy-z1*sy;z2=px*sy+z1*cy
    d=tri(a,c[0]+x2_*rad,c[1]+z2*rad,c[2]+y1*rad)
    win=1-ss(.66,.97,np.sqrt(px*px+py*py)+.05*n1)
    d=np.maximum(d*(1+.22*n2)-.05*(1+n2)*(d<.5),0)*win
    d/=np.percentile(d[d>.05],80)
    T=lambda e,ax:np.exp(-e*(np.cumsum(d,ax)-.5*d))
    lo,hi=.001,2.
    for _ in range(18):
        s=math.sqrt(lo*hi);al=1-np.exp(-s*d.sum(2));lo,hi=(s,hi) if al.mean()<mean else (lo,s)
    k=max(s,.02)*.75
    fl=lambda e,ax:np.flip(np.exp(-e*(np.cumsum(np.flip(d,ax),ax)-.5*np.flip(d,ax))),ax)
    r3=D/half;fr=fl(s,2);w=d*fr;W=w.sum(2)+1e-6          # viewer sits at +z
    left,right=T(k*r3,1),fl(k*r3,1);top,bot=T(k*r3,0),fl(k*r3,0);front=fl(k,2)
    m=lambda t:(t*w).sum(2)/W
    L=np.stack([m(right-left),m(top-bot),m(.2*(left+right+top+bot)+.2*front)],-1)
    A=np.dstack([al,L]).astype(np.float32);g=al[...,None]+.02
    for _ in range(6):                                    # spread light past the silhouette
        b=blur(A[...,1:]*g,5)/(blur(g*np.ones(3,np.float32),5)+1e-6);A[...,1:]=np.where(al[...,None]>.02,A[...,1:],b)
    up=lambda z:up2(z)
    A=up(A);fine=noise2(seed+9,24,150);A[...,0]=np.clip(A[...,0]*(1+crisp*fine*(1-A[...,0])),0,1)*(1-ss(.93,.995,np.maximum(abs(U),abs(V))))
    return A
def up2(d):
    for ax in(0,1):
        n=d.shape[ax];a=np.take(d,np.clip(np.arange(-1,n-1),0,n-1),ax);c=np.take(d,np.clip(np.arange(1,n+1),0,n-1),ax)
        d=np.stack([.75*d+.25*a,.75*d+.25*c],ax+1).reshape(d.shape[:ax]+(2*n,)+d.shape[ax+1:])
    return d
def flame(job):
    path,seed,sx,sy,base,step=job
    a=dense(path,'flame');cx,cy_=a.shape[0]/2,a.shape[1]/2;D=40
    n=np.roll(noise2(seed,3,70,tall=3.2),-34*step,0);n_=np.roll(noise2(seed+1,5,60,tall=2.),-34*step,0);e=0;hot=0
    x=cx+(U+.035*n_*(.3+V*.5+.5))*sx;z=(V-base)*sy+.012*n_*sy
    foot=ss(.10,.36,(V-base)+.05*n)                              # the burner balls themselves stay hidden
    for i in range(D):
        y=np.full_like(U,cy_+(i/(D-1)-.5)*a.shape[1]*.42)
        f=tri(a,x,y,z);sh=ss(.03,.28,f)*(1-.8*ss(.45,.95,f));e=e+sh;hot=hot+ss(.2,.6,f)
    e=1-np.exp(-e/D*2.6);hot=1-np.exp(-hot/D*1.5)
    # Burn away from the sides and the top so tongues stand apart instead of forming a wall.
    up=np.clip((V-base)/1.62,0,1.2);cut=.95*up**1.15+.62*np.abs((U+.05*n_)/.62)**2.2*(.45+up)-.05
    m=e*1.05-cut*.80+.17*n*(.45+up)
    e=ss(-.02,.34,m);hot=np.clip(hot*.35+.95*ss(.12,.95,m+.10*n)*(1-.55*up),0,1)
    edge=1-ss(.86,.98,np.maximum(abs(U),abs(V)))
    return np.dstack([e*foot*edge,hot*foot*edge]).astype(np.float32)
def fire_rgb(e,h): # deep red -> orange -> yellow, never flat white: many sprites overlap
    t=np.clip(.34*e+.62*h,0,1);k=np.array([0,.25,.5,.75,1.]);P=np.array([[70,8,0],[176,44,4],[236,112,18],[255,186,62],[255,232,150]],np.float32)
    return np.dstack([np.interp(t,k,P[:,i]) for i in range(3)])
def splat(x,y,r,w,ax=0,ay=0,steps=1):
    """Additive soft discs (pixels), optionally smeared along (ax,ay)."""
    o=np.zeros((N,N),np.float32)
    for i in range(len(x)):
        for s in range(steps):
            t=s/max(steps-1,1);px=x[i]+(ax[i]*t if steps>1 else 0);py=y[i]+(ay[i]*t if steps>1 else 0);q=r[i]*(1-.55*t);R=int(q*2.2)+2
            x0,x1,y0,y1=max(0,int(px)-R),min(N,int(px)+R+1),max(0,int(py)-R),min(N,int(py)+R+1)
            if x0>=x1 or y0>=y1:continue
            g=np.hypot(X[y0:y1,x0:x1]-px,Y[y0:y1,x0:x1]-py);o[y0:y1,x0:x1]=np.maximum(o[y0:y1,x0:x1],w[i]*(1-.6*t)*(1-ss(q*.55,q*1.25+.6,g)))
    return o
def splash(t,seed):
    """Water thrown up by a ball: a few uneven jets that rise, lean and break into spray. t 0..1"""
    r=np.random.default_rng(seed//10);H=[.62,1.22,1.62,1.74][int(t*3+.5)];P=[[] for _ in range(6)];mist=np.zeros((N,N),np.float32)
    J=13;hj=np.sort(.38+.62*r.random(J))[::-1];lean=r.normal(0,1,J)*np.linspace(.03,.15,J);hj[0]=1.;lean[0]=.02
    nz=noise2(seed//10+3,3,22,tall=2.);fine=noise2(seed//10+4,8,170,tall=3.5)
    for k in range(J):
        hh=H*hj[k];w0=.030+.030*r.random();n=1100;q=r.random(n)**.8
        cx=lean[k]*q**1.4*(.55+.6*t);sp=(w0*(.5+1.4*q*(.6+1.2*t)))*r.standard_normal(n)
        x=cx+sp;z=-.93+hh*q*(1-.10*np.abs(r.standard_normal(n)))-.22*t*t*q*np.abs(sp)/w0*.12
        dx,dz=(1.4*lean[k]*q**.4+sp*1.2)*(1-t*.5),hh*(1.15-q*.75)*(1-t*.45)
        L=np.hypot(dx,dz)+1e-6;le=(8+46*r.random(n)**2)*(1.1-.5*t)
        for aa,b in zip(P,[(x*.5+.5)*N,(.5-z*.5)*N,(.7+2.3*r.random(n)**5)*(.9+.3*t),.22+.55*r.random(n)**1.5,-dx/L*le,dz/L*le]):aa.append(b)
        zz=np.clip((V+.93)/hh,0,1.3);c=lean[k]*np.clip(zz,0,1)**1.4*(.55+.6*t);wd=w0*(1.2+2.4*zz*(.6+1.3*t))
        mist=1-(1-mist)*(1-np.clip(np.exp(-((U-c+.025*nz)/wd)**2)*(1-ss(.45,1.02,zz+.10*nz))*(.62-.26*t)*(.75+.42*fine),0,1))
    jets=splat(*[np.concatenate(a) for a in P],9)
    k=r.normal(0,.13+.05*t,420);n=len(k);u=r.random(n)
    foot=splat((.5+k*.5)*N,(.962-.075*u*np.exp(-(k/.34)**2))*N,.9+2.6*r.random(n)**3,.4+.5*r.random(n),k*30,-5*u,4)
    base=np.exp(-(U/(.26+.10*t))**2-((V+.91)/.055)**2)*np.clip(.55+.30*nz+.2*fine,0,1)
    a=1-(1-jets*.92)*(1-mist)*(1-foot*.8)*(1-base*.8)
    return np.clip(a,0,1)*ss(-1.,-.93,V)*(1-ss(.92,.995,np.maximum(abs(U),abs(V))))
def spray(seed,n=2300,sig=.36,mist=.30):
    r=np.random.default_rng(seed);x=r.normal(0,sig,n);y=r.normal(0,sig,n);k=np.hypot(x,y)<.93;x,y=x[k],y[k];n=len(x)
    d=splat((x*.5+.5)*N,(.5-y*.5)*N,.9+3.6*r.random(n)**4,.35+.65*r.random(n),x*9,-y*9,3)
    m=np.exp(-(Rr/.52)**2)*np.clip(.55+.4*noise2(seed+1,3,60),0,1.2)*mist
    return (1-(1-d)*(1-np.clip(m,0,1)))*(1-ss(.86,.98,Rr))
def drops(seed,n,big):
    """Blood/water blobs with thin ligaments; separate drops merge where they touch."""
    r=np.random.default_rng(seed);f=np.zeros((N,N),np.float32)
    for i in range(n):
        x,y=r.uniform(-.84,.84,2);q=.010+big*r.random()**3;ang=math.atan2(y,x)+r.normal(0,.5);L=q*(1+3.5*r.random()**2)
        for s in range(6):
            t=s/5;f+=np.exp(-(((U-x-math.cos(ang)*L*t*2)**2+(V-y-math.sin(ang)*L*t*2)**2)/(q*(1-.7*t))**2))
    return ss(.42,.62,f)*(1-ss(.9,.98,np.maximum(abs(U),abs(V)))),f
def streak():
    """Trail of a flying bullet: bright head at the top, tail fading downwards."""
    w=.040+.030*ss(-.9,.8,V);return np.exp(-(U/w)**2)*(.12+.88*ss(-.85,.75,V))*ss(-.90,-.55,V)*(1-ss(.80,.88,V))
def burst(A):
    r=np.random.default_rng(5);ang=np.arctan2(V,U);f=0
    for i in range(70):
        c=r.uniform(-math.pi,math.pi);w=.015+.05*r.random();l=.55+.4*r.random();d=(ang-c+math.pi)%(2*math.pi)-math.pi;f=np.maximum(f,np.exp(-(d/w)**2)*(1-ss(l*.45,l,Rr))*(.35+.5*r.random()))
    core=1-ss(.18,.62,Rr+.05*noise2(6,3,24));return np.clip(core+.8*A[...,0]*(1-ss(.5,.95,Rr))+f*.8,0,1)*(1-ss(.9,.99,Rr))
LEGACY=['splash.tga','ring.tga','blot.tga','ShipsFlares/corona.tga','WEATHER/sea_rain_drops.tga','Tornado/trncloud.tga','Tornado/pillarprts.tga','Tornado/groundprts.tga']
def singles(OUT,S,tmp):
    """Effects that own a texture instead of an atlas cell."""
    T=txlib.R+'TEXTURES/'
    def save(name,im,fmt):
        b=np.clip(im+.5,0,255).astype(np.uint8);h,w=b.shape[:2];L=[]
        while min(b.shape[:2])>=4:
            L.append(encode(b,fmt,tmp))
            if min(b.shape[:2])<8:break
            b=np.clip(down(b.astype(np.float32))+.5,0,255).astype(np.uint8)
        q=OUT+'/'+name+'.tx';os.makedirs(os.path.dirname(q),exist_ok=True)
        with open(q,'wb') as g:g.write(struct.pack('<6i',0,w,h,len(L),struct.unpack('<i',fmt.encode())[0] if isinstance(fmt,str) else fmt,len(L[0])));[g.write(x) for x in L]
    pack=lambda al,rgb:np.dstack([np.broadcast_to(np.asarray(rgb,np.float32),(N,N,3)),al*255])
    for n in LEGACY:
        a,i=txlib.read(T+n+'.tx');k=1 if max(a.shape)>1024 else 2
        for _ in range(k):a=x2(a,tmp)
        save(n,a.astype(np.float32),'DXT5' if i['fmt']!='DXT1' else 'DXT1')
    ref=lambda n:txlib.read(T+n+'.tx')[0].astype(np.float32)
    o=ref('Explos.tga')[...,3].mean()/255;foam=ss(-.55,.75,noise2(312,5,40))*(.55+.45*ss(-.9,.9,noise2(313,24,150)))   # torn foam, never a solid plate
    al=1-(1-spray(311,2600,.40,.0)*(.35+.65*ss(.25,.6,Rr)))*(1-foam*(1-ss(.25,.88,Rr+.10*noise2(314,3,14)))*.85);al=np.clip(al*min(1,o*.8/al.mean()),0,1);save('Explos.tga',pack(al,(226,236,242)),'DXT5')
    A=S[(1,5)];o=ref('LocEfx/sgsmoke.tga');w=o[...,3];g=(o[...,:3].mean(-1)*w).sum()/w.sum();sh=.70+.55*A[...,3]+.45*A[...,2];sh/=np.average(sh,weights=A[...,0]+1e-6)
    save('LocEfx/sgsmoke.tga',pack(np.clip(A[...,0]*w.mean()/255/A[...,0].mean(),0,1),np.clip(g*sh,0,255)[...,None]*np.ones(3)),'DXT5')
    d,f=drops(41,150,.030);k=1-ss(.45,.92,Rr);save('LocEfx/sgblood.tga',pack(d*k*.85,np.dstack([118+70*ss(.6,1.7,f),4+22*ss(1.,2.,f),6+22*ss(1.,2.,f)])),'DXT5')
    r=np.random.default_rng(42);n=230;q=r.random(n)**.6*.86;an=r.normal(math.pi/2,.55,n);x,y=np.cos(an)*q*.62,-.86+np.sin(an)*q*1.85;e=splat((x*.5+.5)*N,(.5-y*.5)*N,1.4+3.8*r.random(n)**3,.5+.5*r.random(n),-np.cos(an)*30*r.random(n),np.sin(an)*34*r.random(n),7)
    save('LocEfx/sgflinders.tga',pack(e*(1-ss(.9,.99,np.maximum(abs(U),abs(V)))),np.dstack([np.full_like(e,214)+41*e,112+120*e**2,22+150*e**4])),'DXT5')
    save('LocEfx/chrsplprt.tga',pack(np.clip(splash(.66,400)*.9,0,1),(244,249,252)),'DXT5')
    R=[pack(splash(t,500+10*i)*.92,(240,247,252)) for i,t in enumerate((1/3,2/3,1,1,1,2/3,1/3,0))];save('WEATHER/rain_drops.tga',down(np.hstack(R)),'DXT5')
def main():
    F,Sm,OUT=[os.path.abspath(p) for p in sys.argv[1:4]];src=txlib.R+'TEXTURES/Particles_list.tga.tx'
    old,_=txlib.read(src);tmp=tempfile.mkdtemp();a=old
    for _ in range(3):a=x2(a,tmp)
    a=a.astype(np.float32);nm=np.zeros((4096,4096,3),np.float32);nm[...]=(128,128,0)   # B=0: not smoke, leave unlit
    oa=lambda r,c:old[r*64:r*64+64,c*64:c*64+64].astype(np.float32)
    def put(r,c,al,rgb,light=None):
        s=np.s_[r*N:r*N+N,c*N:c*N+N];a[s][...,3]=al*255;a[s][...,:3]=rgb
        if light is not None:nm[s]=np.dstack([128+127*np.clip(light[...,0]*1.1,-1,1),128+127*np.clip(light[...,1]*1.1,-1,1),np.clip(40+215*light[...,2],20,255)])
    p=lambda f:Sm+'/data/fluid_data_%04d.vdb'%f
    cells={(0,3):(12,.4,.2),(0,6):(20,1.9,-.2),(1,4):(9,2.6,.35),(1,5):(15,3.9,0),(1,6):(18,5.2,.5),(1,7):(24,.9,-.4),(4,0):(26,4.4,.3),(4,1):(16,1.3,.6),(4,3):(8,5.9,-.3)}
    jobs=[(p(f),yw,tl,i*31+7,oa(*k)[...,3].mean()/255*1.06,.05) for i,(k,(f,yw,tl)) in enumerate(cells.items())]
    fj=[(F+'/data/fluid_data_%04d.vdb'%(14+2*i),50,80,96,-.80,i) for i in range(7)]   # one seed pair: frames blend into each other
    with get_context('spawn').Pool(5) as P:
        sr=P.map_async(smoke,jobs,1);fr=P.map(flame,fj,1);S=dict(zip(cells,sr.get()))
    for k,A in S.items():
        o=oa(*k);w=o[...,3:]/255;mc=(o[...,:3]*w).sum((0,1))/w.sum();t=A[...,3:4];t=t/np.average(t[...,0],weights=A[...,0]+1e-6)
        rgb=mc*(.82+.18*t)
        if k==(4,1):                                       # smoke still burning inside
            g=ss(.45,.95,A[...,0:1])*ss(-.2,.9,noise2(77,3,26))[...,None];rgb=rgb*(1-.45*g)+np.array([214,104,28],np.float32)*.8*g
        put(*k,A[...,0],np.clip(rgb,0,255),A[...,1:])
    for i,E in enumerate(fr):
        e,h=E[...,0],E[...,1];al=np.clip(e*(.45+.75*h),0,1);c=[(5,0),(5,1),(5,2),(5,3),(6,0),(6,1),(6,2)][i];put(*c,al,fire_rgb(e,h))
        o=oa(2,1+i);put(2,1+i,np.clip(al*(.55+.45*h),0,1),255*np.ones(3))
    for i in range(4):
        w=splash(i/3,200);put(1,i,w,np.array([236,244,250],np.float32)*(.86+.14*w[...,None]))
    put(0,0,spray(11),np.full(3,246.));put(0,5,streak(),np.full(3,255.));put(2,0,burst(S[(4,3)]),np.full(3,255.))
    d,f=drops(31,150,.040);put(3,3,d,np.clip(205+50*ss(.6,1.6,f),0,255)[...,None]*np.ones(3));d,f=drops(32,110,.018);put(3,4,d,np.clip(205+50*ss(.6,1.6,f),0,255)[...,None]*np.ones(3))
    ring=np.exp(-((Rr-.72)/.035)**2)*(.5+.5*ss(-.8,.8,V))+.10*(Rr<.74)+.75*np.exp(-((U+.3)**2+(V-.34)**2)/.012)+.25*np.exp(-((U-.32)**2+(V+.38)**2)/.02);put(3,0,np.clip(ring,0,1)*(1-ss(.76,.82,Rr)),np.array([214,236,246],np.float32))
    # Many sprites overlap in one effect, so each cell must carry about as much light as the original did.
    light=lambda q:(q[...,:3].mean(-1)*q[...,3]).mean()/255
    for k,room in {**{(5,i):1.12 for i in range(4)},**{(6,i):1.12 for i in range(3)},(1,2):1.1,(1,3):1.25,(3,3):1.1,(3,4):1.3,(0,5):1.1}.items():
        s=np.s_[k[0]*N:k[0]*N+N,k[1]*N:k[1]*N+N];g=min(1,light(oa(*k))*room/light(a[s]))
        if k[0]>4:a[s][...,:3]*=(g**np.array([.55,1.05,1.7],np.float32))   # darker fire is redder fire
        else:a[s][...,3]*=g
    os.makedirs(OUT,exist_ok=True)
    def save(name,im,fmt):
        L=[];b=np.clip(im+.5,0,255).astype(np.uint8);w=4096
        while w>=32:L.append(encode(b,fmt,tmp));b=np.clip(down(b.astype(np.float32))+.5,0,255).astype(np.uint8);w//=2
        with open(OUT+'/'+name+'.part','wb') as g:g.write(struct.pack('<6i',0,4096,4096,len(L),struct.unpack('<i',fmt.encode())[0],len(L[0])));[g.write(x) for x in L]
        os.rename(OUT+'/'+name+'.part',OUT+'/'+name)
    save('Particles_list.tga.tx',a,'DXT5');save('Particles_listnm.tx',np.dstack([nm,np.full((4096,4096),255,np.float32)]),'DXT1')
    singles(OUT,S,tmp)
    ch=70.;v=down(down(a));al=v[...,3:]/255;txlib.png(np.hstack([v[...,:3]*al+ch*(1-al),np.repeat(v[...,3:],3,2),down(down(nm))]).clip(0,255).astype(np.uint8),OUT+'/preview.png');shutil.rmtree(tmp)
if __name__=='__main__':main()
