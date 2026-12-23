// BC1/BC2/BC3 level encoder: bc in.rgba w h fmt(1,3,5) out ; batch file: one job per line (tab separated)
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <dispatch/dispatch.h>
using u8=uint8_t;using u16=uint16_t;using u32=uint32_t;using u64=uint64_t;
static inline int cl(int v,int a,int b){return v<a?a:v>b?b:v;}
static u16 pack(const float*c){int r=cl(int(c[0]*31/255+.5f),0,31),g=cl(int(c[1]*63/255+.5f),0,63),b=cl(int(c[2]*31/255+.5f),0,31);return u16(r<<11|g<<5|b);}
static void unp(u16 c,int*o){int r=c>>11,g=(c>>5)&63,b=c&31;o[0]=(r<<3)|(r>>2);o[1]=(g<<2)|(g>>4);o[2]=(b<<3)|(b>>2);}
static float eval(const u8*px,u32 mask,u16 a,u16 b,bool four,u32&bits){int p[4][3];unp(a,p[0]);unp(b,p[1]);for(int k=0;k<3;k++){if(four){p[2][k]=(2*p[0][k]+p[1][k])/3;p[3][k]=(p[0][k]+2*p[1][k])/3;}else{p[2][k]=(p[0][k]+p[1][k])/2;p[3][k]=0;}}
 int n=four?4:3;float e=0;bits=0;for(int i=0;i<16;i++){if(!(mask>>i&1)){bits|=3u<<(2*i);continue;}int best=1<<30,bi=0;for(int j=0;j<n;j++){int d0=px[i*4]-p[j][0],d1=px[i*4+1]-p[j][1],d2=px[i*4+2]-p[j][2];int d=d0*d0*3+d1*d1*6+d2*d2;if(d<best){best=d;bi=j;}}e+=best;bits|=u32(bi)<<(2*i);}return e;}
