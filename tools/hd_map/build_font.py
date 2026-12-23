"""4x copy of the decorative font used by the world map labels, dialog titles and buttons.
Usage (Blender's Python): python build_font.py OUTDIR  -> OUTDIR/FONTS/interface button.tga.tx
Glyph positions come from fonts.ini in fractions of the sheet, so a larger sheet needs no other change."""
import sys,os,struct,shutil,tempfile,numpy as np
sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','hd_textures'))
OUT=os.path.abspath(sys.argv[1]);import txlib
from build_hd import x2,down
tmp=tempfile.mkdtemp();a,_=txlib.read(txlib.R+'TEXTURES/FONTS/interface button.tga.tx');a=a.copy()
rgb=a[...,:3].astype(np.float32);al=a[...,3:].astype(np.float32)/255
# Colour is upscaled over its own average and the coverage as a picture, so no dark fringe appears.
mean=(rgb*al).sum((0,1))/al.sum();c=np.dstack([rgb*al+mean*(1-al),np.full(al.shape,255.)])
m=np.dstack([al*255]*3+[np.full(al.shape,255.)])
for _ in range(2):c=x2(np.clip(c+.5,0,255).astype(np.uint8),tmp).astype(np.float32);m=x2(np.clip(m+.5,0,255).astype(np.uint8),tmp).astype(np.float32)
g=np.clip((m[...,:3].mean(-1)-128)*1.5+140,0,255)           # crisper and slightly bolder strokes
o=np.dstack([c[...,:3],g]);L=[]
for _ in range(4):L.append(np.clip(o+.5,0,255).astype(np.uint8)[...,[2,1,0,3]].tobytes());o=down(o)
h,w=g.shape;q=OUT+'/FONTS/interface button.tga.tx';os.makedirs(os.path.dirname(q),exist_ok=True)
with open(q,'wb') as f:f.write(struct.pack('<6i',0,w,h,len(L),21,len(L[0])));[f.write(x) for x in L]
b,i=txlib.read(q);print(b.shape,i['fmt']);b=b.astype(np.float32);k=b[...,3:]/255
txlib.png((b[...,:3]*k+np.array([70,90,70.])*(1-k))[:620,:1500].clip(0,255).astype(np.uint8).copy(),OUT+'/font.png');shutil.rmtree(tmp)
