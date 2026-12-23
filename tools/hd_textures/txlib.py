import struct,numpy as np,os
R="/Applications/Corsairs Iddictive Remaster.app/Contents/Resources/RESOURCE/"
def _565(c):
    r=(c>>11)&31;g=(c>>5)&63;b=c&31
    return np.stack([(r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2)],-1).astype(np.int32)
def dxt(buf,w,h,kind):
    bw,bh=max(1,(w+3)//4),max(1,(h+3)//4);bs=8 if kind==1 else 16
    a=np.frombuffer(buf,np.uint8,bw*bh*bs).reshape(-1,bs)
    c=a[:,-8:];c0=c[:,0].astype(np.int32)|(c[:,1].astype(np.int32)<<8);c1=c[:,2].astype(np.int32)|(c[:,3].astype(np.int32)<<8)
    p0,p1=_565(c0),_565(c1);pal=np.zeros((len(a),4,4),np.int32);pal[:,:,3]=255
    pal[:,0,:3]=p0;pal[:,1,:3]=p1
    four=(c0>c1)|(kind!=1);f=four[:,None]
    pal[:,2,:3]=np.where(f,(2*p0+p1)//3,(p0+p1)//2);pal[:,3,:3]=np.where(f,(p0+2*p1)//3,0);pal[:,3,3]=np.where(four,255,0)
    bits=c[:,4:].copy().view('<u4')[:,0];ix=(bits[:,None]>>(2*np.arange(16,dtype=np.uint32)))&3
    out=pal[np.arange(len(a))[:,None],ix]
    if kind==3:
        al=a[:,:8].copy().view('<u8')[:,0];out[:,:,3]=(((al[:,None]>>(4*np.arange(16,dtype=np.uint64)))&np.uint64(15)).astype(np.int32))*17
    if kind==5:
        a0=a[:,0].astype(np.int32);a1=a[:,1].astype(np.int32);ap=np.zeros((len(a),8),np.int32);ap[:,0]=a0;ap[:,1]=a1;g=a0>a1
        for i in range(2,8):
            e=((8-i)*a0+(i-1)*a1)//7
            l=((6-i)*a0+(i-1)*a1)//5 if i<6 else (0 if i==6 else 255)
            ap[:,i]=np.where(g,e,l)
        t=np.zeros((len(a),8),np.uint8);t[:,:6]=a[:,2:8];al=t.view('<u8')[:,0]
        ai=((al[:,None]>>(3*np.arange(16,dtype=np.uint64)))&np.uint64(7)).astype(np.int32);out[:,:,3]=ap[np.arange(len(a))[:,None],ai]
    im=out.reshape(bh,bw,4,4,4).transpose(0,2,1,3,4).reshape(bh*4,bw*4,4)
    return im[:h,:w].astype(np.uint8)
def read(p):
    d=open(p,'rb').read();fl,w,h,m,f,ms=struct.unpack_from('<6i',d);o=24;b=memoryview(d)[o:]
    n={0x31545844:1,0x33545844:3,0x35545844:5}.get(f)
    info=dict(flags=fl,w=w,h=h,mips=m,fmt='DXT%d'%n if n else f,mip_size=ms,size=len(d))
    if n: return dxt(b,w,h,n),info
    if f in(21,22):
        a=np.frombuffer(b,np.uint8,w*h*4).reshape(h,w,4)[:,:,[2,1,0,3]].copy()
        if f==22:a[:,:,3]=255
        return a,info
    v=np.frombuffer(b,'<u2',w*h).reshape(h,w).astype(np.int32)
    if f==23: return np.dstack([_565(v),np.full((h,w),255)]).astype(np.uint8),info
    if f==25: return np.dstack([((v>>10)&31)*255//31,((v>>5)&31)*255//31,(v&31)*255//31,(v>>15)*255]).astype(np.uint8),info
    if f==26: return np.dstack([((v>>8)&15)*17,((v>>4)&15)*17,(v&15)*17,(v>>12)*17]).astype(np.uint8),info
def png(a,p):
    import zlib
    h,w,c=a.shape;raw=np.zeros((h,1+w*c),np.uint8);raw[:,1:]=a.reshape(h,-1)
    k=lambda t,x:struct.pack('>I',len(x))+t+x+struct.pack('>I',zlib.crc32(t+x))
    open(p,'wb').write(b'\x89PNG\r\n\x1a\n'+k(b'IHDR',struct.pack('>2I5B',w,h,8,6 if c==4 else 2,0,0,0))+k(b'IDAT',zlib.compress(raw.tobytes(),3))+k(b'IEND',b''))
def gm(p):
    d=open(p,'rb').read();h=struct.unpack_from('<11i',d);o=72
    s=d[o:o+h[2]];o+=h[2]+4*h[3];ti=struct.unpack_from(f'<{h[4]}i',d,o);o+=4*h[4]
    nm=lambda i:s[i:s.index(b'\0',i)].decode('cp1251')
    mats=[struct.unpack_from('<2i4f8i',d,o+m*56) for m in range(h[5])];o+=h[5]*56+h[6]*80+h[7]*108
    objs=[struct.unpack_from('<3i3ff5ii8i4ii',d,o+i*104) for i in range(h[8])];o+=h[8]*104
    tri=np.frombuffer(d,'<u2',h[9]*3,o).reshape(-1,3).astype(np.int64);o+=h[9]*6
    vb=[struct.unpack_from('<2i',d,o+8*i) for i in range(h[10])];o+=8*h[10]
    bufs=[]
    for t,sz in vb:
        st=[36,44,52,60][t&3] if t<4 else None
        bufs.append((t,st,d[o:o+sz]));o+=sz
    return dict(h=h,tex=[nm(i) for i in ti],mats=mats,objs=objs,tri=tri,bufs=bufs,nm=nm,rest=len(d)-o)
