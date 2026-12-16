#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
namespace vl {
constexpr int gridColumns=4, gridRows=2, gridPageSize=gridColumns*gridRows;
constexpr int gridLeft=28, gridTop=110, gridStepX=228, gridStepY=150, gridCardW=220, gridCardH=142;
inline int gridPage(int selected){return std::max(0,selected)/gridPageSize*gridPageSize;}
inline int gridMove(int selected,int count,int dx,int dy){if(count<=0)return 0;selected=std::clamp(selected,0,count-1);if(dy)return std::clamp(selected+dy*gridColumns,0,count-1);return std::clamp(selected+dx,0,count-1);}
inline int gridHit(int x,int y,int page,int count){if(x<gridLeft||y<gridTop)return -1;int a=x-gridLeft,b=y-gridTop,c=a/gridStepX,r=b/gridStepY;if(c>=gridColumns||r>=gridRows||a%gridStepX>=gridCardW||b%gridStepY>=gridCardH)return -1;int i=page+r*gridColumns+c;return i<count?i:-1;}
// Downsample untrusted, already dimension-checked RGBA to bounded thumbnail memory.
inline unsigned char *gridThumbnail(unsigned char *pixels,unsigned &w,unsigned &h){if(!pixels||!w||!h||w>1024||h>1024){std::free(pixels);w=h=0;return nullptr;}unsigned max=std::max(w,h);if(max<=256)return pixels;unsigned nw=std::max(1u,w*256/max),nh=std::max(1u,h*256/max);auto *out=static_cast<unsigned char*>(std::malloc(size_t(nw)*nh*4));if(out)for(unsigned y=0;y<nh;y++)for(unsigned x=0;x<nw;x++)std::memcpy(out+(size_t(y)*nw+x)*4,pixels+(size_t(y*h/nh)*w+x*w/nw)*4,4);std::free(pixels);w=out?nw:0;h=out?nh:0;return out;}
}
