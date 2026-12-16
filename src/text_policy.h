#pragma once
#include <cstdint>
#include <algorithm>
namespace vl {
inline int textPixels(float scale) { return std::clamp(int(18.f*scale+0.5f),14,48); }
inline int snap64(int64_t value) { return int(value>=0?(value+32)/64:-((-value+32)/64)); }
// Consume exactly one valid UTF-8 scalar, or one invalid byte. PVF supports UCS-2.
inline unsigned nextTextChar(const char *&s) {
 const auto a=static_cast<unsigned char>(*s++); if(a<128)return a;
 unsigned n=0,c=0,min=0;
 if(a>=0xc2&&a<=0xdf){n=1;c=a&31;min=128;}
 else if(a>=0xe0&&a<=0xef){n=2;c=a&15;min=2048;}
 else if(a>=0xf0&&a<=0xf4){n=3;c=a&7;min=65536;}
 else return '?';
 for(unsigned i=0;i<n;++i){unsigned b=static_cast<unsigned char>(s[i]);if((b&192)!=128)return '?';c=(c<<6)|(b&63);}
 s+=n;return c>=min&&c<=65535&&!(c>=0xd800&&c<=0xdfff)?c:'?';
}
struct GlyphShelf {
 int x=0,y=0,row=0;
 bool place(int w,int h,int &ox,int &oy,int limit=1024){
  if(w<=0||h<=0||w>limit-4||h>limit-4)return false;
  int nx=x,ny=y,nr=row; if(nx+w+4>limit){nx=0;ny+=nr;nr=0;}
  if(ny+h+4>limit)return false;
  ox=nx+2;oy=ny+2;x=nx+w+4;y=ny;row=std::max(nr,h+4);return true;
 }
};
}