static void color(const u8*px,u32 mask,bool forceFour,u8*out){ // mask: opaque pixels; if not all -> 3-colour mode (BC1 only)
 bool four=forceFour||mask==0xffff; if(forceFour)mask=0xffff;
 u16 A=0,B=0;u32 bits=0xffffffff;
 if(mask){float m[3]={},n=0;for(int i=0;i<16;i++)if(mask>>i&1){for(int k=0;k<3;k++)m[k]+=px[i*4+k];n++;}for(float&x:m)x/=n;
  float c[6]={};for(int i=0;i<16;i++)if(mask>>i&1){float r=px[i*4]-m[0],g=px[i*4+1]-m[1],b=px[i*4+2]-m[2];c[0]+=r*r;c[1]+=r*g;c[2]+=r*b;c[3]+=g*g;c[4]+=g*b;c[5]+=b*b;}
  float v[3]={1,1,1};if(c[0]>=c[3]&&c[0]>=c[5]){v[0]=c[0];v[1]=c[1];v[2]=c[2];}else if(c[3]>=c[5]){v[0]=c[1];v[1]=c[3];v[2]=c[4];}else{v[0]=c[2];v[1]=c[4];v[2]=c[5];}
  for(int it=0;it<6;it++){float x=c[0]*v[0]+c[1]*v[1]+c[2]*v[2],y=c[1]*v[0]+c[3]*v[1]+c[4]*v[2],z=c[2]*v[0]+c[4]*v[1]+c[5]*v[2];float l=std::max({std::fabs(x),std::fabs(y),std::fabs(z),1e-6f});v[0]=x/l;v[1]=y/l;v[2]=z/l;}
  float l=std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);if(l<1e-5f)l=1;for(float&x:v)x/=l;float lo=1e9,hi=-1e9;for(int i=0;i<16;i++)if(mask>>i&1){float t=(px[i*4]-m[0])*v[0]+(px[i*4+1]-m[1])*v[1]+(px[i*4+2]-m[2])*v[2];lo=std::min(lo,t);hi=std::max(hi,t);}
  float ins=(hi-lo)/32;float e0[3],e1[3];for(int k=0;k<3;k++){e0[k]=m[k]+v[k]*(hi-ins);e1[k]=m[k]+v[k]*(lo+ins);}
  float bestE=1e30f;auto tr=[&](u16 a,u16 b){if(four){if(a<b)std::swap(a,b);if(a==b){if(b)b--;else a++;}}else if(a>b)std::swap(a,b);u32 t;float e=eval(px,mask,a,b,four,t);if(e<bestE){bestE=e;A=a;B=b;bits=t;return true;}return false;};
  tr(pack(e0),pack(e1));
  for(int it=0;it<3;it++){ // least squares
   static const float w4[4]={1,0,2/3.f,1/3.f},w3[4]={1,0,.5f,0};float aa=0,bb=0,ab=0,ax[3]={},bx[3]={};for(int i=0;i<16;i++)if(mask>>i&1){float a=(four?w4:w3)[bits>>(2*i)&3],b=1-a;aa+=a*a;bb+=b*b;ab+=a*b;for(int k=0;k<3;k++){ax[k]+=a*px[i*4+k];bx[k]+=b*px[i*4+k];}}
   float d=aa*bb-ab*ab;if(std::fabs(d)<1e-4f)break;for(int k=0;k<3;k++){e0[k]=std::clamp((ax[k]*bb-bx[k]*ab)/d,0.f,255.f);e1[k]=std::clamp((bx[k]*aa-ax[k]*ab)/d,0.f,255.f);}if(!tr(pack(e0),pack(e1)))break;}
 }
 memcpy(out,&A,2);memcpy(out+2,&B,2);memcpy(out+4,&bits,4);
}
static void alpha5(const u8*px,u8*out){int lo=255,hi=0;for(int i=0;i<16;i++){int a=px[i*4+3];lo=std::min(lo,a);hi=std::max(hi,a);}u8 p[8];p[0]=hi;p[1]=lo;if(hi==lo){memset(out,0,8);out[0]=out[1]=hi;return;}for(int i=2;i<8;i++)p[i]=((8-i)*hi+(i-1)*lo)/7;u64 b=0;for(int i=0;i<16;i++){int best=999,bi=0;for(int j=0;j<8;j++){int d=std::abs(px[i*4+3]-p[j]);if(d<best){best=d;bi=j;}}b|=u64(bi)<<(3*i);}out[0]=hi;out[1]=lo;for(int i=0;i<6;i++)out[2+i]=b>>(8*i);}
static void enc(const u8*im,int w,int h,int f,u8*out){int bw=std::max(1,(w+3)/4),bh=std::max(1,(h+3)/4),bs=f==1?8:16;dispatch_apply(bh,DISPATCH_APPLY_AUTO,^(size_t by){for(int bx=0;bx<bw;bx++){u8 px[64];u32 mask=0;for(int i=0;i<16;i++){int x=std::min(bx*4+(i&3),w-1),y=std::min(int(by)*4+(i>>2),h-1);memcpy(px+i*4,im+(size_t(y)*w+x)*4,4);if(px[i*4+3]>=128)mask|=1u<<i;}u8*o=out+(by*bw+bx)*bs;if(f==1)color(px,mask,false,o);else{if(f==5)alpha5(px,o);else{u64 a=0;for(int i=0;i<16;i++)a|=u64((px[i*4+3]*15+127)/255)<<(4*i);memcpy(o,&a,8);}color(px,0xffff,true,o+8);}}});}
int main(int c,char**v){std::ifstream in(v[1]);std::string l;while(std::getline(in,l)){std::stringstream s(l);std::string a,w,h,f,o;std::getline(s,a,'\t');std::getline(s,w,'\t');std::getline(s,h,'\t');std::getline(s,f,'\t');std::getline(s,o,'\t');int W=stoi(w),H=stoi(h),F=stoi(f);std::vector<u8>im(size_t(W)*H*4);FILE*p=fopen(a.c_str(),"rb");if(!p||fread(im.data(),1,im.size(),p)!=im.size()){printf("bad %s\n",a.c_str());return 1;}fclose(p);std::vector<u8>out(size_t(std::max(1,(W+3)/4))*std::max(1,(H+3)/4)*(F==1?8:16));enc(im.data(),W,H,F,out.data());p=fopen(o.c_str(),"wb");fwrite(out.data(),1,out.size(),p);fclose(p);}}
