"""World map flags: 8 rows (nations) x 8 frames of a waving flag, 256 px each, instead of 32 px.
Usage (Blender's Python): python build_flags.py OUTDIR   -> OUTDIR/WorldMap/Interfaces/icons.tga.tx + preview.png
Row order follows the nation numbers used by the scripts: England, France, Spain, Holland, pirates, smugglers, 2 blank."""
import sys,os,struct,shutil,tempfile,numpy as np
sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','hd_textures'))
OUT=os.path.abspath(sys.argv[1]);import txlib
from build_hd import x2,encode,down
W,H,C=960,640,256                                          # flat flag (drawn large), atlas cell
Y,X=np.mgrid[0:H,0:W].astype(np.float32);u,v=(X+.5)/W,(Y+.5)/H
tmp=tempfile.mkdtemp();em,_=txlib.read(txlib.R+'TEXTURES/INTERFACES/nations.tga.tx');em=em.astype(np.float32)
RED,WHITE,BLUE=np.array([206,17,30.]),np.array([246,244,238.]),np.array([14,40,122.])
aa=lambda d,s=1.5:np.clip(.5-d/s,0,1)[...,None]            # signed distance in pixels -> coverage
over=lambda b,c,m:b*(1-m)+np.asarray(c,np.float32)*m
flat=lambda c:np.zeros((H,W,3),np.float32)+np.asarray(c,np.float32)
diag=lambda:(np.abs(X*H-Y*W)/np.hypot(W,H),np.abs(X*H-(H-Y)*W)/np.hypot(W,H))
def bil(a,x,y):
    x=np.clip(x,0,a.shape[1]-1.001);y=np.clip(y,0,a.shape[0]-1.001);i,j=x.astype(int),y.astype(int);f,g=(x-i)[...,None],(y-j)[...,None]
    return (a[j,i]*(1-f)+a[j,i+1]*f)*(1-g)+(a[j+1,i]*(1-f)+a[j+1,i+1]*f)*g
def cell(k):
    a=np.dstack([em[:,k*128:k*128+128,:3],np.full((128,128),255.,np.float32)])
    for _ in range(2):a=x2(a.astype(np.uint8),tmp).astype(np.float32)
    return a[...,:3]                                       # 512 px emblem
def stamp(b,e,key,cx,cy,size,rad=205):
    x=(X-cx*W)/size*512+256;y=(Y-cy*H)/size*512+256;inside=(np.hypot(x-256,y-256)<rad);c=bil(e,x,y);m=key(c)*inside
    return b*(1-m[...,None])+c*m[...,None]
def england():                                             # before 1801: no red diagonals
    a,b=diag();o=flat(BLUE)
    for d in (a,b):o=over(o,WHITE,aa(d-62))
    c=np.minimum(np.abs(X-W/2),np.abs(Y-H/2));return over(over(o,WHITE,aa(c-104)),RED,aa(c-64))
def france():
    e=cell(3);k=lambda c:np.clip((c[...,0]-c[...,2]*.75-30)/50,0,1);o=flat([18,44,140])
    for x,y in ((.2,.27),(.8,.27),(.5,.5),(.2,.75),(.8,.75)):o=stamp(o,e,k,x,y,430)
    return o
def spain():
    a,b=diag();t=lambda s:np.abs(((s/46.)%1)-.5)*34         # ragged branches of the Burgundy cross
    return over(over(flat(WHITE),RED,aa(a-46-t(X*W/np.hypot(W,H)+Y*H/np.hypot(W,H)))),RED,aa(b-46-t(X*W/np.hypot(W,H)-Y*H/np.hypot(W,H))))
def holland():return over(over(flat([238,118,22]),WHITE,aa(H/3-Y)),[22,58,150],aa(2*H/3-Y))
def pirates():
    e=cell(1);k=lambda c:np.clip((c.max(-1)-70)/46,0,1);return stamp(flat([20,19,22]),e,k,.5,.5,830,178)
def smugglers():                                           # not used by any town; enlarged original emblem
    a,_=txlib.read(txlib.R+'TEXTURES/WorldMap/Interfaces/icons.tga.tx');a=a[160:192,:32]
    for _ in range(4):a=x2(a.astype(np.uint8),tmp)
    a=a.astype(np.float32)[...,:3];return stamp(flat([20,19,22]),a,lambda c:np.clip((c.max(-1)-90)/60,0,1),.5,.52,900,165)
def wave(o,t):
    n=C*3;y,x=(np.mgrid[0:n,0:n].astype(np.float32)+.5)/n;p=2*np.pi*(x*1.15-t);amp=.045*np.clip(x*1.6,.12,1)
    a=(x-.03)/.94;b=(y-.15-.045-amp*np.sin(p))/.61
    c=bil(o,a*W,b*H);c*=(1+.24*np.cos(p)*np.clip(x*1.6,.2,1))[...,None]
    d=np.maximum(np.abs(a-.5)-.5,(np.abs(b-.5)-.5)*.65)*.94*n;al=np.clip(.5-(d-9)/2,0,1);rim=np.clip(.5-d/2,0,1)[...,None]
    c=np.clip(c,0,255)*rim+np.array([16,12,10.])*(1-rim)
    q=np.dstack([c*al[...,None],al*255]).reshape(C,3,C,3,4).mean((1,3));q[...,:3]/=np.maximum(q[...,3:]/255,1e-3);return q
def main():
    blank=flat(WHITE);rows=[england(),france(),spain(),holland(),pirates(),smugglers(),blank,blank]
    A=np.vstack([np.hstack([wave(o,i/8) for i in range(8)]) for o in rows]).astype(np.float32)
    b=np.clip(A+.5,0,255).astype(np.uint8);w=2048;L=[]
    while w>=64:L.append(encode(b,'DXT5',tmp));b=np.clip(down(b.astype(np.float32))+.5,0,255).astype(np.uint8);w//=2
    q=OUT+'/WorldMap/Interfaces/icons.tga.tx';os.makedirs(os.path.dirname(q),exist_ok=True)
    with open(q,'wb') as g:g.write(struct.pack('<6i',0,2048,2048,len(L),struct.unpack('<i',b'DXT5')[0],len(L[0])));[g.write(x) for x in L]
    v=A[::2,::2];m=v[...,3:]/255;txlib.png((v[...,:3]*m+np.array([40,90,120.])*(1-m)).clip(0,255).astype(np.uint8).copy(),OUT+'/preview.png');shutil.rmtree(tmp)
main()
