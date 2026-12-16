#include "text_policy.h"
#include <cassert>
#include <vector>
int main(){using namespace vl;
 assert(textPixels(.75f)==14 && textPixels(1.f)==18 && textPixels(2.6f)==47);
 assert(snap64(32)==1 && snap64(-32)==-1 && snap64(31)==0 && snap64(-31)==0);
 const char *s="A\xc3\xa9\xe2\x84\xa2\xf0\x9f\x98\x80\xe2";
 assert(nextTextChar(s)=='A');assert(nextTextChar(s)==0xe9);assert(nextTextChar(s)==0x2122);assert(nextTextChar(s)=='?');assert(nextTextChar(s)=='?'&&!*s);
 const char *bad="\xed\xa0\x80\xc0\x80";assert(nextTextChar(bad)=='?');assert(nextTextChar(bad)=='?');assert(nextTextChar(bad)=='?'&&!*bad);
 GlyphShelf shelf;int x,y;struct R{int x,y,w,h;};std::vector<R> rects;
 for(int i=0;i<200;++i){int w=8+i%9,h=10+i%11;if(!shelf.place(w,h,x,y,128))break;assert(x>=2&&y>=2&&x+w+2<=128&&y+h+2<=128);for(auto r:rects)assert(x>=r.x+r.w+4||r.x>=x+w+4||y>=r.y+r.h+4||r.y>=y+h+4);rects.push_back({x,y,w,h});}
 assert(rects.size()>20);assert(!shelf.place(128,1,x,y,128));
}
